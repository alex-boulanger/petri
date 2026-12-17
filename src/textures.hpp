#pragma once

#include <array>
#include <cstdint>

namespace petri {

// The CHORD and NOISE engines (ADR 0011), one object per voice. Small models
// of our own. All macros are 0-1. start() may run in the audio callback.

// Up to four oscillators, from sines to a bright, brassy edge.
class ChordVoice {
public:
    // With `held` the tones go on from where they are.
    void start(const float* hz, int count, float timbre, float rate, bool held);
    float next();

private:
    std::array<float, 4> phase_{}, step_{}, edge_{};
    int count_ = 0;
    float gain_ = 0;
};

// Noise through two band-pass filters tuned to the note.
class NoiseVoice {
public:
    // harmo: where the second filter sits, from the note itself to three
    // octaves up. timbre: single drops to dense hiss. morph: a wide wind that
    // wanders, to a narrow whistle that stays in tune. With `held` the sound
    // glides there from what is playing.
    void start(float hz, float harmo, float timbre, float morph, float rate, bool held);
    float next(uint32_t& noise);

private:
    struct Filter {
        float low = 0, band = 0; // state
        float a1 = 0, a2 = 0, a3 = 0, gain = 0;
        void tune(float hz, float damping, float rate);
        float next(float x);
    };
    void retune();
    std::array<Filter, 2> filters_;
    struct Shape {
        float pitch = 0, second = 0, density = 0, damping = 0, wander = 0; // the first four are log2
    } now_, target_;
    float rate_ = 48000, chance_ = 1, level_ = 1, drift_ = 0;
    int until_tune_ = 0;
};

} // namespace petri
