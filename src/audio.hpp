#pragma once

#include "sim.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace spore {

const char* preset_name(Part part, int preset);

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
        uint32_t gate = 0;
        float phase = 0, phase2 = 0, drift = 0, increment = 0, ratio = 0;
        float env = 0, attack = 0, decay = 0, sustain = 0, release = 0;
        float brightness = 0, mod = 0, mod_decay = 0, filter = 0, filter_state = 0;
        float last = 0, fade = 0;
    };
    struct Mix {
        Stereo gain{};
        float delay = 0, reverb = 0, cutoff = 1;
    };
    struct DelayLine {
        std::vector<float> samples;
        size_t index = 0;
        float damp = 0;
        void clear();
        float read() const { return samples[index]; }
        void write(float value);
    };

    void start(const Note& note, int bpm, int gate);
    void clear();
    void consume();
    float sine(float phase) const;
    float voice_sample(Voice& voice, Part part);
    Stereo effects(const Stereo& delay_in, const Stereo& room_in);

    static constexpr unsigned kQueueSize = 32;
    static constexpr size_t kSineSize = 2048;
    static constexpr std::array<size_t, kPartCount + 1> kVoiceOffsets{0, 4, 8, 10, 12};
    std::array<Batch, kQueueSize> queue_{};
    std::atomic<unsigned> head_{0}, tail_{0};
    std::atomic<uint64_t> transport_{0}; // upper bits count hard clears, lower bits invalidate queued batches
    uint64_t last_transport_ = 0;

    int rate_ = 0;
    SoundSettings settings_;
    std::array<Voice, kVoiceOffsets.back()> voices_{};
    std::array<Mix, kPartCount> mix_{}, mix_target_{};
    std::array<float, kPartCount> filter_state_{};
    float master_ = 1, master_target_ = 1;
    bool master_ready_ = false;
    std::array<float, kSineSize + 1> sine_{};
    std::array<float, 128> pitch_increment_{};
    uint32_t noise_ = 0xD6A9E23Bu;
    float slew_ = 0, steal_fade_ = 0;
    std::vector<Stereo> delay_;
    size_t delay_pos_ = 0, delay_valid_ = 0;
    float delay_frames_ = 0, delay_target_ = 0;
    float feedback_ = 0, feedback_target_ = 0, room_wet_ = 0, room_target_ = 0;
    Stereo delay_filter_{};
    std::array<std::array<DelayLine, 4>, 2> comb_;
    std::array<std::array<DelayLine, 2>, 2> allpass_;
};

} // namespace spore
