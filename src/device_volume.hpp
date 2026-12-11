#pragma once

#include <cstddef>
#include <cstdint>

namespace spore {

// Returns the active NextUI volume as a percentage, or -1 for an invalid snapshot.
int nextui_volume(const int32_t* words, size_t count);

class DeviceVolume {
public:
    DeviceVolume() = default;
    ~DeviceVolume();
    DeviceVolume(const DeviceVolume&) = delete;
    DeviceVolume& operator=(const DeviceVolume&) = delete;

    // Called on the UI thread. Returns -1 while the indicator is hidden.
    int update(int64_t now_ms, bool shortcut_modifier);

private:
#ifdef SPORE_TARGET
    void find_devices();
    bool pressed();
    int read_level();

    int settings_ = -1, keys_ = -1, level_ = -1;
    int64_t probe_at_ = 0, sample_at_ = 0, press_at_ = 0, visible_until_ = 0;
#endif
};

} // namespace spore
