#pragma once

#include <array>
#include <cstdint>

namespace seq {

enum class Param { Tempo, Length, Density, Mutate, Gate, Root, Scale, Octave, Channel };

struct Params {
    int tempo = 120;
    int length = 16;
    int density = 65;
    int mutation = 15;
    int gate = 50;
    int root = 0;
    int scale = 0;
    int octave = 4;
    int channel = 1;
};

struct MidiEvent {
    uint8_t status = 0;
    uint8_t data1 = 0;
    uint8_t data2 = 0;
};

struct Events {
    std::array<MidiEvent, 40> data{};
    int count = 0;
    void push(int status, int data1, int data2);
};

struct State {
    Params params;
    std::array<int, 16> pattern{};
    std::array<bool, 16> changed{};
    bool playing = false;
    bool locked = false;
    bool pending_gen = false;
    int pending_length = 0;
    int playhead = -1;
    int cycle = 0;
    uint64_t skipped_steps = 0;
};

int scale_size(int scale);
int scale_interval(int scale, int degree);
int midi_note(const Params& params, int degree);

class Engine {
public:
    explicit Engine(uint32_t seed);
    const State& state() const { return state_; }
    void toggle_play(int64_t now_ns, Events& out);
    void generate();
    void toggle_lock();
    void edit(Param param, int delta, Events& out);
    void panic(Events& out);
    void disconnect();
    void cleanup(Events& out);
    void tick(int64_t now_ns, Events& out);
    int64_t next_deadline_ns() const;

private:
    State state_;
    uint32_t rng_;
    int next_index_ = 0;
    int active_note_ = -1;
    int active_channel_ = -1;
    std::array<bool, 16> used_channels_{};
    long double next_step_ns_ = 0;
    long double note_off_ns_ = -1;
    bool cleanup_pending_ = false;

    uint32_t random();
    bool chance(int percent);
    int sample_step();
    void generate_all();
    void mutate_active();
    void boundary();
    void release(Events& out);
    void stop(Events& out, bool apply_pending);
};

} // namespace seq
