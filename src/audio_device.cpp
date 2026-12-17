#include "audio_device.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <numeric>

namespace petri {

bool AudioDevice::open() {
    if (ready()) return true;
    if (!SDL_WasInit(SDL_INIT_AUDIO) && SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) {
        std::fprintf(stderr, "SDL audio init: %s\n", SDL_GetError());
        return false;
    }
    const char* buffer = std::getenv("PETRI_AUDIO_BUFFER");
    SDL_AudioSpec want{}, actual{};
    want.freq = 48000;
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = buffer && std::strcmp(buffer, "1024") == 0 ? 1024 : 512;
    want.callback = callback;
    want.userdata = this;
    id_ = SDL_OpenAudioDevice(nullptr, 0, &want, &actual, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE | SDL_AUDIO_ALLOW_SAMPLES_CHANGE);
    if (!id_) {
        std::fprintf(stderr, "SDL audio open: %s\n", SDL_GetError());
        return false;
    }
    const char* profile = std::getenv("PETRI_AUDIO_PROFILE");
    profile_ = profile && std::strcmp(profile, "1") == 0;
    counter_hz_ = SDL_GetPerformanceFrequency();
    last_start_ = long_gaps_ = over_budget_ = 0;
    histogram_.fill(0);
    engine_.prepare(actual.freq);
    std::printf("SDL audio=%s %d Hz stereo %u frames%s\n", SDL_GetCurrentAudioDriver(), actual.freq,
                actual.samples, profile_ ? " (profiling)" : "");
    SDL_PauseAudioDevice(id_, 0);
    return true;
}

void AudioDevice::close() {
    if (!ready()) return;
    SDL_CloseAudioDevice(id_);
    id_ = 0;
    const uint64_t count = std::accumulate(histogram_.begin(), histogram_.end(), uint64_t{0});
    if (count == 0) return;
    const uint64_t percentile = (99 * count + 99) / 100;
    size_t i = 0;
    for (uint64_t total = histogram_[0]; total < percentile; total += histogram_[++i]) {}
    std::printf("Audio profile: %llu callbacks, p99 %s%zu%% of buffer, %llu over budget, %llu gaps >2 buffers\n",
                static_cast<unsigned long long>(count), i == 20 ? ">" : "<=", i == 20 ? 95 : i * 5,
                static_cast<unsigned long long>(over_budget_), static_cast<unsigned long long>(long_gaps_));
}

void AudioDevice::callback(void* data, Uint8* stream, int length) {
    auto& device = *static_cast<AudioDevice*>(data);
    const size_t frames = static_cast<size_t>(length) / (sizeof(float) * 2);
    const uint64_t start = device.profile_ ? SDL_GetPerformanceCounter() : 0;
    device.engine_.render(reinterpret_cast<float*>(stream), frames);
    if (!device.profile_ || frames == 0) return;
    const double budget = static_cast<double>(frames) * device.counter_hz_ / device.engine_.sample_rate();
    const double elapsed = static_cast<double>(SDL_GetPerformanceCounter() - start);
    size_t bin = 0;
    while (bin < 20 && elapsed > budget * bin / 20) ++bin;
    ++device.histogram_[bin];
    if (elapsed > budget) ++device.over_budget_;
    if (device.last_start_ && start - device.last_start_ > 2 * budget) ++device.long_gaps_;
    device.last_start_ = start;
}

} // namespace petri
