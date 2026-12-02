#pragma once

// Spore deterministic simulation (PRD §3). No I/O, no clocks, no allocation
// growth beyond the grid size: identical inputs give identical outputs on
// host and Brick.

#include <array>
#include <climits>
#include <cstdint>
#include <string>
#include <vector>

namespace spore {

enum Dir : uint8_t { N = 0, E = 1, S = 2, W = 3 };
inline int opposite(int d) { return (d + 2) & 3; }
inline int right_of(int d) { return (d + 1) & 3; }
inline int left_of(int d) { return (d + 3) & 3; }

enum class Op : uint8_t { Empty, Source, Turn, Fork, Add, Mult, Mod, Count, Every, Random, Output, Gate, Chance, Delay };
constexpr int kOpCount = 14;

struct OpInfo {
    char glyph;
    const char* name;
    bool has_param;   // L1/R1 editable primary parameter
    bool modulatable; // a perpendicular side accepts a live value (GATE: only the non-branch side)
    int min, max, def;
};
const OpInfo& info(Op op);

enum class Scale : uint8_t { Major, Minor, MajorPenta, MinorPenta };
constexpr int kScaleCount = 4;
const char* scale_name(Scale s);

int32_t floor_mod(int64_t x, int64_t n); // n > 0; result in [0, n)
int16_t saturate(int64_t v);
int32_t control_map(Op op, int32_t v);  // PRD §3 control-port mapping
int pitch(int32_t degree, int root, Scale scale, int octave);

struct Cell {
    Op op = Op::Empty;
    uint8_t mount = E;  // output heading; data enters from behind (TURN: any side but the front)
    int32_t param = 0;  // primary parameter (FORK 0=R 1=L, OUTPUT channel 1-16, GATE threshold)
    uint8_t octave = 4; // OUTPUT only, 2-6
    uint8_t option = 0; // OUTPUT 0=PASS 1=KEEP; GATE branch 0=R 1=L
};
Cell make_cell(Op op);

// Ports. `from` is the side a pulse enters through (opposite its heading).
bool data_port(const Cell& c, int from);
bool value_port(const Cell& c, int from);
int branch_heading(const Cell& c); // FORK and GATE: the heading of the side output

struct World {
    int width = 16, height = 12;
    std::vector<Cell> cells; // row-major
    int bpm = 120;
    int gate = 50; // percent of a tick, 10-200
    int root = 0;  // 0 = C
    Scale scale = Scale::Minor;
    uint32_t seed = 0x5EED5EEDu;

    World() : cells(static_cast<size_t>(width * height)) {}
    World(int w, int h) : width(w), height(h), cells(static_cast<size_t>(w * h)) {}
    bool in(int x, int y) const { return x >= 0 && y >= 0 && x < width && y < height; }
    Cell& at(int x, int y) { return cells[static_cast<size_t>(y * width + x)]; }
    const Cell& at(int x, int y) const { return cells[static_cast<size_t>(y * width + x)]; }
    void set(int x, int y, Op op, int mount = E, int param = INT32_MIN, int octave = 4, int option = 0);
};

struct Runtime {
    int32_t param = 0;
    int32_t counter = 0; // COUNT
    uint64_t hits = 0;   // EVERY
    bool has_input = false;
    int16_t last_input = 0;
    uint64_t control_tick = UINT64_MAX; // last tick a control arrival was consumed
    // DELAY: pulses held in arrival order, released one per tick at most.
    struct Held {
        uint64_t due;
        int16_t value;
    };
    std::array<Held, 16> held{};
    uint8_t held_first = 0, held_count = 0;
    // Display only (not part of the trace hash): last tick this operator handled
    // a data pulse or fired (SOURCE), and the last pitch an OUTPUT requested.
    uint64_t active_tick = UINT64_MAX;
    uint8_t note = 0;
};

struct Pulse {
    int16_t x, y;
    uint8_t heading;
    int16_t value;
};

struct Note {
    uint8_t channel; // 0-15
    uint8_t pitch;
};

struct Edit {
    enum Kind : uint8_t { Place, Erase, Rotate, Param, Octave, Move, Restore, Inject, Option } kind;
    int16_t x = 0, y = 0, x2 = 0, y2 = 0;
    int32_t value = 0; // Param/Octave delta; Inject heading
    Op op = Op::Empty; // Place
    Cell cell{};       // Restore
};

struct TickResult {
    uint64_t tick = 0;
    std::vector<Note> notes; // deduplicated and capped, request order
    uint32_t dropped_pulses = 0;
    uint32_t dropped_notes = 0;
    uint32_t dropped_injections = 0;
};

constexpr size_t kMaxPulses = 256;
constexpr size_t kMaxNotesPerTick = 8;
constexpr size_t kMaxPendingEdits = 64;

class Sim {
public:
    explicit Sim(World w = World());

    // Edits are queued and applied at the start of the next step(), in order.
    // apply_now() is for paused editing. Both return false if rejected.
    bool queue(const Edit& e);
    bool apply_now(const Edit& e);
    void cancel_pending() { pending_.clear(); }
    void flush_edits(); // apply queued edits now (on pause); injections are discarded

    TickResult step();

    void panic();    // clear pulses + pending edits; keep layout, runtime, tick, PRNG
    void reset();    // restore authored params, clear transient state, tick 0, PRNG = seed
    void set_world_settings(int bpm, int gate, int root, Scale scale);

    const World& world() const { return world_; }
    const Runtime& runtime(int x, int y) const { return rt_[static_cast<size_t>(y * world_.width + x)]; }
    const std::vector<Pulse>& pulses() const { return pulses_; }
    uint64_t tick() const { return tick_; }
    uint32_t rng_state() const { return rng_; }

    uint32_t next_random();          // xorshift32
    uint32_t random_below(uint32_t n); // unbiased, bounded attempts

private:
    bool apply(const Edit& e, std::vector<Pulse>* injections);
    void reset_runtime(int x, int y);

    World world_;
    std::vector<Runtime> rt_;
    std::vector<Pulse> pulses_;
    std::vector<Edit> pending_;
    uint64_t tick_ = 0;
    uint32_t rng_ = 1;
    // Scratch buffers reused every tick.
    std::vector<int32_t> arrival_; // index into arrivals_ per cell*4+side, -1 if none
    std::vector<Pulse> arrivals_;
    std::vector<Pulse> out_;
};

uint64_t trace_hash(uint64_t h, const TickResult& r);

} // namespace spore
