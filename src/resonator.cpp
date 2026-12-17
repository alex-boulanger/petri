#include "resonator.hpp"

#include <algorithm>
#include <cmath>

namespace spore {
namespace {

constexpr float kTau = 6.28318530718f;

float onepole(float hz, float rate) { return 1.0f - std::exp(-kTau * std::min(hz, rate * 0.45f) / rate); }
float silent(float x) { return std::abs(x) < 1e-15f ? 0.0f : x; }

// How much more the ear makes of a partial than of the fundamental at `hz`.
float presence(float partial_hz, float hz) {
    const auto weight = [](float f) { return f * f / (f * f + 500.0f * 500.0f); };
    return weight(partial_hz) / weight(hz);
}

} // namespace

float white(uint32_t& s) {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return static_cast<float>(s >> 8) * (1.0f / 8388608.0f) - 1.0f;
}

void Resonator::prepare(int sample_rate) {
    rate_ = static_cast<float>(sample_rate);
    size_t size = 1;
    while (size < static_cast<size_t>(sample_rate / 20 + 8)) size *= 2; // down to 20 Hz
    for (String& s : strings_) {
        s = String{};
        s.line.assign(size, 0.0f);
    }
    re_.fill(0);
    im_.fill(0);
    click_ = 0;
}

void Resonator::String::excite(float rate, float hz, float timbre, float morph, float seconds, float stiffness, float level,
                               uint32_t& noise) {
    gain = level;
    if (level == 0) return;
    const float period = rate / hz, w = kTau / period;
    // The loop: low-pass (the string losing its highs), allpasses that make
    // high partials run ahead (stiffness), and the delay line. Each one's delay
    // at the fundamental is taken off the line, so every setting stays in tune.
    damp = onepole(1500 + hz * 6 + 15000 * timbre * timbre, rate);
    const float a = 1 - damp;
    const float lag = std::atan2(a * std::sin(w), 1 - a * std::cos(w)) / w;
    stiff = -0.82f * stiffness;
    const auto stretch_lag = [&] {
        if (stiff == 0) return 0.0f; // next() skips them
        return stretch.size() * (1 - 2 / w * std::atan2(stiff * std::sin(w), 1 + stiff * std::cos(w)));
    };
    while (stiff != 0 && stretch_lag() > 0.35f * period) stiff = stiff < -0.05f ? stiff * 0.9f : 0.0f;
    const float rest = std::max(1.6f, period - lag - stretch_lag());
    whole = static_cast<size_t>(rest - 0.5f);
    const float d = rest - static_cast<float>(whole); // 0.5 to 1.5
    fraction = (1 - d) / (1 + d);
    const float loss = damp / std::sqrt(1 - 2 * a * std::cos(w) + a * a);
    loop = std::min(0.99995f, std::pow(10.0f, -3 / (seconds * hz)) / loss);

    // One period of a string plucked at a point is a pulse wave; where it is
    // plucked sets the pulse's width. A felt rounds it, a pick adds scrape.
    const size_t mask = line.size() - 1, n = whole + 2;
    const float width = 0.5f - 0.44f * morph;
    const float soften = onepole(hz * 1.2f * std::pow(16000 / (hz * 1.2f), timbre), rate);
    const float scrape = 0.5f * timbre * timbre * timbre;
    float smooth = 0, mean = 0, plain = 0, heard = 0;
    for (size_t i = 0; i < 2 * n; ++i) {
        // One whole pulse fills the line, however much of the period the filters take.
        const float x = (static_cast<float>(i % n) < width * static_cast<float>(n) ? 1 - width : -width) + scrape * white(noise);
        smooth += soften * (x - smooth);
        if (i < n) continue;
        line[i - n] = smooth;
        mean += smooth;
    }
    mean /= static_cast<float>(n);
    const float ear = onepole(500, rate);
    float lowpart = 0;
    for (size_t i = 0; i < n; ++i) {
        const float x = line[i] -= mean;
        lowpart += ear * (x - lowpart);
        plain += x * x;
        heard += (x - lowpart) * (x - lowpart);
    }
    // Halfway between equal power and equal presence, so TIMBRE and MORPH
    // change the character more than the volume.
    const float power = plain / n, present = heard / n / presence(hz, 1e6f);
    const float scale = 0.65f / std::sqrt(std::sqrt(power * present) + 1e-9f);
    for (size_t i = 0; i < n; ++i) line[i] *= scale;
    pos = n & mask;
    low = tuned = last = 0;
    stretch.fill(0);
}

float Resonator::String::next() {
    const size_t mask = line.size() - 1;
    const float x = line[(pos - whole) & mask];
    float y = fraction * (x - tuned) + last;
    tuned = silent(y);
    last = x;
    low = silent(low + damp * (y - low));
    y = low;
    if (stiff != 0)
        for (float& z : stretch) {
            const float out = stiff * y + z;
            z = y - stiff * out;
            y = out;
        }
    line[pos] = silent(y * loop);
    pos = (pos + 1) & mask;
    return y * gain;
}

void Resonator::pluck(float hz, float harmo, float timbre, float morph, float seconds, uint32_t& noise) {
    modal_ = false;
    hz = std::clamp(hz, 20.0f, rate_ / 8);
    // HARMO snaps to musical companions; only the last part leaves the scale.
    float ratio = 1, second = 0, stiffness = 0;
    if (harmo >= 0.6f) stiffness = 0.25f + 0.75f * (harmo - 0.6f) / 0.4f;
    else if (harmo >= 0.45f) ratio = 1.5f, second = 0.7f;
    else if (harmo >= 0.3f) ratio = 2, second = 0.7f;
    else if (harmo >= 0.12f) ratio = 1.002f + 0.02f * (harmo - 0.12f), second = 0.8f;
    const float share = 1 / std::sqrt(1 + second * second);
    strings_[0].excite(rate_, hz, timbre, morph, seconds, stiffness, share, noise);
    strings_[1].excite(rate_, std::min(hz * ratio, rate_ / 8), timbre, morph, seconds, 0, second * share, noise);
}

void Resonator::strike(float hz, float harmo, float timbre, float morph, float seconds) {
    modal_ = true;
    static constexpr float kMaterials[][kPartials] = {
        {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12},                                       // string-like
        {1, 3, 5, 7, 9, 11, 13, 15, 17, 19, 21, 23},                                   // tube: odd partials only
        {1, 4, 10, 16, 20, 24, 28, 32, 36, 40, 44, 48},                                // wood, tuned like a marimba
        {0.5f, 1, 1.2f, 1.5f, 2, 2.5f, 3, 4, 5.33f, 6.67f, 8, 10.7f},                  // church bell
        {1, 2.02f, 2.76f, 4.1f, 5.4f, 7.1f, 8.93f, 11, 13.3f, 16, 18.6f, 22},          // glass
        {1, 1.41f, 1.93f, 2.58f, 3.17f, 3.79f, 4.41f, 5.12f, 5.93f, 6.8f, 7.7f, 8.6f}, // metal plate
    };
    // Snapped: halfway between two materials nothing is in tune.
    constexpr int count = sizeof(kMaterials) / sizeof(kMaterials[0]);
    const float* material = kMaterials[std::clamp(static_cast<int>(harmo * count), 0, count - 1)];
    const float slope = 2.6f - 2.4f * timbre, point = 0.5f - 0.44f * morph;
    const float spread = 0.9f - 0.8f * timbre;
    float plain = 0, heard = 0;
    for (size_t k = 0; k < kPartials; ++k) {
        const float ratio = material[k];
        const float f = hz * ratio;
        re_[k] = im_[k] = cos_[k] = sin_[k] = 0;
        if (f > rate_ * 0.42f) continue;
        const float amplitude = std::pow(std::max(ratio, 1.0f), -slope) * std::abs(std::sin(kTau / 2 * ratio * point)) *
                                (ratio < 1 ? 0.4f : 1.0f);
        const float ring = seconds / (1 + std::max(0.0f, ratio - 1) * spread);
        const float decay = std::exp(-6.908f / (ring * rate_)), w = kTau * f / rate_;
        re_[k] = amplitude;
        cos_[k] = decay * std::cos(w);
        sin_[k] = decay * std::sin(w);
        plain += amplitude * amplitude;
        heard += amplitude * amplitude * presence(f, hz);
    }
    const float scale = 0.95f / std::sqrt(std::sqrt(plain * heard) + 1e-9f);
    for (float& x : re_) x *= scale;
    click_ = 0.35f * timbre * timbre;
    click_decay_ = std::exp(-6.908f / (0.012f * rate_));
}

float Resonator::next(uint32_t& noise) {
    if (!modal_) {
        float out = strings_[0].next();
        if (strings_[1].gain != 0) out += strings_[1].next();
        return out;
    }
    float out = 0;
    for (size_t k = 0; k < kPartials; ++k) {
        const float re = re_[k] * cos_[k] - im_[k] * sin_[k];
        im_[k] = silent(re_[k] * sin_[k] + im_[k] * cos_[k]);
        re_[k] = silent(re);
        out += im_[k];
    }
    if (click_ > 1e-4f) {
        out += click_ * white(noise);
        click_ *= click_decay_;
    }
    return out;
}

} // namespace spore
