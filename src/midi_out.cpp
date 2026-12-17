#include "midi_out.hpp"

#include <algorithm>
#include <chrono>
#include <climits>
#include <cstdio>
#include <thread>

namespace spore {

bool MockTransport::write(const uint8_t* b, size_t n) {
    if (!up || fail_writes) {
        up = false;
        return false;
    }
    bytes.insert(bytes.end(), b, b + n);
    if (echo) {
        for (size_t i = 0; i < n; ++i) std::printf(i ? " %02X" : "MIDI %02X", b[i]);
        std::printf("\n");
    }
    return true;
}

bool MidiOut::send(uint8_t status, uint8_t d1, uint8_t d2) {
    if (failed_ || !t_.connected()) return false;
    const uint8_t b[3] = {status, d1, d2};
    if (t_.write(b, 3)) return true;
    // Transport is gone: tracked notes can no longer be released by us.
    failed_ = true;
    cleaned_ = false;
    active_.clear();
    return false;
}

void MidiOut::all_channels_off() {
    for (uint8_t ch = 0; ch < 16; ++ch) {
        send(static_cast<uint8_t>(0xB0 | ch), 123, 0);
        send(static_cast<uint8_t>(0xB0 | ch), 120, 0);
    }
}

void MidiOut::service(int64_t now) {
    t_.poll();
    if (!t_.connected()) {
        cleaned_ = false;
        active_.clear();
        return;
    }
    if (!cleaned_ && !failed_) {
        // Startup or (re)connect: clear anything left hanging on the synth.
        all_channels_off();
        cleaned_ = !failed_;
    }
    // Cleanup before new notes: due Note Offs are sent here, before the
    // caller requests this tick's Note Ons.
    for (size_t i = 0; i < active_.size();) {
        if (active_[i].off_at <= now) {
            const Active a = active_[i];
            active_.erase(active_.begin() + static_cast<std::ptrdiff_t>(i));
            if (!send(static_cast<uint8_t>(0x80 | a.channel), a.pitch, 0)) return;
        } else {
            ++i;
        }
    }
}

bool MidiOut::note_on(uint8_t channel, uint8_t pitch, int64_t off_at, uint8_t velocity) {
    if (!ready()) return false;
    channel &= 15;
    pitch &= 127;
    auto it = std::find_if(active_.begin(), active_.end(),
                           [&](const Active& a) { return a.channel == channel && a.pitch == pitch; });
    if (it != active_.end()) {
        active_.erase(it);
        if (!send(static_cast<uint8_t>(0x80 | channel), pitch, 0)) return false;
    }
    if (!send(static_cast<uint8_t>(0x90 | channel), pitch, velocity)) return false;
    active_.push_back({channel, pitch, off_at});
    return true;
}

void MidiOut::silence() {
    std::vector<Active> notes;
    notes.swap(active_);
    for (const Active& a : notes)
        if (!send(static_cast<uint8_t>(0x80 | a.channel), a.pitch, 0)) return;
}

void MidiOut::panic() {
    silence();
    all_channels_off();
}

int64_t MidiOut::next_due() const {
    int64_t due = INT64_MAX;
    for (const Active& a : active_) due = std::min(due, a.off_at);
    return due;
}

int midi_test(Transport& t) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!t.connected() && std::chrono::steady_clock::now() < deadline) {
        t.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    if (!t.connected()) {
        std::fprintf(stderr, "No MIDI output connected\n");
        return 1;
    }
    std::printf("Testing %s: C4 velocity 100 for 250 ms, then Note Off and CC123/120\n", t.name().c_str());
    std::fflush(stdout);
    const uint8_t on[] = {0x90, 60, 100}, off[] = {0x80, 60, 0};
    const uint8_t notes_off[] = {0xB0, 123, 0}, sound_off[] = {0xB0, 120, 0};
    const bool started = t.write(on, 3);
    if (started) std::this_thread::sleep_for(std::chrono::milliseconds(250));
    const bool stopped = t.connected() && t.write(off, 3);
    if (t.connected()) t.write(notes_off, 3);
    if (t.connected()) t.write(sound_off, 3);
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    std::printf("Note On %s, Note Off %s\n", started ? "sent" : "FAILED", stopped ? "sent" : "FAILED");
    return started && stopped ? 0 : 1;
}

} // namespace spore
