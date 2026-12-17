#include "textures.hpp"
#include "resonator.hpp"

#include <algorithm>
#include <cmath>

namespace petri {
namespace {

// sin(2 pi phase) within 0.1%, for a phase from -1 to 2.
float quick_sine(float phase) {
    phase -= std::floor(phase);
    const float x = 1 - 2 * phase; // 1 to -1
    const float y = 4 * x * (1 - std::abs(x));
    return y + 0.225f * (y * std::abs(y) - y);
}

constexpr int kTuneEvery = 32; // samples between filter updates
constexpr float kPi = 3.14159265359f;

} // namespace

void ChordVoice::start(const float* hz, int count, float timbre, float rate, bool held) {
    count_ = std::clamp(count, 1, 4);
    for (int i = 0; i < count_; ++i) {
        const auto k = static_cast<size_t>(i);
        // A couple of cents apart, so octaves and fifths breathe.
        step_[k] = hz[i] * (1 + 0.0007f * static_cast<float>(i * 5 % 4 - 1)) / rate;
        // High tones get less edge, or it would fold back as hiss.
        edge_[k] = 0.36f * timbre * timbre * std::clamp(1.25f - hz[i] / 3200, 0.1f, 1.0f);
        if (!held) phase_[k] = static_cast<float>(i) * 0.31f;
    }
    gain_ = 1 / std::sqrt(static_cast<float>(count_));
}

float ChordVoice::next() {
    float sum = 0;
    for (size_t i = 0; i < static_cast<size_t>(count_); ++i) {
        sum += quick_sine(phase_[i] + edge_[i] * quick_sine(phase_[i]));
        phase_[i] += step_[i];
        if (phase_[i] >= 1) phase_[i] -= 1;
    }
    return sum * gain_;
}

void NoiseVoice::Filter::tune(float hz, float damping, float rate) {
    hz = std::clamp(hz, 20.0f, rate * 0.3f);
    const float g = std::tan(kPi * hz / rate);
    a1 = 1 / (1 + g * (g + damping));
    a2 = g * a1;
    a3 = g * a2;
    gain = std::sqrt(damping * rate / (kPi * hz)); // the same loudness at any width and pitch
}

float NoiseVoice::Filter::next(float x) {
    const float v3 = x - low;
    const float v1 = a1 * band + a2 * v3;
    const float v2 = low + a2 * band + a3 * v3;
    band = 2 * v1 - band;
    low = 2 * v2 - low;
    return v1 * gain;
}

void NoiseVoice::start(float hz, float harmo, float timbre, float morph, float rate, bool held) {
    constexpr std::array<float, 7> seconds{1, 1.5f, 2, 3, 4, 6, 8};
    rate_ = rate;
    target_.pitch = std::log2(hz);
    target_.second = std::log2(seconds[static_cast<size_t>(std::lround(std::clamp(harmo, 0.0f, 1.0f) * 6))]);
    target_.density = -10.5f * (1 - timbre);
    target_.damping = 0.4f - 7.0f * morph; // 1.3 down to 0.01
    target_.wander = 1.3f * (1 - morph) * (1 - morph);
    if (!held) {
        now_ = target_;
        for (Filter& f : filters_) f = Filter{};
    }
    until_tune_ = 0;
}

void NoiseVoice::retune() {
    const float glide = 1 - std::exp(-kTuneEvery / (0.03f * rate_));
    for (float Shape::* field : {&Shape::pitch, &Shape::second, &Shape::density, &Shape::damping, &Shape::wander})
        now_.*field += (target_.*field - now_.*field) * glide;
    drift_ += 0.21f * kTuneEvery / rate_;
    if (drift_ >= 13) drift_ -= 13;
    // Two slow swings that don't line up, so the filters wander rather than sweep.
    const float a = quick_sine(drift_) * 0.7f + quick_sine(drift_ * 2.6154f) * 0.3f;
    const float b = quick_sine(drift_ * 1.6154f + 0.25f);
    const float damping = std::exp2(now_.damping);
    filters_[0].tune(std::exp2(now_.pitch + now_.wander * a), damping, rate_);
    filters_[1].tune(std::exp2(now_.pitch + now_.second + now_.wander * b), damping, rate_);
    chance_ = std::exp2(now_.density);
    level_ = std::exp2(-0.36f * now_.density) / chance_; // sparse drops are louder, but not by all they lose
}

float NoiseVoice::next(uint32_t& noise) {
    if (until_tune_-- <= 0) {
        until_tune_ = kTuneEvery - 1;
        retune();
    }
    const float n = white(noise);
    const float x = std::abs(n) < chance_ ? n * level_ : 0.0f;
    return filters_[0].next(x) + 0.6f * filters_[1].next(x) + 1e-18f;
}

} // namespace petri
