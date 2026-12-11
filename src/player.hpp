#pragma once

// Transport and timing (PRD §4, §6): monotonic absolute deadlines, one
// simulation tick per sixteenth note. Rendering never drives time.

#include "midi_out.hpp"
#include "sim.hpp"

#include <cstdint>
#include <string>

namespace spore {

class AudioEngine;

constexpr int64_t kMaxLagNs = 1'000'000'000;  // larger jump: assume suspend, pause
constexpr int64_t kMissWindowNs = 2'000'000'000;
constexpr int kMaxMissesInWindow = 4;

class Player {
public:
    Player(Sim& sim, MidiOut& midi) : Player(sim, &midi, nullptr) {}
    Player(Sim& sim, MidiOut* midi, AudioEngine* audio) : sim_(sim), midi_(midi), audio_(audio) {}

    void play(int64_t now);
    void pause(const std::string& fault = "");
    void panic();
    void reset();
    void edit_control(int target, int delta);
    int control_value(int target) const;
    const ControlValues& control_overrides() const { return live_controls_; }

    // Advance to `now`; returns the next time update() needs to run.
    int64_t update(int64_t now);

    bool playing() const { return playing_; }
    const std::string& fault() const { return fault_; }
    uint64_t misses() const { return misses_; }
    uint64_t dropped_pulses() const { return dropped_pulses_; }
    uint64_t dropped_notes() const { return dropped_notes_; }
    const TickResult& last() const { return last_; }
    int64_t tick_ns() const;

private:
    bool publish_audio(const TickResult* tick);

    Sim& sim_;
    MidiOut* midi_;
    AudioEngine* audio_;
    ControlValues live_controls_ = untouched_controls();
    SoundSettings sent_sound_;
    int sent_bpm_ = 0;
    bool playing_ = false;
    int64_t next_tick_ = 0;
    std::string fault_;
    uint64_t misses_ = 0, dropped_pulses_ = 0, dropped_notes_ = 0;
    int64_t recent_[kMaxMissesInWindow + 1] = {};
    int recent_count_ = 0;
    TickResult last_;
};

} // namespace spore
