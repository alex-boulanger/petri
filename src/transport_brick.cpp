// Brick transports (PRD §2): Mac bridge over ADB-forwarded localhost TCP,
// preferred when connected; otherwise ALSA RawMIDI on the rear USB host port.
// Ported from the GEN-BRICK POC, where the bridge path was verified.

#include "midi_out.hpp"

#include <alsa/asoundlib.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

namespace spore {
namespace {
constexpr uint16_t kBridgePort = 19876;

struct Endpoint {
    std::string id, description;
};

std::vector<Endpoint> outputs() {
    std::vector<Endpoint> result;
    void** hints = nullptr;
    if (snd_device_name_hint(-1, "rawmidi", &hints) < 0) return result;
    for (void** h = hints; h && *h; ++h) {
        char* name = snd_device_name_get_hint(*h, "NAME");
        char* desc = snd_device_name_get_hint(*h, "DESC");
        char* io = snd_device_name_get_hint(*h, "IOID");
        // Hardware endpoints only. Ignore aliases such as "default".
        if (name && std::string(name).rfind("hw:", 0) == 0 && (!io || std::string(io) != "Input"))
            result.push_back({name, desc ? desc : ""});
        free(name);
        free(desc);
        free(io);
    }
    snd_device_name_free_hint(hints);
    std::sort(result.begin(), result.end(), [](const Endpoint& a, const Endpoint& b) { return a.id < b.id; });
    result.erase(std::unique(result.begin(), result.end(),
                             [](const Endpoint& a, const Endpoint& b) { return a.id == b.id; }),
                 result.end());
    return result;
}

class BrickTransport : public Transport {
public:
    BrickTransport() {
        server_ = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
        if (server_ < 0) {
            std::perror("MIDI bridge socket");
            return;
        }
        int reuse = 1;
        setsockopt(server_, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = htons(kBridgePort);
        if (bind(server_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0 || listen(server_, 1) < 0) {
            std::perror("MIDI bridge listen");
            close(server_);
            server_ = -1;
            return;
        }
        std::printf("Mac MIDI bridge listening on 127.0.0.1:%u\n", kBridgePort);
        std::fflush(stdout);
    }

    ~BrickTransport() override {
        if (client_ >= 0) close(client_);
        if (server_ >= 0) close(server_);
        if (port_) snd_rawmidi_close(port_);
    }

    void poll() override {
        if (client_ >= 0) {
            char byte;
            const auto n = recv(client_, &byte, 1, MSG_PEEK | MSG_DONTWAIT);
            if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) drop_bridge("disconnected");
        }
        if (server_ >= 0 && client_ < 0) {
            const int c = accept(server_, nullptr, nullptr);
            if (c >= 0) {
                client_ = c;
                std::puts("Mac MIDI bridge connected");
                std::fflush(stdout);
            }
        }
        const auto now = std::chrono::steady_clock::now();
        if (client_ < 0 && !port_ && now >= next_scan_) {
            next_scan_ = now + std::chrono::seconds(1);
            for (const auto& e : outputs()) {
                if (snd_rawmidi_open(nullptr, &port_, e.id.c_str(), SND_RAWMIDI_NONBLOCK) == 0) {
                    port_id_ = e.id;
                    std::printf("USB MIDI output %s\n", port_id_.c_str());
                    std::fflush(stdout);
                    break;
                }
            }
        }
    }

    bool connected() const override { return client_ >= 0 || port_; }

    bool write(const uint8_t* bytes, size_t count) override {
        if (client_ >= 0) return write_bridge(bytes, count);
        if (port_) return write_alsa(bytes, count);
        return false;
    }

    std::string name() const override { return client_ >= 0 ? "MAC BRIDGE" : port_ ? "USB " + port_id_ : "NONE"; }

private:
    void drop_bridge(const char* why) {
        close(client_);
        client_ = -1;
        std::printf("Mac MIDI bridge %s\n", why);
        std::fflush(stdout);
    }

    // Writes are bounded to 100 ms so a stuck device can't stall the scheduler indefinitely.
    bool write_bridge(const uint8_t* bytes, size_t count) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(100);
        while (count && std::chrono::steady_clock::now() < deadline) {
            const auto n = ::send(client_, bytes, count, MSG_DONTWAIT | MSG_NOSIGNAL);
            if (n > 0) {
                bytes += n;
                count -= static_cast<size_t>(n);
            } else if (n != -1 || (errno != EAGAIN && errno != EINTR)) {
                break;
            }
            if (count) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        if (count) drop_bridge("disconnected during write");
        return count == 0;
    }

    bool write_alsa(const uint8_t* bytes, size_t count) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(100);
        while (count && std::chrono::steady_clock::now() < deadline) {
            const auto n = snd_rawmidi_write(port_, bytes, count);
            if (n > 0) {
                bytes += n;
                count -= static_cast<size_t>(n);
            } else if (n != -EAGAIN && n != -EINTR) {
                std::fprintf(stderr, "MIDI write: %s\n", snd_strerror(static_cast<int>(n)));
                break;
            }
            if (count) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        if (count) {
            std::fprintf(stderr, "USB MIDI output %s lost\n", port_id_.c_str());
            snd_rawmidi_close(port_);
            port_ = nullptr;
            port_id_.clear();
        }
        return count == 0;
    }

    int server_ = -1, client_ = -1;
    snd_rawmidi_t* port_ = nullptr;
    std::string port_id_;
    std::chrono::steady_clock::time_point next_scan_{};
};
} // namespace

std::unique_ptr<Transport> make_transport() { return std::make_unique<BrickTransport>(); }

int midi_list() {
    int count = 0;
    for (const auto& e : outputs()) {
        snd_rawmidi_t* port = nullptr;
        const int rc = snd_rawmidi_open(nullptr, &port, e.id.c_str(), SND_RAWMIDI_NONBLOCK);
        if (rc < 0) {
            std::fprintf(stderr, "%s: %s\n", e.id.c_str(), snd_strerror(rc));
            continue;
        }
        std::printf("%s  %s\n", e.id.c_str(), e.description.c_str());
        snd_rawmidi_close(port);
        ++count;
    }
    if (!count) std::puts("No openable hardware RawMIDI outputs found");
    return count ? 0 : 1;
}

} // namespace spore
