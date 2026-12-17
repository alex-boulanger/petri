#pragma once

#include "audio.hpp"

#include <SDL.h>

namespace petri {

class AudioDevice {
public:
    bool open();
    void close();
    bool ready() const { return id_ != 0; }
    bool is_playback_device(SDL_AudioDeviceID id) const { return ready() && id_ == id; }
    AudioEngine& engine() { return engine_; }

private:
    static void callback(void* data, Uint8* stream, int length);

    AudioEngine engine_;
    SDL_AudioDeviceID id_ = 0;
    bool profile_ = false;
    uint64_t counter_hz_ = 0, last_start_ = 0, long_gaps_ = 0, over_budget_ = 0;
    std::array<uint64_t, 21> histogram_{};
};

} // namespace petri
