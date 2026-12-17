#pragma once

// MIDI layering (PRD §4): a Transport only opens, writes bytes and reports
// connection. MidiOut owns active-note tracking, Note Off scheduling and
// cleanup. Times are monotonic nanoseconds.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace petri {

class Transport {
public:
    virtual ~Transport() = default;
    virtual void poll() {}                 // nonblocking connect/reconnect
    virtual bool connected() const = 0;
    virtual bool write(const uint8_t* bytes, size_t count) = 0; // false = failed, now disconnected
    virtual std::string name() const = 0;
};

// Records bytes for tests; optionally prints them.
class MockTransport : public Transport {
public:
    bool up = true;
    bool fail_writes = false;
    bool echo = false;
    std::vector<uint8_t> bytes;
    bool connected() const override { return up; }
    bool write(const uint8_t* b, size_t n) override;
    std::string name() const override { return "MOCK"; }
};

// Platform default: Brick = Mac bridge or ALSA USB host; macOS = CoreMIDI
// virtual source "Petri"; elsewhere = printing mock.
std::unique_ptr<Transport> make_transport();
int midi_list();
int midi_test(Transport& t);

class MidiOut {
public:
    explicit MidiOut(Transport& t) : t_(t) {}

    // Poll the transport, send connect cleanup, then due Note Offs.
    void service(int64_t now);
    // Sends Note On now (Note Off first if already active); Note Off at off_at.
    bool note_on(uint8_t channel, uint8_t pitch, int64_t off_at, uint8_t velocity = 100);
    void silence(); // all tracked Note Offs
    void panic();   // tracked Note Offs, then CC123 + CC120 on all 16 channels

    bool ready() const { return t_.connected() && cleaned_ && !failed_; }
    bool failed() const { return failed_; }
    void clear_failure() { failed_ = false; }
    size_t active() const { return active_.size(); }
    int64_t next_due() const;
    const Transport& transport() const { return t_; }

private:
    struct Active {
        uint8_t channel, pitch;
        int64_t off_at;
    };
    bool send(uint8_t status, uint8_t d1, uint8_t d2);
    void all_channels_off();

    Transport& t_;
    std::vector<Active> active_; // unique channel/pitch, so at most 2048
    bool cleaned_ = false;
    bool failed_ = false;
};

} // namespace petri
