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

enum class Op : uint8_t { Empty, Source, Turn, Fork, Add, Mult, Mod, Count, Every, Random, Note, Gate, Chance, Delay, Control, Chord,
                          Meet, Switch, Drunk };
constexpr int kOpCount = 19;

// MEET combines the data pulses that arrive on one tick (ADR 0002 §1).
enum MeetMode : uint8_t { MeetSum, MeetMax, MeetMin, MeetDiff, kMeetModeCount };
const char* meet_mode_name(int mode);
constexpr bool plays_notes(Op op) { return op == Op::Note || op == Op::Chord; }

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
int32_t control_map(Op op, int32_t v);  // PRD §3 control-port mapping (SET)
int32_t nudge_map(Op op, int32_t live, int32_t v); // NUDGE: live + v, wrapped into range (ADR 0003)
constexpr bool nudgeable(Op op) { return op != Op::Switch && op != Op::Empty; } // with OpInfo::modulatable
constexpr int kEmitMin = -127, kEmitMax = 127; // SOURCE's emitted value
constexpr int kSpanMin = 1, kSpanMax = 32, kSpanDefault = 8; // DRUNK's walk: positions 0..span-1 (ADR 0004)
int drunk_start(int span);                        // where a DRUNK walk starts: the middle of its span
int drunk_fold(int64_t position, int span);       // reflect a position back into 0..span-1
int pitch(int32_t degree, int root, Scale scale, int octave);
enum class ChordVoicing : uint8_t { Triad, Open };
constexpr int kChordVoicingCount = 2;
const char* voicing_name(ChordVoicing voicing);
std::array<uint8_t, 3> chord_pitches(int32_t degree, int root, Scale scale, int octave, ChordVoicing voicing);

enum Part : uint8_t { Tone, Pluck, Drone, Percussion, kPartCount };
constexpr int part_count(Op op) { return op == Op::Chord ? 2 : static_cast<int>(kPartCount); } // Tone and Pluck can ring a full chord
// Shared effects (ADR 0005). Each is 0-100 and a CONTROL target.
enum FxTarget : uint8_t { DelayTime, DelayFeedback, DelayTone, DelayLevel, ReverbDecay, ReverbTone, ReverbLevel,
                          kFxTargetCount };
constexpr int kDelayTargets = ReverbDecay; // DelayTime..DelayLevel; the rest are the reverb's
enum class DelayMode : uint8_t { PingPong, Stereo, Tape };
constexpr int kDelayModeCount = 3;
const char* delay_mode_name(DelayMode mode);
// DELAY TIME is stored 0-100 like every control and read as one of eight
// tempo-synced divisions, so a CONTROL pulse can select one.
constexpr int kDelayDivisionCount = 8;
int delay_division(int value);           // 0-100 -> 0..7
int delay_division_value(int division);  // 0..7 -> its stored value
float delay_sixteenths(int division);    // length in sixteenth notes
const char* delay_division_name(int division);
float reverb_decay_seconds(int value);   // 0-99 -> 0.5-20 s; 100 freezes
constexpr int kReverbFreeze = 100;
enum PartControl : uint8_t { Level, Pan, Cutoff, DelaySend, ReverbSend, kPartControlCount };
constexpr int kControlCount = kFxTargetCount + static_cast<int>(kPartCount) * kPartControlCount;
constexpr int part_control(Part part, PartControl control) {
    return kFxTargetCount + static_cast<int>(part) * kPartControlCount + control;
}
constexpr Part control_part(int target) {
    return target < kFxTargetCount ? kPartCount : static_cast<Part>((target - kFxTargetCount) / kPartControlCount);
}
// CONTROL destinations: DELAY, REVERB, then the four parts.
constexpr int kControlGroupCount = 2 + static_cast<int>(kPartCount);
int control_group(int target);
int control_group_first(int group);
int control_group_size(int group);
const char* control_group_name(int group);
const char* control_name(int target);
using ControlValues = std::array<int16_t, kControlCount>;
inline ControlValues untouched_controls() {
    ControlValues values;
    values.fill(-1);
    return values;
}
const char* part_name(Part part);
Part legacy_part(int channel); // one-based MIDI channel
constexpr std::array<uint8_t, 7> kNoteLengths{0, 1, 2, 4, 8, 16, 32}; // zero uses world gate
constexpr std::array<uint8_t, kPartCount> kPartPanDefaults{45, 56, 50, 47};

struct PartSettings {
    uint8_t preset = 0;
    uint8_t brightness = 45, decay = 50, level = 65;
    bool mute = false;
    uint8_t delay = 25, reverb = 35;
    uint8_t pan = 50, cutoff = 100;
    bool operator==(const PartSettings& other) const;
};

struct SoundSettings {
    std::array<PartSettings, kPartCount> parts{};
    // DELAY 1/8 dotted, feedback 32%, neutral tone; reverb about 5 s.
    std::array<uint8_t, kFxTargetCount> fx{43, 32, 50, 55, 55, 60, 45};
    DelayMode delay_mode = DelayMode::PingPong;
    uint8_t master = 100;
    int8_t solo = -1; // the soloed part, or -1. Live only: not saved or compared.
    SoundSettings();
    const uint8_t& control(int target) const;
    uint8_t& control(int target);
    bool audible(int part) const { return !parts[part].mute && (solo < 0 || solo == part); }
    bool operator==(const SoundSettings& other) const {
        return parts == other.parts && fx == other.fx && delay_mode == other.delay_mode && master == other.master;
    }
};

struct Cell {
    Op op = Op::Empty;
    uint8_t mount = E;  // output heading; data enters from behind (TURN: any side but the front)
    int32_t param = 0;  // NOTE/CHORD MIDI channel (1–16), CONTROL target, or operator parameter
    uint8_t octave = 4; // NOTE/CHORD, 2-6
    uint8_t option = 0; // NOTE/CHORD 0=PASS 1=KEEP; GATE/SWITCH branch 0=R 1=L; MEET 0=NEED 1, 1=NEED 2
    Part part = Tone;
    uint8_t length = 0; // ticks, zero inherits the world gate
    ChordVoicing voicing = ChordVoicing::Triad;
    int16_t emit = 0;   // SOURCE: the value each pulse carries
    uint8_t nudge = 0;  // modulatable operators but SWITCH: 0=SET, 1=NUDGE (a value input adds to the live value)
    uint8_t span = kSpanDefault; // DRUNK: the walk covers 0..span-1
};
Cell make_cell(Op op);

// Ports. `from` is the side a pulse enters through (opposite its heading).
bool data_port(const Cell& c, int from);
bool value_port(const Cell& c, int from);
int branch_heading(const Cell& c); // FORK, GATE and SWITCH: the heading of the side output

constexpr int kLegacyWidth = 16, kLegacyHeight = 12;
constexpr int kMapWidth = 64, kMapHeight = 48;

struct World {
    int width = kLegacyWidth, height = kLegacyHeight;
    std::vector<Cell> cells; // row-major
    int bpm = 120;
    int gate = 50; // percent of a tick, 10-200
    int root = 0;  // 0 = C
    Scale scale = Scale::Minor;
    uint32_t seed = 0x5EED5EEDu;
    SoundSettings sound;

    World() : cells(static_cast<size_t>(width * height)) {}
    World(int w, int h) : width(w), height(h), cells(static_cast<size_t>(w * h)) {}
    bool in(int x, int y) const { return x >= 0 && y >= 0 && x < width && y < height; }
    Cell& at(int x, int y) { return cells[static_cast<size_t>(y * width + x)]; }
    const Cell& at(int x, int y) const { return cells[static_cast<size_t>(y * width + x)]; }
    void set(int x, int y, Op op, int mount = E, int param = INT32_MIN, int octave = 4, int option = 0);
};

World expand_map(World world);

struct Runtime {
    int32_t param = 0;
    int32_t counter = 0; // COUNT; DRUNK: the walk's position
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
    // a data pulse or fired (SOURCE), and the last root pitch requested.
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
    Part part;
    uint8_t length;
    uint8_t drum;
};

struct Edit {
    enum Kind : uint8_t { Place, Erase, Rotate, Param, Octave, Move, Restore, Inject, Option, NotePart, NoteLength,
                          ControlDestination, ControlParameter, Voicing, Emit, Nudge, Span } kind;
    int16_t x = 0, y = 0, x2 = 0, y2 = 0;
    int32_t value = 0; // Param/Octave/Emit delta; Inject heading
    int16_t pulse = 0; // Inject: the injected pulse's value
    Op op = Op::Empty; // Place
    Cell cell{};       // Restore
};

struct TickResult {
    uint64_t tick = 0;
    std::vector<Note> notes; // deduplicated and capped, request order
    ControlValues controls = untouched_controls(); // last write per target; -1 means no change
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

    TickResult step(bool internal_audio = false);

    void panic();    // clear pulses + pending edits; keep layout, runtime, tick, PRNG
    void reset();    // restore authored params, clear transient state, tick 0, PRNG = seed
    void set_world_settings(int bpm, int gate, int root, Scale scale);
    void set_sound(const SoundSettings& sound) { world_.sound = sound; }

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
