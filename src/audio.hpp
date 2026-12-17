#pragma once

#include "resonator.hpp"
#include "sim.hpp"
#include "textures.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace spore {

// The clock thread publishes complete blocks of controls and triggers. The
// audio callback owns all DSP state and consumes the queue at buffer boundaries.
// Transport changes can invalidate pending blocks even when the queue is full.
class AudioEngine {
public:
    void prepare(int sample_rate); // before starting the audio callback
    int sample_rate() const { return rate_; }
    bool submit(const SoundSettings& sound, int bpm, int gate, const TickResult* tick);
    void silence(bool clear_tails);
    void render(float* stereo, size_t frames);

private:
    using Stereo = std::array<float, 2>;

    struct Batch {
        uint64_t generation = 0;
        SoundSettings sound;
        int bpm = 120, gate = 50;
        size_t count = 0;
        std::array<Note, kMaxNotesPerTick> notes{};
    };
    struct Voice {
        bool active = false, attacking = false, just_started = false;
        uint8_t key = 0;
        Engine engine = Fm;
        uint32_t gate = 0;
        float phase = 0, phase2 = 0, increment = 0, ratio = 0;
        float env = 0, attack = 0, decay = 0, sustain = 0, release = 0;
        uint32_t started = 0; // counts notes, to find the oldest voice
        float mod = 0, mod_decay = 0, filter_state = 0;
        float last = 0, fade = 0;
        // Low-pass: the note's own FILTER, or the part's when `own_cut` is below 0.
        float own_cut = -1, cut = 1, cut_state = 0;
        float bite = 0, feedback = 0; // FM: TIMBRE's steady depth, on top of `mod`, and MORPH
        float gain = 1;               // evens out the engines
    };
    struct Mix {
        Stereo gain{};
        float delay = 0, reverb = 0, cutoff = 1; // `cutoff` is only used as a target: the voices glide to it
    };
    // A ring buffer: push() one sample; tap(1) is the newest, tap(size) the
    // oldest.
    struct Line {
        std::vector<float> samples;
        size_t pos = 0;
        void resize(size_t n);
        void clear();
        void push(float value);
        float tap(size_t d) const;
        float tap(float d) const; // fractional, linear interpolation
    };
    struct Allpass {
        Line line;
        size_t length = 1;
        float process(float x, float g);
        float process(float x, float g, float delay); // modulated length
    };

    void start(const Note& note, int bpm, int gate);
    void clear();
    void consume();
    float sine(float phase) const;
    float voice_sample(size_t index);
    float cut_coefficient(float amount) const; // FILTER, 0-1, as a one-pole step
    Stereo effects(const Stereo& delay_in, const Stereo& room_in);
    Stereo echo(const Stereo& in);
    Stereo plate(float in);
    Stereo read_delay(float frames) const;

    static constexpr unsigned kQueueSize = 32;
    static constexpr size_t kSineSize = 2048;
    static constexpr size_t kVoices = 4; // per track
    std::array<Batch, kQueueSize> queue_{};
    std::atomic<unsigned> head_{0}, tail_{0};
    std::atomic<uint64_t> transport_{0}; // upper bits count hard clears, lower bits invalidate queued batches
    uint64_t last_transport_ = 0;

    int rate_ = 0;
    SoundSettings settings_;
    std::array<Voice, kVoices * kPartCount> voices_{};
    // Each voice has one of each, as any track can use any engine.
    std::array<Resonator, kVoices * kPartCount> resonators_;
    std::array<ChordVoice, kVoices * kPartCount> chords_;
    std::array<NoiseVoice, kVoices * kPartCount> noises_;
    std::array<Mix, kPartCount> mix_{}, mix_target_{};
    float master_ = 1, master_target_ = 1;
    bool master_ready_ = false;
    std::array<float, kSineSize + 1> sine_{};
    std::array<float, 128> pitch_increment_{};
    uint32_t started_ = 0;
    uint32_t noise_ = 0xD6A9E23Bu;
    float slew_ = 0, steal_fade_ = 0;
    // Delay (ADR 0005 §2): one stereo buffer, two taps crossfaded on a
    // time change, or one gliding tap in TAPE mode.
    std::vector<Stereo> delay_;
    size_t delay_pos_ = 0;
    DelayMode delay_mode_ = DelayMode::PingPong;
    float delay_target_ = 0, tap_a_ = 0, tap_b_ = 0, tap_fade_ = 1, tape_frames_ = 0;
    float wow_ = 0, flutter_ = 0, tape_glide_ = 0, crossfade_step_ = 0;
    float feedback_ = 0, feedback_target_ = 0, echo_level_ = 0, echo_target_ = 0;
    float echo_lp_ = 1, echo_hp_ = 0, echo_lp_target_ = 1, echo_hp_target_ = 0;
    Stereo echo_lp_state_{}, echo_hp_state_{};
    // Reverb (ADR 0005 §1): a Dattorro plate.
    Line predelay_;
    size_t predelay_length_ = 1;
    float bandwidth_state_ = 0, plate_lfo_ = 0;
    std::array<Allpass, 4> diffusers_;
    std::array<Allpass, 2> tank_mod_, tank_ap_;
    std::array<Line, 2> tank_d1_, tank_d2_;
    std::array<size_t, 2> tank_d1_length_{}, tank_d2_length_{};
    std::array<float, 2> tank_damp_{};
    float plate_mod_length_[2] = {}, plate_excursion_ = 0;
    std::array<size_t, 14> plate_taps_{};
    float room_wet_ = 0, room_target_ = 0, plate_decay_ = 0, plate_decay_target_ = 0;
    float plate_damp_ = 1, plate_damp_target_ = 1, plate_bandwidth_ = 1, plate_bandwidth_target_ = 1;
    float plate_input_ = 1, plate_input_target_ = 1; // 0 while frozen
};

} // namespace spore
