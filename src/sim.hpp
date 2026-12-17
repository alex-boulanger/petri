#pragma once

// Petri deterministic simulation (PRD §3). No I/O, no clocks, no allocation
// growth beyond the grid size: identical inputs give identical outputs on
// host and Brick.

#include <array>
#include <climits>
#include <cstdint>
#include <string>
#include <vector>

namespace petri {

enum Dir : uint8_t { N = 0, E = 1, S = 2, W = 3 };
inline int opposite(int d) { return (d + 2) & 3; }
inline int right_of(int d) { return (d + 1) & 3; }
inline int left_of(int d) { return (d + 3) & 3; }

enum class Op : uint8_t { Empty, Source, Turn, Fork, Add, Mult, Mod, Count, Every, Random, Note, Gate, Chance, Delay, Control,
                          Meet, Switch, Drunk, Paint, Cycle, Splash, Sort, Beat };
constexpr int kOpCount = 23;

// One scale for everything (ADR 0007): a value is 0-35, written 0-9 then A-Z,
// and arithmetic wraps. kUnset means "not set": the receiver uses its own.
constexpr int kDigits = 36, kTop = kDigits - 1, kUnset = -1;
char digit(int v);                   // 0-35 -> '0'..'Z'; unset -> '.'
int digit_value(char c);             // inverse; -2 if it isn't one
constexpr int digit_percent(int v) { // 0 -> 0, I -> 50, Z -> 100: for 0-100 settings
    return v <= 18 ? (v * 50 + 9) / 18 : 50 + ((v - 18) * 50 + 8) / 17;
}
int percent_digit(int percent); // the nearest digit

// What a pulse carries (ADR 0010): one value, a color, and whether it plays
// the notes it reaches. A color means nothing by itself: each block's settings
// say which color they listen to.
enum class Color : uint8_t { Green, Purple, Blue, Yellow, Red, Pink };
constexpr int kColorCount = 6;
const char* color_name(Color c);
constexpr bool default_trig(Color c) { return c == Color::Green; } // a new color starts with this fill
struct Signal {
    int8_t value = 0;
    Color color = Color::Green;
    bool trig = true;
    Signal() = default;
    Signal(int v, Color c = Color::Green) : Signal(v, c, default_trig(c)) {}
    Signal(int v, Color c, bool t) : value(static_cast<int8_t>(v)), color(c), trig(t) {}
    Signal with(int v) const { return {v, color, trig}; }
    bool operator==(const Signal& o) const { return value == o.value && color == o.color && trig == o.trig; }
};
// PAINT's TRIG setting: leave a pulse filled or outlined as it was, or choose.
enum PaintTrig : uint8_t { KeepTrig, MakePlay, MakeSilent, kPaintTrigCount };

// MEET combines the data pulses that arrive on one tick (ADR 0002 §1).
enum MeetMode : uint8_t { MeetSum, MeetMax, MeetMin, MeetDiff, kMeetModeCount };
const char* meet_mode_name(int mode);
constexpr bool plays_notes(Op op) { return op == Op::Note; }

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
int32_t wrap_into(int32_t v, int min, int max); // a pulse's value as a setting: itself in range, else it goes round
int32_t control_map(Op op, int32_t v);          // a side input's value as the main number (SET)
int32_t nudge_map(Op op, int32_t live, int32_t v); // NUDGE: live + v, wrapped into range (ADR 0003)
constexpr int kSpanMin = 1, kSpanMax = kTop, kSpanDefault = 8; // DRUNK's walk: positions 0..span-1 (ADR 0004)
int drunk_start(int span);                        // where a DRUNK walk starts: the middle of its span
int drunk_fold(int64_t position, int span);       // reflect a position back into 0..span-1
// PITCH climbs the scale from the octave's root; notes above kTopKey fold down by octaves.
constexpr int kTopKey = 96;
int pitch(int32_t degree, int root, Scale scale, int octave);

// The CHORD engine's notes (ADR 0011): HARMO picks a shape in scale steps, so it
// always stays in the scale; MORPH opens it out by octaves. Macros are 0-1.
constexpr int kChordShapeCount = 8;
int chord_shape(float harmo);
const char* chord_shape_name(int shape);
struct ChordTones {
    std::array<uint8_t, 4> keys{};
    int count = 0;
};
ChordTones chord_tones(int key, int root, Scale scale, float harmo, float morph);

// Four equal tracks. The code calls them parts.
enum Part : uint8_t { Track1, Track2, Track3, Track4, kPartCount };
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
enum PartControl : uint8_t { Level, Pan, Cutoff, DelaySend, ReverbSend, HarmoKnob, TimbreKnob, MorphKnob, kPartControlCount };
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
const char* short_control_name(int target); // without its group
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
// Any track can use any engine (ADR 0011). Patches store the names.
enum Engine : uint8_t { Fm, String, Modal, Chord, Noise, kEngineCount };
const char* engine_name(int engine);

struct PartSettings {
    uint8_t engine = Fm;
    // The macros, for notes whose pulses didn't set them (ADR 0009). Each engine
    // reads them its own way; SoundSettings() picks the defaults of each part.
    uint8_t harmo = 50, timbre = 45, morph = 50;
    uint8_t decay = 50, level = 65;
    bool mute = false;
    uint8_t delay = 25, reverb = 35;
    uint8_t pan = 50, cutoff = 100;
    bool operator==(const PartSettings& other) const;
};
void default_macros(PartSettings& p); // HARMO, TIMBRE, MORPH and DECAY that suit its engine
void change_engine(PartSettings& p, int engine); // brings its default macros, unless the player set others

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

// A block's settings (ADR 0010). Each can listen to a pulse color.
enum class Field : uint8_t { Value, Pitch, Octave, Length, Timbre, Morph, Harmo, Decay, Filter, Track, Option,
                             Emit, Color, Trig, Span, Side, Fill,
                             Knob, // the first of CONTROL's knobs; the others follow
                             kEnd = Knob + kPartControlCount };
constexpr int kFieldCount = static_cast<int>(Field::kEnd);
constexpr Field knob_field(int knob) { return static_cast<Field>(static_cast<int>(Field::Knob) + knob); }
constexpr bool is_knob(Field f) { return f >= Field::Knob; }
struct Setting {
    Field field;
    const char* name;
    int min, max;
    bool wraps;   // a list of choices that goes round, rather than a number
    bool listens; // can take a color
};

// The values behind the settings: what the player wrote in a Cell, and the
// live copy in its Runtime that pulses change.
struct Settings {
    int32_t param = 0;  // the main number; NOTE: MIDI channel (1–16); CONTROL: its group; PAINT: its Color
    uint8_t octave = 4; // NOTE, 2-6
    uint8_t option = 0; // NOTE 0=PASS 1=KEEP; GATE/SWITCH branch 0=R 1=L; MEET 0=NEED 1, 1=NEED 2
    Part part = Track1;
    uint8_t length = 0; // ticks, zero inherits the world gate
    Signal emit{};      // SOURCE: what each pulse carries; CYCLE and SPLASH: its color is their first one
    uint8_t fill = KeepTrig; // PAINT: a PaintTrig
    uint8_t nudge = 0;  // modulatable operators but SWITCH: 0=SET, 1=NUDGE (a pulse adds to the main number)
    uint8_t span = kSpanDefault; // DRUNK: the walk covers 0..span-1; BEAT: filled pulses per round
    // NOTE: the scale degree, then the sound; unset uses the track's knob.
    int8_t pitch = 0, timbre = kUnset, morph = kUnset, harmo = kUnset, decay = kUnset, filter = kUnset;
};

using Colors = std::array<int8_t, kFieldCount>; // the Color each setting listens to, or kUnset
constexpr Colors no_colors() {
    Colors colors{};
    for (size_t i = 0; i < colors.size(); ++i) colors[i] = kUnset;
    return colors;
}

struct Cell : Settings {
    Op op = Op::Empty;
    uint8_t mount = E; // output heading; data enters from behind (TURN: any side but the front)
    Colors listen = no_colors();
    int8_t& color(Field f) { return listen[static_cast<size_t>(f)]; }
    int8_t color(Field f) const { return listen[static_cast<size_t>(f)]; }
};
Cell make_cell(Op op);
Colors default_colors(const Cell& c); // what a new block listens to

const std::vector<Setting>& settings(const Cell& c); // in menu order; CONTROL's depend on its group
const Setting* find_setting(const Cell& c, Field f); // nullptr if it has none
int32_t get(const Settings& s, Field f);
void put(Settings& s, Field f, int32_t v); // v must be in the setting's range
std::string setting_text(const Cell& c, Field f, int32_t v);
const char* listen_name(int color); // a color's name, or OFF

// Ports. `from` is the side a pulse enters through (opposite its heading).
bool data_port(const Cell& c, int from);
bool value_port(const Cell& c, int from, const Settings& live);
inline bool value_port(const Cell& c, int from) { return value_port(c, from, c); }
constexpr bool branches(Op op) { return op == Op::Fork || op == Op::Gate || op == Op::Switch || op == Op::Sort; }
int branch_heading(const Cell& c, const Settings& live);
inline int branch_heading(const Cell& c) { return branch_heading(c, c); } // the heading of the side output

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
    // A CONTROL with one color on one knob: an FxTarget or a part_control().
    void control(int x, int y, int mount, int target, Color color = Color::Green);
};

World expand_map(World world);

struct Runtime : Settings { // the settings as pulses have left them
    int32_t counter = 0; // COUNT, CYCLE, BEAT: where they are; DRUNK: the walk's position; SPLASH: its last pick
    uint64_t hits = 0;   // EVERY
    bool has_input = false;
    Signal last_input;
    uint64_t control_tick = UINT64_MAX; // last tick a pulse changed a setting
    // DELAY: pulses held in arrival order, released one per tick at most.
    struct Held {
        uint64_t due;
        Signal signal;
    };
    std::array<Held, kTop> held{};
    uint8_t held_first = 0, held_count = 0;
    // Display only (not part of the trace hash): last tick this operator handled
    // a data pulse or fired (SOURCE), and the last root pitch requested.
    uint64_t active_tick = UINT64_MAX;
    uint8_t note = 0;
};

struct Pulse {
    int16_t x, y;
    uint8_t heading;
    Signal signal;
};

struct Note {
    uint8_t channel; // 0-15
    uint8_t pitch;
    Part part;
    uint8_t length;
    int8_t timbre = kUnset, morph = kUnset, harmo = kUnset, decay = kUnset, filter = kUnset; // 0-35
    uint8_t root = 0; // for the CHORD engine
    Scale scale = Scale::Minor;
};

struct Edit {
    enum Kind : uint8_t { Place, Erase, Rotate, Move, Restore, Inject,
                          Change, // a setting, by `value` steps from its live value
                          Listen  // the color a setting listens to, by `value` steps
                        } kind;
    int16_t x = 0, y = 0, x2 = 0, y2 = 0;
    int32_t value = 0; // Change/Listen steps; Inject heading
    Field field = Field::Value; // Change, Listen
    Signal pulse{};    // Inject: what the pulse carries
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

// The color a painter gives now (SOURCE, PAINT, CYCLE's next, SPLASH's last).
constexpr bool gives_color(Op op) { return op == Op::Source || op == Op::Paint || op == Op::Cycle || op == Op::Splash; }
Color given_color(Op op, const Settings& s, int counter = 0);

uint64_t trace_hash(uint64_t h, const TickResult& r);

} // namespace petri
