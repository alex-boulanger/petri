#include "audio.hpp"

#include <algorithm>
#include <cmath>

namespace petri {
namespace {

constexpr float kTau = 6.28318530718f;
constexpr uint64_t kClearTransport = 1ull << 32;

float unit(uint8_t value) { return value * 0.01f; }
float decay_to_silence(float seconds, int rate) { return std::exp(-6.908f / (seconds * rate)); }
float slew(float current, float target, float coeff) {
    const float difference = target - current;
    return std::abs(difference) < 1e-10f ? target : current + difference * coeff;
}
float audible(float sample) { return std::abs(sample) < 1e-20f ? 0.0f : sample; }

void advance(float& phase, float step) {
    phase += step;
    phase -= static_cast<int>(phase);
}

} // namespace

// Soft saturation: about linear below 0.5, never above 1.
float soft(float x) {
    if (x >= 3) return 1;
    if (x <= -3) return -1;
    return x * (27 + x * x) / (27 + 9 * x * x);
}

// Output stage: transparent below -3 dBFS, rounds peaks off towards full scale.
float limit(float x) {
    const float a = std::abs(x);
    if (a <= 0.7f) return x;
    const float y = 0.7f + 0.3f * std::tanh((a - 0.7f) / 0.3f);
    return x < 0 ? -y : y;
}

void AudioEngine::Line::resize(size_t n) {
    samples.assign(std::max<size_t>(1, n), 0.0f);
    pos = 0;
}

void AudioEngine::Line::clear() {
    std::fill(samples.begin(), samples.end(), 0.0f);
    pos = 0;
}

void AudioEngine::Line::push(float value) {
    samples[pos] = audible(value);
    if (++pos == samples.size()) pos = 0;
}

float AudioEngine::Line::tap(size_t d) const { return samples[pos >= d ? pos - d : pos + samples.size() - d]; }

float AudioEngine::Line::tap(float d) const {
    const auto whole = static_cast<size_t>(d);
    const float a = tap(whole), b = tap(whole + 1);
    return a + (b - a) * (d - static_cast<float>(whole));
}

// Allpass: y = -g x + w[n-D], w[n] = x + g y.
float AudioEngine::Allpass::process(float x, float g) {
    const float y = line.tap(length) - g * x;
    line.push(x + g * y);
    return y;
}

float AudioEngine::Allpass::process(float x, float g, float delay) {
    const float y = line.tap(delay) - g * x;
    line.push(x + g * y);
    return y;
}

void AudioEngine::prepare(int sample_rate) {
    rate_ = sample_rate;
    head_.store(0, std::memory_order_relaxed);
    tail_.store(0, std::memory_order_relaxed);
    last_transport_ = transport_.load(std::memory_order_relaxed);
    mix_target_ = {};
    feedback_ = feedback_target_ = room_wet_ = room_target_ = 0;
    for (size_t i = 0; i < sine_.size(); ++i)
        sine_[i] = std::sin(kTau * static_cast<float>(i) / kSineSize);
    sine_.back() = sine_.front();
    for (size_t i = 0; i < pitch_increment_.size(); ++i)
        pitch_increment_[i] = 440.0f * std::exp2((static_cast<float>(i) - 69) / 12) / rate_;
    slew_ = 1.0f - std::exp(-1.0f / (0.020f * rate_));
    steal_fade_ = decay_to_silence(0.013f, rate_);

    // A half note at the minimum tempo (40 BPM) is 3 s; TAPE's wow and the
    // interpolation need a little more.
    delay_.assign(static_cast<size_t>(3.05 * rate_) + 4, {});
    delay_target_ = 0.375f * rate_; // 1/8 dotted at 120 BPM until the first batch
    tape_glide_ = 1.0f - std::exp(-1.0f / (0.25f * rate_));
    crossfade_step_ = 1.0f / (0.05f * rate_);

    // Dattorro's plate, lengths given at 29761 Hz.
    const float k = rate_ / 29761.0f;
    const auto scaled = [k](int n) { return std::max<size_t>(1, static_cast<size_t>(std::lround(n * k))); };
    predelay_length_ = static_cast<size_t>(0.015f * rate_) + 1;
    predelay_.resize(predelay_length_);
    constexpr int diffuser_lengths[] = {142, 107, 379, 277};
    for (size_t i = 0; i < diffusers_.size(); ++i) {
        diffusers_[i].length = scaled(diffuser_lengths[i]);
        diffusers_[i].line.resize(diffusers_[i].length);
    }
    constexpr int mod_lengths[] = {672, 908}, d1_lengths[] = {4453, 4217}, ap_lengths[] = {1800, 2656},
                  d2_lengths[] = {3720, 3163};
    plate_excursion_ = 16 * k;
    for (size_t s = 0; s < 2; ++s) {
        plate_mod_length_[s] = mod_lengths[s] * k;
        tank_mod_[s].line.resize(static_cast<size_t>(plate_mod_length_[s] + plate_excursion_) + 3);
        tank_d1_length_[s] = scaled(d1_lengths[s]);
        tank_d1_[s].resize(tank_d1_length_[s]);
        tank_ap_[s].length = scaled(ap_lengths[s]);
        tank_ap_[s].line.resize(tank_ap_[s].length);
        tank_d2_length_[s] = scaled(d2_lengths[s]);
        tank_d2_[s].resize(tank_d2_length_[s]);
    }
    // Output taps: left from the right half first, then right from the left.
    constexpr int taps[] = {266, 2974, 1913, 1996, 1990, 187, 1066, 353, 3627, 1228, 2673, 2111, 335, 121};
    for (size_t i = 0; i < plate_taps_.size(); ++i) plate_taps_[i] = scaled(taps[i]);
    for (Resonator& r : resonators_) r.prepare(rate_);
    clear();
}

bool AudioEngine::submit(const SoundSettings& sound, int bpm, int gate, const TickResult* tick) {
    const size_t count = tick ? tick->notes.size() : 0;
    if (count > kMaxNotesPerTick) return false;
    const unsigned head = head_.load(std::memory_order_relaxed);
    const unsigned next = (head + 1) % kQueueSize;
    if (next == tail_.load(std::memory_order_acquire)) return false;
    Batch& batch = queue_[head];
    batch.generation = transport_.load(std::memory_order_relaxed);
    batch.sound = sound;
    batch.bpm = bpm;
    batch.gate = gate;
    batch.count = count;
    if (count) std::copy(tick->notes.begin(), tick->notes.end(), batch.notes.begin());
    head_.store(next, std::memory_order_release);
    return true;
}

void AudioEngine::silence(bool clear_tails) {
    transport_.fetch_add(clear_tails ? kClearTransport + 1 : 1, std::memory_order_release);
}

void AudioEngine::clear() {
    voices_ = {};
    mix_ = {};
    master_ready_ = false;
    std::fill(delay_.begin(), delay_.end(), Stereo{});
    delay_pos_ = 0;
    tap_a_ = tap_b_ = tape_frames_ = delay_target_;
    tap_fade_ = 1;
    echo_lp_state_ = echo_hp_state_ = {};
    noise_ = 0xD6A9E23Bu;
    predelay_.clear();
    bandwidth_state_ = 0;
    for (Allpass& a : diffusers_) a.line.clear();
    for (size_t s = 0; s < 2; ++s) {
        tank_mod_[s].line.clear();
        tank_ap_[s].line.clear();
        tank_d1_[s].clear();
        tank_d2_[s].clear();
        tank_damp_[s] = 0;
    }
}

void AudioEngine::consume() {
    const unsigned end = head_.load(std::memory_order_acquire);
    const uint64_t generation = transport_.load(std::memory_order_acquire);
    if (generation != last_transport_) {
        if (generation / kClearTransport != last_transport_ / kClearTransport) clear();
        else for (Voice& voice : voices_) voice.gate = 0;
        last_transport_ = generation;
    }
    unsigned tail = tail_.load(std::memory_order_relaxed);
    while (tail != end) {
        const Batch& batch = queue_[tail];
        if (batch.generation == generation) {
            settings_ = batch.sound;
            constexpr float left[kPartCount] = {0.72f, 0.61f, 0.72f, 0.77f};
            constexpr float right[kPartCount] = {0.61f, 0.74f, 0.72f, 0.69f};
            for (size_t p = 0; p < mix_.size(); ++p) {
                const PartSettings& s = settings_.parts[p];
                const float fader = settings_.audible(static_cast<int>(p)) ? unit(s.level) : 0.0f;
                Stereo pan{left[p], right[p]};
                if (s.pan != kPartPanDefaults[p]) {
                    const float angle = unit(s.pan) * (kTau / 4.0f);
                    const float power = std::hypot(left[p], right[p]);
                    pan = {s.pan == 100 ? 0.0f : power * std::cos(angle), power * std::sin(angle)};
                }
                mix_target_[p] = {{fader * pan[0], fader * pan[1]}, unit(s.delay), unit(s.reverb), cut_coefficient(unit(s.cutoff))};
            }
            master_target_ = unit(settings_.master);
            if (!master_ready_) master_ = master_target_;
            master_ready_ = true;
            const auto& fx = settings_.fx;
            delay_mode_ = settings_.delay_mode;
            delay_target_ = delay_sixteenths(delay_division(fx[DelayTime])) * 15.0f / batch.bpm * rate_;
            feedback_target_ = unit(fx[DelayFeedback]) * 1.25f; // near 85 the loop sustains; past it the saturation holds it
            const float tone = unit(fx[DelayTone]);
            const float lowpass = 1200.0f * std::pow(10.0f, tone) * (delay_mode_ == DelayMode::Tape ? 0.6f : 1.0f);
            echo_lp_target_ = 1.0f - std::exp(-kTau * lowpass / rate_);
            echo_hp_target_ = 1.0f - std::exp(-kTau * 60.0f * std::pow(10.0f, tone) / rate_);
            echo_target_ = unit(fx[DelayLevel]);
            room_target_ = unit(fx[ReverbLevel]);
            const bool frozen = fx[ReverbDecay] >= kReverbFreeze;
            constexpr float kHalfLoop = 0.3626f; // seconds around one half of the tank
            plate_decay_target_ = frozen ? 1.0f : std::pow(10.0f, -3.0f * kHalfLoop / reverb_decay_seconds(fx[ReverbDecay]));
            plate_damp_target_ = frozen ? 1.0f : 0.1f + 0.85f * unit(fx[ReverbTone]);
            plate_bandwidth_target_ = 0.35f + 0.6f * unit(fx[ReverbTone]);
            plate_input_target_ = frozen ? 0.0f : 1.0f;
            if (batch.count) {
                for (Voice& voice : voices_) voice.just_started = false;
                for (size_t i = 0; i < batch.count; ++i) start(batch.notes[i], batch.bpm, batch.gate);
            }
        }
        tail = (tail + 1) % kQueueSize;
    }
    tail_.store(tail, std::memory_order_release);
}

float AudioEngine::cut_coefficient(float amount) const {
    if (amount >= 1) return 1;
    return 1.0f - std::exp(-kTau * 150.0f * std::pow(80.0f, amount / 0.99f) / rate_);
}

void AudioEngine::start(const Note& note, int bpm, int gate) {
    const PartSettings& s = settings_.parts[note.part];
    if (!settings_.audible(note.part)) return;
    const uint8_t key = note.pitch;
    const size_t first = note.part * kVoices;
    // A free voice, else the quietest one fading out, else the oldest.
    const auto easier_to_take = [](const Voice& a, const Voice& b) {
        if (!a.active || !b.active) return !a.active && b.active;
        if ((a.gate == 0) != (b.gate == 0)) return a.gate == 0;
        return a.gate == 0 ? a.env < b.env : a.started < b.started;
    };
    Voice* voice = nullptr;
    for (size_t i = first; i < first + kVoices; ++i) {
        Voice& candidate = voices_[i];
        if (candidate.active && candidate.key == key) {
            voice = &candidate;
            break;
        }
        // A newly started voice has a quiet envelope. Keep it through the batch
        // so the next note of a chord can replace an older voice instead.
        if (candidate.just_started) continue;
        if (!voice || easier_to_take(candidate, *voice)) voice = &candidate;
    }
    if (!voice) return;

    const Voice previous = *voice;
    *voice = Voice{};
    Voice& v = *voice;
    v.active = v.attacking = v.just_started = true;
    v.key = key;
    v.started = ++started_;
    v.own_cut = note.filter < 0 ? -1.0f : cut_coefficient(static_cast<float>(note.filter) / kTop);
    v.cut = previous.active ? previous.cut : v.own_cut < 0 ? mix_target_[note.part].cutoff : v.own_cut;
    v.cut_state = previous.cut_state;
    v.engine = static_cast<Engine>(s.engine);
    // The macros: the pulse's value if one set it, else the part's knob.
    const auto macro = [](int8_t pulse, uint8_t knob) { return pulse < 0 ? unit(knob) : static_cast<float>(pulse) / kTop; };
    const float timbre = macro(note.timbre, s.timbre), morph = macro(note.morph, s.morph), harmo = macro(note.harmo, s.harmo);
    // One of `table`, `home` at HARMO's middle.
    const auto snap = [harmo](const auto& table, int home) {
        const int last = static_cast<int>(table.size()) - 1;
        return table[static_cast<size_t>(std::clamp(home + static_cast<int>(std::lround((harmo - 0.5f) * 2 * last)), 0, last))];
    };
    v.gate = static_cast<uint32_t>(std::max<int64_t>(1, (15ll * rate_ * (note.length ? 100 * note.length : gate)) / (100 * bpm)));
    v.increment = pitch_increment_[note.pitch];
    const float duration = macro(note.decay, s.decay);
    // A slow CHORD or NOISE still held at the same pitch is extended, not
    // swelled up again. Short ones are struck again like any other note.
    const bool held = (v.engine == Noise ? duration > 0.35f : v.engine == Chord && duration > 0.5f) &&
                      previous.engine == v.engine && previous.active && previous.key == key && previous.gate > 0;
    v.fade = previous.last + previous.fade;
    if (held) {
        v.env = previous.env;
        v.attacking = previous.attacking;
    }
    const auto index = static_cast<size_t>(voice - voices_.data());
    const float hz = v.increment * rate_;
    float attack = 0.004f, decay = 0.6f, release = 0.2f;
    switch (v.engine) {
    case Fm: { // harmo: the modulator's ratio; morph: feedback, round to rasping
        constexpr std::array<float, 8> ratios{0.25f, 0.5f, 1, 2, 3, 4, 5, 7};
        v.ratio = snap(ratios, 3);
        v.mod = 0.35f * timbre;
        v.bite = 0.8f * timbre * timbre;
        v.feedback = 0.22f * morph;
        v.mod_decay = decay_to_silence(0.38f + duration, rate_);
        v.sustain = 0.6f;
        v.gain = 0.22f;
        attack = 0.014f;
        decay = 0.35f + duration * 1.8f;
        release = 0.16f + duration * 0.65f;
        break;
    }
    case String:
    case Modal: {
        const float seconds = 0.25f * std::exp2(duration * 5); // 0.25 to 8
        Resonator& r = resonators_[index];
        if (v.engine == Modal) r.strike(hz, harmo, timbre, morph, seconds);
        else r.pluck(hz, harmo, timbre, morph, seconds, noise_);
        v.sustain = 1; // the body decays by itself
        v.gain = 0.34f;
        attack = 0.0015f;
        release = 0.25f + seconds * 0.5f;
        break;
    }
    case Chord: { // a stab at 0, a slow pad at Z
        const ChordTones tones = chord_tones(note.pitch, note.root, note.scale, harmo, morph);
        std::array<float, 4> pitches{};
        for (size_t i = 0; i < static_cast<size_t>(tones.count); ++i) pitches[i] = pitch_increment_[tones.keys[i]] * rate_;
        chords_[index].start(pitches.data(), tones.count, timbre, static_cast<float>(rate_), held);
        const float slow = std::max(0.0f, duration - 0.5f);
        v.sustain = std::min(0.8f, 1.3f * duration);
        v.gain = 0.2f;
        attack = 0.005f + 2 * slow * slow;
        decay = 0.18f + 1.8f * duration;
        release = 0.1f + 3 * duration * duration;
        if (held) v.fade -= ChordVoice(chords_[index]).next() * v.env * v.gain; // no jump to the new shape
        break;
    }
    case Noise: { // a tick at 0, a long swell at Z
        noises_[index].start(hz, harmo, timbre, morph, static_cast<float>(rate_), held);
        const float slow = std::max(0.0f, duration - 0.35f);
        v.sustain = std::clamp(1.8f * duration - 0.3f, 0.0f, 0.85f);
        // The filters need a moment to ring: short ticks get a push.
        v.gain = 0.30f * (1 + 2 * std::max(0.0f, 0.3f - duration));
        if (held) v.fade = previous.fade; // the same sound goes on
        attack = 0.0015f + 3 * slow * slow;
        decay = 0.05f + 1.2f * duration;
        release = 0.05f + 3.5f * duration * duration;
        break;
    }
    case kEngineCount: break;
    }
    // A short note still swells to full, or a long DECAY would silence it.
    if (v.engine == Chord || v.engine == Noise) v.gate = std::max(v.gate, static_cast<uint32_t>(attack * rate_) + 1);
    v.attack = 1.0f / (attack * rate_);
    v.decay = decay_to_silence(decay, rate_);
    v.release = decay_to_silence(release, rate_);
}

float AudioEngine::sine(float phase) const {
    const float position = (phase - std::floor(phase)) * kSineSize;
    // Extremely small negative phases can round up to one full turn.
    const size_t index = static_cast<size_t>(position) & (kSineSize - 1);
    return sine_[index] + (sine_[index + 1] - sine_[index]) * (position - static_cast<int>(position));
}

float AudioEngine::voice_sample(size_t index) {
    Voice& v = voices_[index];
    if (!v.active) return 0;
    if (v.gate == 0) {
        v.env *= v.release;
    } else {
        --v.gate;
        if (v.attacking) {
            v.env = std::min(v.env + v.attack, 1.0f);
            v.attacking = v.env < 1.0f;
        } else {
            v.env = v.sustain + (v.env - v.sustain) * v.decay;
        }
    }
    if (!v.attacking && v.env < 0.00015f) v.gate = 0;
    if (v.gate == 0 && v.env < 0.00015f && std::abs(v.fade) < 0.00015f) {
        v.active = false;
        v.last = v.fade = v.cut_state = 0;
        return 0;
    }

    float sample = 0;
    switch (v.engine) {
    case String:
    case Modal: sample = soft(resonators_[index].next(noise_)); break;
    case Chord: sample = chords_[index].next(); break;
    case Noise: sample = soft(0.8f * noises_[index].next(noise_)); break;
    default:
        // Averaging the last two outputs keeps high feedback from whistling.
        sample = sine(v.phase + sine(v.phase2) * (v.mod + v.bite + 0.02f) + v.feedback * v.filter_state);
        v.filter_state = 0.5f * (v.filter_state + sample);
        advance(v.phase, v.increment);
        advance(v.phase2, v.increment * v.ratio);
        v.mod = audible(v.mod * v.mod_decay);
    }
    v.last = sample * v.env * v.gain;
    const float output = v.last + v.fade;
    v.fade = audible(v.fade * steal_fade_);
    return output;
}

AudioEngine::Stereo AudioEngine::read_delay(float frames) const {
    const auto whole = static_cast<size_t>(frames);
    const size_t size = delay_.size();
    const size_t near = delay_pos_ >= whole ? delay_pos_ - whole : delay_pos_ + size - whole;
    const size_t far = near == 0 ? size - 1 : near - 1;
    const float t = frames - static_cast<float>(whole);
    return {delay_[near][0] + (delay_[far][0] - delay_[near][0]) * t,
            delay_[near][1] + (delay_[far][1] - delay_[near][1]) * t};
}

AudioEngine::Stereo AudioEngine::echo(const Stereo& in) {
    feedback_ = slew(feedback_, feedback_target_, slew_);
    echo_level_ = slew(echo_level_, echo_target_, slew_);
    echo_lp_ = slew(echo_lp_, echo_lp_target_, slew_);
    echo_hp_ = slew(echo_hp_, echo_hp_target_, slew_);
    const bool tape = delay_mode_ == DelayMode::Tape;
    Stereo out;
    if (tape) {
        // The tape glides to a new time, so the pitch bends, and it wobbles.
        tape_frames_ += (delay_target_ - tape_frames_) * tape_glide_;
        advance(wow_, 0.55f / rate_);
        advance(flutter_, 6.3f / rate_);
        const float frames = tape_frames_ * (1.0f + 0.0035f * sine(wow_)) + 0.00025f * rate_ * sine(flutter_);
        out = read_delay(std::max(1.0f, frames));
        tap_a_ = tap_b_ = delay_target_;
        tap_fade_ = 1;
    } else {
        // A new time crossfades from the old tap in 50 ms, without a glide.
        if (tap_fade_ >= 1 && std::abs(delay_target_ - tap_b_) > 0.5f) {
            tap_a_ = tap_b_;
            tap_b_ = delay_target_;
            tap_fade_ = 0;
        }
        out = read_delay(std::max(1.0f, tap_b_));
        if (tap_fade_ < 1) {
            const Stereo old = read_delay(std::max(1.0f, tap_a_));
            for (size_t ch = 0; ch < 2; ++ch) out[ch] = old[ch] + (out[ch] - old[ch]) * tap_fade_;
            tap_fade_ += crossfade_step_;
        }
        tape_frames_ = tap_b_;
    }
    Stereo back;
    for (size_t ch = 0; ch < 2; ++ch) {
        echo_lp_state_[ch] = audible(slew(echo_lp_state_[ch], out[ch], echo_lp_));
        echo_hp_state_[ch] = audible(slew(echo_hp_state_[ch], echo_lp_state_[ch], echo_hp_));
        const float band = echo_lp_state_[ch] - echo_hp_state_[ch];
        back[ch] = feedback_ * (tape ? soft(band * 1.6f) / 1.6f : soft(band));
    }
    Stereo write;
    if (delay_mode_ == DelayMode::PingPong) {
        // Everything enters on the left; each repeat crosses to the other side.
        write = {0.5f * (in[0] + in[1]) + back[1], back[0]};
    } else {
        write = {in[0] + back[0], in[1] + back[1]};
    }
    delay_[delay_pos_] = {audible(write[0]), audible(write[1])};
    if (++delay_pos_ == delay_.size()) delay_pos_ = 0;
    return {out[0] * echo_level_, out[1] * echo_level_};
}

AudioEngine::Stereo AudioEngine::plate(float in) {
    room_wet_ = slew(room_wet_, room_target_, slew_);
    plate_decay_ = slew(plate_decay_, plate_decay_target_, slew_);
    plate_damp_ = slew(plate_damp_, plate_damp_target_, slew_);
    plate_bandwidth_ = slew(plate_bandwidth_, plate_bandwidth_target_, slew_);
    plate_input_ = slew(plate_input_, plate_input_target_, slew_);

    predelay_.push(in * plate_input_);
    bandwidth_state_ = audible(slew(bandwidth_state_, predelay_.tap(predelay_length_), plate_bandwidth_));
    float x = bandwidth_state_;
    x = diffusers_[0].process(x, 0.75f);
    x = diffusers_[1].process(x, 0.75f);
    x = diffusers_[2].process(x, 0.625f);
    x = diffusers_[3].process(x, 0.625f);

    // The tank: two halves in a figure of eight, each slowly modulated.
    advance(plate_lfo_, 0.7f / rate_);
    const float end[2] = {tank_d2_[0].tap(tank_d2_length_[0]), tank_d2_[1].tap(tank_d2_length_[1])};
    for (size_t s = 0; s < 2; ++s) {
        const float feed = x + plate_decay_ * end[1 - s];
        const float wobble = plate_mod_length_[s] + plate_excursion_ * sine(plate_lfo_ + 0.25f * static_cast<float>(s));
        const float diffused = tank_mod_[s].process(feed, -0.7f, wobble);
        const float delayed = tank_d1_[s].tap(tank_d1_length_[s]);
        tank_d1_[s].push(diffused);
        tank_damp_[s] = audible(slew(tank_damp_[s], delayed, plate_damp_));
        tank_d2_[s].push(tank_ap_[s].process(tank_damp_[s] * plate_decay_, 0.5f));
    }

    const auto& t = plate_taps_;
    const float left = tank_d1_[1].tap(t[0]) + tank_d1_[1].tap(t[1]) - tank_ap_[1].line.tap(t[2]) +
                       tank_d2_[1].tap(t[3]) - tank_d1_[0].tap(t[4]) - tank_ap_[0].line.tap(t[5]) - tank_d2_[0].tap(t[6]);
    const float right = tank_d1_[0].tap(t[7]) + tank_d1_[0].tap(t[8]) - tank_ap_[0].line.tap(t[9]) +
                        tank_d2_[0].tap(t[10]) - tank_d1_[1].tap(t[11]) - tank_ap_[1].line.tap(t[12]) - tank_d2_[1].tap(t[13]);
    return {1.2f * left * room_wet_, 1.2f * right * room_wet_};
}

AudioEngine::Stereo AudioEngine::effects(const Stereo& delay_in, const Stereo& room_in) {
    const Stereo echoes = echo(delay_in);
    // A share of the echoes goes into the plate so the repeats sit in the room.
    const Stereo room = plate(0.5f * (room_in[0] + room_in[1]) + 0.25f * (echoes[0] + echoes[1]));
    return {echoes[0] + room[0], echoes[1] + room[1]};
}

void AudioEngine::render(float* stereo, size_t frames) {
    consume();
    for (size_t i = 0; i < frames; ++i) {
        Stereo dry{}, delay{}, room{};
        for (size_t p = 0; p < mix_.size(); ++p) {
            float sample = 0;
            for (size_t j = p * kVoices; j < (p + 1) * kVoices; ++j)
                if (Voice& v = voices_[j]; v.active) {
                    const float raw = voice_sample(j);
                    v.cut = slew(v.cut, v.own_cut < 0 ? mix_target_[p].cutoff : v.own_cut, slew_);
                    v.cut_state = v.cut == 1 ? raw : audible(slew(v.cut_state, raw, v.cut));
                    sample += v.cut_state;
                }
            Mix& m = mix_[p];
            const Mix& target = mix_target_[p];
            m.gain[0] = slew(m.gain[0], target.gain[0], slew_);
            m.gain[1] = slew(m.gain[1], target.gain[1], slew_);
            m.delay = slew(m.delay, target.delay, slew_);
            m.reverb = slew(m.reverb, target.reverb, slew_);
            const float l = sample * m.gain[0];
            const float r = sample * m.gain[1];
            dry[0] += l;
            dry[1] += r;
            delay[0] += l * m.delay;
            delay[1] += r * m.delay;
            room[0] += l * m.reverb;
            room[1] += r * m.reverb;
        }
        const Stereo wet = effects(delay, room);
        master_ = slew(master_, master_target_, slew_);
        for (size_t ch = 0; ch < 2; ++ch) {
            stereo[2 * i + ch] = limit((dry[ch] + wet[ch]) * master_);
        }
    }
}

} // namespace petri
