#include "audio.hpp"

#include <algorithm>
#include <cmath>

namespace spore {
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

const char* preset_name(Part part, int preset) {
    static const char* names[kPartCount][2] = {
        {"SOFT KEYS", "ROUND BASS"}, {"GLASS", "STRUCK WIRE"},
        {"LOW WIND", "SLOW CHOIR"}, {"DUST", "HOLLOW"},
    };
    return names[part][preset];
}

void AudioEngine::DelayLine::clear() {
    std::fill(samples.begin(), samples.end(), 0.0f);
    index = 0;
    damp = 0;
}

void AudioEngine::DelayLine::write(float value) {
    samples[index] = audible(value);
    if (++index == samples.size()) index = 0;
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

    // Dotted eighth at the minimum supported tempo (40 BPM), plus interpolation guard.
    delay_.assign(static_cast<size_t>(1.125 * rate_) + 3, {});
    delay_frames_ = delay_target_ = 0.375f * rate_;
    for (size_t ch = 0; ch < 2; ++ch) {
        constexpr int comb_lengths[] = {1423, 1559, 1777, 1999};
        constexpr int allpass_lengths[] = {557, 211};
        const auto frames = [&](int base) { return static_cast<size_t>((base + 23 * ch) * rate_ / 48000); };
        for (size_t i = 0; i < comb_[ch].size(); ++i) comb_[ch][i].samples.assign(std::max<size_t>(1, frames(comb_lengths[i])), 0);
        for (size_t i = 0; i < allpass_[ch].size(); ++i)
            allpass_[ch][i].samples.assign(std::max<size_t>(1, frames(allpass_lengths[i])), 0);
    }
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
    filter_state_.fill(0);
    master_ready_ = false;
    delay_pos_ = delay_valid_ = 0;
    delay_filter_ = {};
    noise_ = 0xD6A9E23Bu;
    for (auto& channel : comb_)
        for (auto& line : channel) line.clear();
    for (auto& channel : allpass_)
        for (auto& line : channel) line.clear();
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
            constexpr float gain[kPartCount] = {0.22f, 0.24f, 0.25f, 0.24f};
            for (size_t p = 0; p < mix_.size(); ++p) {
                const PartSettings& s = settings_.parts[p];
                const float fader = s.mute ? 0.0f : unit(s.level) * gain[p];
                Stereo pan{left[p], right[p]};
                if (s.pan != kPartPanDefaults[p]) {
                    const float angle = unit(s.pan) * (kTau / 4.0f);
                    const float power = std::hypot(left[p], right[p]);
                    pan = {s.pan == 100 ? 0.0f : power * std::cos(angle), power * std::sin(angle)};
                }
                float cutoff = 1;
                if (s.cutoff < 100) {
                    const float hz = 150.0f * std::pow(80.0f, s.cutoff / 99.0f);
                    cutoff = 1.0f - std::exp(-kTau * hz / rate_);
                }
                mix_target_[p] = {{fader * pan[0], fader * pan[1]}, unit(s.delay), unit(s.reverb), cutoff};
            }
            master_target_ = unit(settings_.master);
            if (!master_ready_) master_ = master_target_;
            master_ready_ = true;
            delay_target_ = (45.0f / batch.bpm) * rate_;
            feedback_target_ = unit(settings_.fx[DelayFeedback]) * 0.85f;
            room_target_ = unit(settings_.fx[ReverbReturn]);
            if (batch.count) {
                for (Voice& voice : voices_) voice.just_started = false;
                for (size_t i = 0; i < batch.count; ++i) start(batch.notes[i], batch.bpm, batch.gate);
            }
        }
        tail = (tail + 1) % kQueueSize;
    }
    tail_.store(tail, std::memory_order_release);
}

void AudioEngine::start(const Note& note, int bpm, int gate) {
    const PartSettings& s = settings_.parts[note.part];
    if (s.mute) return;
    const uint8_t key = note.part == Percussion ? note.drum : note.pitch;
    Voice* voice = nullptr;
    for (size_t i = kVoiceOffsets[note.part]; i < kVoiceOffsets[note.part + 1]; ++i) {
        Voice& candidate = voices_[i];
        if (candidate.active && candidate.key == key) {
            voice = &candidate;
            break;
        }
        // A newly started voice has a quiet envelope. Keep it through the batch
        // so the next note of a chord can replace an older voice instead.
        if (candidate.just_started) continue;
        if (!voice || !candidate.active || (voice->active && candidate.env < voice->env)) voice = &candidate;
    }
    if (!voice) return;

    const Voice previous = *voice;
    *voice = Voice{};
    Voice& v = *voice;
    v.active = v.attacking = v.just_started = true;
    v.key = key;
    if (note.part == Drone && previous.active && previous.key == key && previous.gate > 0) {
        // The same held pitch is extended without another swell.
        v.phase = previous.phase;
        v.phase2 = previous.phase2;
        v.drift = previous.drift;
        v.env = previous.env;
        v.attacking = previous.attacking;
        v.filter_state = previous.filter_state;
    } else {
        v.fade = previous.last + previous.fade;
    }
    v.gate = static_cast<uint32_t>(std::max<int64_t>(1, (15ll * rate_ * (note.length ? 100 * note.length : gate)) / (100 * bpm)));
    v.increment = pitch_increment_[note.pitch];
    v.brightness = unit(s.brightness);
    const float duration = unit(s.decay);
    const bool alt = s.preset != 0;
    float attack = 0.004f, decay = 0.6f, release = 0.2f;
    switch (note.part) {
    case Tone:
        v.ratio = alt ? 1.0f : 2.0f;
        v.mod = (alt ? 0.09f : 0.03f) + v.brightness * 0.28f;
        v.mod_decay = decay_to_silence(0.38f + duration, rate_);
        v.sustain = alt ? 0.70f : 0.52f;
        attack = 0.014f;
        decay = 0.35f + duration * 1.8f;
        release = 0.16f + duration * 0.65f;
        break;
    case Pluck:
        v.ratio = alt ? 3.01f : 2.76f;
        v.mod = 0.12f + v.brightness * 0.7f;
        v.mod_decay = decay_to_silence(0.10f + duration * 0.45f, rate_);
        decay = 0.40f + duration * 2.3f;
        release = 0.25f + duration * 0.85f;
        break;
    case Drone:
        v.ratio = alt ? 2.003f : 1.006f;
        v.mod = alt ? 0.22f : 0.37f;
        v.filter = 0.012f + v.brightness * 0.08f;
        v.sustain = 0.78f;
        attack = 0.55f + duration * 2.6f;
        decay = 2.0f;
        release = 0.65f + duration * 3.2f;
        break;
    case Percussion: {
        constexpr float bases[] = {47.0f, 240.0f, 320.0f};
        v.increment = bases[key] * (alt ? 1.3f : 1.0f) / rate_;
        v.mod = key == 0 ? 2.8f : 0.65f;
        v.mod_decay = decay_to_silence(0.055f, rate_);
        v.filter = 0.065f + 0.23f * v.brightness;
        attack = 0.0015f;
        decay = (key == 0 ? 0.14f : 0.055f) + duration * (alt ? 0.32f : 0.22f);
        release = decay;
        break;
    }
    case kPartCount: break;
    }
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

float AudioEngine::voice_sample(Voice& v, Part part) {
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
        v.last = v.fade = 0;
        return 0;
    }

    float sample;
    if (part == Tone || part == Pluck) {
        const float index = v.mod + (part == Tone ? 0.02f : 0.0f);
        sample = sine(v.phase + sine(v.phase2) * index);
        advance(v.phase, v.increment);
        advance(v.phase2, v.increment * v.ratio);
        v.mod = audible(v.mod * v.mod_decay);
    } else {
        noise_ ^= noise_ << 13;
        noise_ ^= noise_ >> 17;
        noise_ ^= noise_ << 5;
        const float noise = static_cast<float>(noise_ >> 8) * (1.0f / 8388608.0f) - 1.0f;
        v.filter_state = slew(v.filter_state, noise, v.filter);
        if (part == Drone) {
            const float drift = sine(v.drift);
            sample = 0.60f * sine(v.phase) + v.mod * sine(v.phase2) + (0.10f + 0.20f * v.brightness) * v.filter_state;
            advance(v.drift, 0.19f / rate_);
            advance(v.phase, v.increment * (1.0f + 0.004f * drift));
            advance(v.phase2, v.increment * (v.ratio - 0.006f * drift));
        } else {
            const float body = sine(v.phase);
            if (v.key == 0) sample = body * 0.93f + 0.17f * v.filter_state;
            else if (v.key == 1) sample = 0.39f * body + 0.60f * v.filter_state;
            else sample = (noise - v.filter_state) * 0.67f;
            advance(v.phase, v.increment * (1.0f + v.mod));
            v.mod = audible(v.mod * v.mod_decay);
        }
    }
    v.last = sample * v.env;
    const float output = v.last + v.fade;
    v.fade = audible(v.fade * steal_fade_);
    return output;
}

AudioEngine::Stereo AudioEngine::effects(const Stereo& delay_in, const Stereo& room_in) {
    delay_frames_ = slew(delay_frames_, delay_target_, slew_);
    feedback_ = slew(feedback_, feedback_target_, slew_);
    room_wet_ = slew(room_wet_, room_target_, slew_);
    const size_t tap = static_cast<size_t>(delay_frames_);
    Stereo echo{};
    if (delay_valid_ > tap) {
        const size_t near = delay_pos_ >= tap ? delay_pos_ - tap : delay_pos_ + delay_.size() - tap;
        const size_t far = near == 0 ? delay_.size() - 1 : near - 1;
        for (size_t ch = 0; ch < 2; ++ch)
            echo[ch] = slew(delay_[near][ch], delay_[far][ch], delay_frames_ - tap);
    }
    Stereo wet{};
    for (size_t ch = 0; ch < 2; ++ch) {
        delay_filter_[ch] = audible(slew(delay_filter_[ch], echo[ch], 0.15f));
        float room = 0;
        for (DelayLine& line : comb_[ch]) {
            const float output = line.read();
            line.damp = audible(slew(line.damp, output, 0.19f));
            line.write(0.25f * room_in[ch] + 0.78f * line.damp);
            room += output;
        }
        for (DelayLine& line : allpass_[ch]) {
            const float delayed = line.read();
            line.write(room + 0.48f * delayed);
            room = delayed - 0.48f * room;
        }
        wet[ch] = 0.54f * echo[ch] + room * room_wet_;
    }
    delay_[delay_pos_] = {delay_in[0] + feedback_ * delay_filter_[1], delay_in[1] + feedback_ * delay_filter_[0]};
    if (++delay_pos_ == delay_.size()) delay_pos_ = 0;
    if (delay_valid_ < delay_.size()) ++delay_valid_;
    return wet;
}

void AudioEngine::render(float* stereo, size_t frames) {
    consume();
    for (size_t i = 0; i < frames; ++i) {
        Stereo dry{}, delay{}, room{};
        for (size_t p = 0; p < mix_.size(); ++p) {
            float sample = 0;
            for (size_t j = kVoiceOffsets[p]; j < kVoiceOffsets[p + 1]; ++j)
                sample += voice_sample(voices_[j], static_cast<Part>(p));
            Mix& m = mix_[p];
            const Mix& target = mix_target_[p];
            m.gain[0] = slew(m.gain[0], target.gain[0], slew_);
            m.gain[1] = slew(m.gain[1], target.gain[1], slew_);
            m.delay = slew(m.delay, target.delay, slew_);
            m.reverb = slew(m.reverb, target.reverb, slew_);
            m.cutoff = slew(m.cutoff, target.cutoff, slew_);
            filter_state_[p] = m.cutoff == 1 ? sample : audible(slew(filter_state_[p], sample, m.cutoff));
            const float l = filter_state_[p] * m.gain[0];
            const float r = filter_state_[p] * m.gain[1];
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
            const float x = (dry[ch] + wet[ch]) * master_;
            stereo[2 * i + ch] = x / (1.0f + std::abs(x));
        }
    }
}

} // namespace spore
