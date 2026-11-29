#include "midi.hpp"

#include <cstdio>

#ifdef GEN_BRICK_TARGET
#include <alsa/asoundlib.h>

#include <algorithm>
#include <chrono>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

namespace {
volatile std::sig_atomic_t interrupted = 0;
void request_stop(int) { interrupted = 1; }
int bridge_server = -1;
int bridge_client = -1;
snd_rawmidi_t* output_port = nullptr;
std::string output_id;
std::chrono::steady_clock::time_point next_scan;

struct Endpoint {
    std::string id;
    std::string description;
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
        if (name && std::string(name).rfind("hw:", 0) == 0 &&
            (!io || std::string(io) != "Input")) {
            result.push_back({name, desc ? desc : ""});
        }
        free(name);
        free(desc);
        free(io);
    }
    snd_device_name_free_hint(hints);
    std::sort(result.begin(), result.end(), [](const Endpoint& a, const Endpoint& b) {
        return a.id < b.id;
    });
    result.erase(std::unique(result.begin(), result.end(), [](const Endpoint& a, const Endpoint& b) {
        return a.id == b.id;
    }), result.end());
    return result;
}

bool send(snd_rawmidi_t* port, const unsigned char* bytes, size_t count) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(100);
    while (count && std::chrono::steady_clock::now() < deadline) {
        const auto n = snd_rawmidi_write(port, bytes, count);
        if (n > 0) { bytes += n; count -= static_cast<size_t>(n); }
        else if (n != -EAGAIN && n != -EINTR) { std::fprintf(stderr, "MIDI write: %s\n", snd_strerror(static_cast<int>(n))); return false; }
        if (count) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (count) std::fprintf(stderr, "MIDI write timed out\n");
    return count == 0;
}

bool send_bridge(const unsigned char* bytes, size_t count) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(100);
    while (count && std::chrono::steady_clock::now() < deadline) {
        const auto n = ::send(bridge_client, bytes, count, MSG_DONTWAIT | MSG_NOSIGNAL);
        if (n > 0) { bytes += n; count -= static_cast<size_t>(n); }
        else if (n != -1 || (errno != EAGAIN && errno != EINTR)) break;
        if (count) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (count) {
        std::fprintf(stderr, "Mac MIDI bridge disconnected during write\n");
        close(bridge_client);
        bridge_client = -1;
        return false;
    }
    return true;
}
} // namespace

void midi_output_start() {
    bridge_server = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
    if (bridge_server < 0) { std::perror("MIDI bridge socket"); return; }
    int reuse = 1;
    setsockopt(bridge_server, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(19876);
    if (bind(bridge_server, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0 ||
        listen(bridge_server, 1) < 0) {
        std::perror("MIDI bridge listen");
        close(bridge_server);
        bridge_server = -1;
        return;
    }
    std::puts("Mac MIDI bridge listening on 127.0.0.1:19876");
    std::fflush(stdout);
}

void midi_output_poll() {
    if (bridge_client >= 0) {
        char byte;
        const auto n = recv(bridge_client, &byte, 1, MSG_PEEK | MSG_DONTWAIT);
        if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) {
            close(bridge_client);
            bridge_client = -1;
            std::puts("Mac MIDI bridge disconnected");
            std::fflush(stdout);
        }
    }
    if (bridge_server >= 0 && bridge_client < 0) {
        const int client = accept(bridge_server, nullptr, nullptr);
        if (client >= 0) {
            bridge_client = client;
            std::puts("Mac MIDI bridge connected");
            std::fflush(stdout);
        }
    }
    const auto now = std::chrono::steady_clock::now();
    if (bridge_client < 0 && !output_port && now >= next_scan) {
        next_scan = now + std::chrono::seconds(1);
        for (const auto& e : outputs()) {
            if (snd_rawmidi_open(nullptr, &output_port, e.id.c_str(), SND_RAWMIDI_NONBLOCK) == 0) {
                output_id = e.id;
                std::printf("USB MIDI output %s\n", output_id.c_str());
                std::fflush(stdout);
                break;
            }
        }
    }
}

void midi_output_stop() {
    if (bridge_client >= 0) close(bridge_client);
    if (bridge_server >= 0) close(bridge_server);
    bridge_client = bridge_server = -1;
    if (output_port) snd_rawmidi_close(output_port);
    output_port = nullptr;
    output_id.clear();
}

int midi_output_kind() { return bridge_client >= 0 ? 2 : output_port ? 1 : 0; }
std::string midi_output_name() { return bridge_client >= 0 ? "MAC" : output_port ? output_id : "NONE"; }

bool midi_output_send(uint8_t status, uint8_t data1, uint8_t data2) {
    const unsigned char bytes[] = {status, data1, data2};
    if (bridge_client >= 0) return send_bridge(bytes, sizeof(bytes));
    if (!output_port) return false;
    if (send(output_port, bytes, sizeof(bytes))) return true;
    snd_rawmidi_close(output_port);
    output_port = nullptr;
    output_id.clear();
    return false;
}

int midi_list() {
    const auto endpoints = outputs();
    int count = 0;
    for (const auto& e : endpoints) {
        snd_rawmidi_t* port = nullptr;
        const int rc = snd_rawmidi_open(nullptr, &port, e.id.c_str(), SND_RAWMIDI_NONBLOCK);
        if (rc < 0) { std::fprintf(stderr, "%s: %s\n", e.id.c_str(), snd_strerror(rc)); continue; }
        std::printf("%s  %s\n", e.id.c_str(), e.description.c_str());
        snd_rawmidi_close(port);
        ++count;
    }
    if (!count) std::puts("No openable hardware RawMIDI outputs found");
    return count ? 0 : 1;
}

int midi_test() {
    if (bridge_client >= 0) {
        const unsigned char on[] = {0x90, 60, 100};
        const unsigned char off[] = {0x80, 60, 0};
        const unsigned char all_off[] = {0xB0, 123, 0};
        const unsigned char all_sound_off[] = {0xB0, 120, 0};
        std::puts("Testing Mac MIDI bridge: C4 for 250 ms");
        std::fflush(stdout);
        const bool started = send_bridge(on, sizeof(on));
        if (started) std::this_thread::sleep_for(std::chrono::milliseconds(250));
        const bool stopped = bridge_client >= 0 && send_bridge(off, sizeof(off));
        if (bridge_client >= 0) send_bridge(all_off, sizeof(all_off));
        if (bridge_client >= 0) send_bridge(all_sound_off, sizeof(all_sound_off));
        return started && stopped ? 0 : 1;
    }
    const auto endpoints = outputs();
    for (const auto& e : endpoints) {
        snd_rawmidi_t* port = nullptr;
        const int rc = snd_rawmidi_open(nullptr, &port, e.id.c_str(), SND_RAWMIDI_NONBLOCK);
        if (rc < 0) { std::fprintf(stderr, "%s: %s\n", e.id.c_str(), snd_strerror(rc)); continue; }
        std::printf("Testing %s: C4 for 250 ms\n", e.id.c_str());
        const unsigned char on[] = {0x90, 60, 100};
        const unsigned char off[] = {0x80, 60, 0};
        const unsigned char all_off[] = {0xB0, 123, 0};
        const unsigned char all_sound_off[] = {0xB0, 120, 0};
        std::signal(SIGINT, request_stop);
        std::signal(SIGTERM, request_stop);
        const bool started = send(port, on, sizeof(on));
        if (started) std::this_thread::sleep_for(std::chrono::milliseconds(250));
        const bool stopped = send(port, off, sizeof(off));
        send(port, all_off, sizeof(all_off));
        send(port, all_sound_off, sizeof(all_sound_off));
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        snd_rawmidi_close(port);
        return started && stopped && !interrupted ? 0 : 1;
    }
    std::fprintf(stderr, "No openable hardware RawMIDI output\n");
    return 1;
}
#else
int midi_list() { std::puts("Mock MIDI: no hardware endpoints on host build"); return 0; }
int midi_test() {
    std::puts("Mock MIDI: 90 3c 64 / wait 250 ms / 80 3c 00 / b0 7b 00 / b0 78 00");
    return 0;
}
void midi_output_start() {}
void midi_output_poll() {}
void midi_output_stop() {}
int midi_output_kind() { return 3; }
std::string midi_output_name() { return "MOCK"; }
bool midi_output_send(uint8_t status, uint8_t data1, uint8_t data2) {
    std::printf("MIDI %02X %02X %02X\n", status, data1, data2);
    return true;
}
#endif
