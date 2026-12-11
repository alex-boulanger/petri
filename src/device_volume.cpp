#include "device_volume.hpp"

#include <array>

#ifdef SPORE_TARGET
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstring>
#include <string>
#endif

namespace spore {
namespace {

// NextUI tg5040 SettingsV10/V11 share the volume fields. V11 appends display calibration.
constexpr size_t kSettingsV10 = 29, kSettingsV11 = 33;
constexpr size_t kHeadphones = 3, kSpeaker = 4, kMute = 5, kToggledVolume = 14, kJack = 27, kAudioSink = 28;

} // namespace

int nextui_volume(const int32_t* words, size_t count) {
    if (count != kSettingsV10 && count != kSettingsV11) return -1;
    if (words[0] != (count == kSettingsV10 ? 10 : 11)) return -1;
    const bool muted = words[kMute] && words[kToggledVolume] != -69; // NextUI's no-change setting
    const bool headphones = words[kJack] || words[kAudioSink] != 0;
    const int level = muted ? words[kToggledVolume] : words[headphones ? kHeadphones : kSpeaker];
    return level >= 0 && level <= 20 ? level * 5 : -1;
}

#ifdef SPORE_TARGET
namespace {

bool volume_keys(int fd) {
    std::array<unsigned char, (KEY_MAX + 8) / 8> bits{};
    if (ioctl(fd, EVIOCGBIT(EV_KEY, bits.size()), bits.data()) < 0) return false;
    const auto has = [&](int code) { return (bits[code / 8] >> (code % 8)) & 1; };
    return has(KEY_VOLUMEUP) && has(KEY_VOLUMEDOWN);
}

void close_device(int& fd) {
    if (fd >= 0) close(fd);
    fd = -1;
}

} // namespace

DeviceVolume::~DeviceVolume() {
    close_device(settings_);
    close_device(keys_);
}

void DeviceVolume::find_devices() {
    if (settings_ < 0) {
        settings_ = open("/dev/shm/SharedSettings", O_RDONLY | O_CLOEXEC);
        if (settings_ >= 0) {
            struct stat st {};
            if (fstat(settings_, &st) < 0 ||
                (st.st_size != static_cast<off_t>(kSettingsV10 * sizeof(int32_t)) &&
                 st.st_size != static_cast<off_t>(kSettingsV11 * sizeof(int32_t))))
                close_device(settings_);
        }
    }
    if (keys_ >= 0) return;
    DIR* dir = opendir("/dev/input");
    if (!dir) return;
    while (dirent* entry = readdir(dir)) {
        if (std::strncmp(entry->d_name, "event", 5) != 0) continue;
        const std::string path = std::string("/dev/input/") + entry->d_name;
        int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        if (volume_keys(fd)) {
            keys_ = fd;
            break;
        }
        close_device(fd);
    }
    closedir(dir);
}

bool DeviceVolume::pressed() {
    if (keys_ < 0) return false;
    std::array<input_event, 32> events{};
    const ssize_t bytes = read(keys_, events.data(), sizeof(events));
    if (bytes <= 0) {
        if (bytes == 0 || (errno != EAGAIN && errno != EINTR)) close_device(keys_);
        return false;
    }
    for (size_t i = 0; i < static_cast<size_t>(bytes) / sizeof(input_event); ++i) {
        const input_event& event = events[i];
        if (event.type == EV_KEY && event.value && (event.code == KEY_VOLUMEUP || event.code == KEY_VOLUMEDOWN))
            return true;
    }
    return false;
}

int DeviceVolume::read_level() {
    if (settings_ < 0) return -1;
    std::array<int32_t, kSettingsV11> words{};
    const ssize_t bytes = pread(settings_, words.data(), sizeof(words), 0);
    if (bytes <= 0) {
        close_device(settings_);
        return -1;
    }
    if (bytes % sizeof(int32_t) != 0) return -1;
    return nextui_volume(words.data(), static_cast<size_t>(bytes) / sizeof(int32_t));
}

int DeviceVolume::update(int64_t now_ms, bool shortcut_modifier) {
    if ((settings_ < 0 || keys_ < 0) && now_ms >= probe_at_) {
        find_devices();
        probe_at_ = now_ms + 1000;
    }
    // Give keymon a frame to apply the button. Even at an endpoint, a press shows the level.
    if (pressed() && !shortcut_modifier && !press_at_) press_at_ = now_ms + 40;
    const bool confirm_press = press_at_ && now_ms >= press_at_;
    if (now_ms >= sample_at_ || confirm_press) {
        const int level = read_level();
        if (level >= 0 && (confirm_press || (level_ >= 0 && level != level_))) visible_until_ = now_ms + 1500;
        level_ = level;
        sample_at_ = now_ms + 32;
        if (confirm_press) press_at_ = 0;
    }
    return now_ms < visible_until_ ? level_ : -1;
}

#else

DeviceVolume::~DeviceVolume() = default;
int DeviceVolume::update(int64_t, bool) { return -1; }

#endif

} // namespace spore
