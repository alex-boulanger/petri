#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace spore {

// One plucked or struck body: the STRING and MODAL engines (ADR 0009).
// Small models of our own, in the spirit of Mutable Instruments' Rings.
// All macros are 0-1. strike() may run in the audio callback: no allocation.
class Resonator {
public:
    void prepare(int sample_rate);
    // STRING. harmo: one string, detuned pair, with an octave, with a fifth,
    // then stiffer and stiffer (metal). timbre: felt to pick. morph: plucked
    // in the middle (hollow) to next to the bridge (thin).
    void pluck(float hz, float harmo, float timbre, float morph, float seconds, uint32_t& noise);
    // MODAL. harmo: string, tube, wood, bell, glass, metal. timbre: mallet hardness
    // and how long the high partials ring. morph: where it is struck.
    void strike(float hz, float harmo, float timbre, float morph, float seconds);
    float next(uint32_t& noise);

private:
    struct String {
        std::vector<float> line; // a power of two
        size_t pos = 0, whole = 1;
        float fraction = 0, tuned = 0, last = 0; // first-order allpass for the rest of the length
        float damp = 1, low = 0, loop = 0;
        float stiff = 0;
        std::array<float, 4> stretch{};
        float gain = 0;
        void excite(float rate, float hz, float timbre, float morph, float seconds, float stiffness, float level, uint32_t& noise);
        float next();
    };
    static constexpr size_t kPartials = 12;

    float rate_ = 48000;
    bool modal_ = false;
    std::array<String, 2> strings_;
    std::array<float, kPartials> re_{}, im_{}, cos_{}, sin_{};
    float click_ = 0, click_decay_ = 0;
};

float white(uint32_t& state); // -1 to 1

} // namespace spore
