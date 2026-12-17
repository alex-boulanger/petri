#include "sim.hpp"

#include <algorithm>
#include <cmath>

namespace spore {

namespace {
const OpInfo kInfo[kOpCount] = {
    {'.', "EMPTY", false, false, 0, 0, 0},
    {'S', "SOURCE", true, true, 1, kTop, 4},
    {'>', "TURN", false, false, 0, 0, 0},
    {'Y', "FORK", true, false, 0, 1, 0},
    {'+', "ADD", true, true, 0, kTop, 1},
    {'*', "MULT", true, true, 0, kTop, 2},
    {'%', "MOD", true, true, 1, kTop, 7},
    {'#', "COUNT", true, true, 1, kTop, 8},
    {'/', "EVERY", true, true, 1, kTop, 4},
    {'R', "RANDOM", true, true, 1, kTop, 8},
    {'O', "NOTE", true, false, 1, 16, 1},
    {'=', "GATE", true, true, 0, kTop, 4},
    {'?', "CHANCE", true, true, 0, kTop, 18},
    {'~', "DELAY", true, true, 1, kTop, 2},
    {'f', "CONTROL", true, false, 0, kControlGroupCount - 1, 0},
    {'&', "MEET", true, false, 0, kMeetModeCount - 1, MeetSum},
    {'j', "SWITCH", true, true, 0, 1, 0},
    {'w', "DRUNK", true, true, 1, kTop, 2},
    {'@', "PAINT", true, true, 0, kColorCount - 1, static_cast<int>(Color::Purple)},
    {'C', "CYCLE", true, true, 1, kColorCount, 3},
    {'P', "SPLASH", true, true, 1, kColorCount, 3},
    {'T', "SORT", true, true, 0, kColorCount - 1, static_cast<int>(Color::Purple)},
    {'M', "BEAT", true, true, 1, kTop, 4},
};

// Every block's settings, in menu order (ADR 0010). The main number is named
// here; its range comes from kInfo.
Setting number(Op op, const char* name, bool wraps = false) {
    return {Field::Value, name, info(op).min, info(op).max, wraps, true};
}
constexpr Setting kSide{Field::Side, "SIDE", 0, 1, true, false};
constexpr Setting macro(Field f, const char* name) { return {f, name, kUnset, kTop, false, true}; }

std::vector<Setting> note_settings() {
    std::vector<Setting> all{{Field::Pitch, "PITCH", 0, kTop, false, true}, {Field::Octave, "OCTAVE", 2, 6, false, true}};
    all.push_back({Field::Length, "LENGTH", 0, static_cast<int>(kNoteLengths.size()) - 1, true, true});
    for (const Setting& m : {macro(Field::Timbre, "TIMBRE"), macro(Field::Morph, "MORPH"), macro(Field::Harmo, "HARMO"),
                             macro(Field::Decay, "DECAY"), macro(Field::Filter, "FILTER")})
        all.push_back(m);
    all.push_back({Field::Track, "TRACK", 0, kPartCount - 1, true, true});
    all.push_back(number(Op::Note, "CHANNEL"));
    all.push_back({Field::Option, "PULSE", 0, 1, true, false});
    return all;
}

std::vector<Setting> op_settings(Op op) {
    const Setting branch{Field::Option, "ELSE", 0, 1, true, true};
    switch (op) {
    case Op::Source:
        return {number(op, "PERIOD"), {Field::Emit, "VALUE", 0, kTop, false, true},
                {Field::Color, "COLOR", 0, kColorCount - 1, true, true}, {Field::Trig, "TRIG", 0, 1, true, true}, kSide};
    case Op::Fork: return {number(op, "BRANCH", true)};
    case Op::Add:
    case Op::Mult:
    case Op::Mod:
    case Op::Random: return {number(op, "VALUE"), kSide};
    case Op::Count: return {number(op, "LIMIT"), kSide};
    case Op::Every: return {number(op, "EVERY"), kSide};
    case Op::Chance: return {number(op, "CHANCE"), kSide};
    case Op::Delay: return {number(op, "TICKS"), kSide};
    case Op::Drunk: return {number(op, "STEP"), {Field::Span, "SPAN", kSpanMin, kSpanMax, false, true}, kSide};
    case Op::Gate: return {number(op, "AT LEAST"), branch, kSide};
    case Op::Switch: return {number(op, "POSITION", true), branch};
    case Op::Meet: return {number(op, "MODE", true), {Field::Option, "NEED", 0, 1, true, true}};
    case Op::Paint: return {number(op, "COLOR", true), {Field::Fill, "TRIG", 0, kPaintTrigCount - 1, true, true}, kSide};
    case Op::Cycle:
    case Op::Splash: return {number(op, "COLORS"), {Field::Color, "FROM", 0, kColorCount - 1, true, true}, kSide};
    case Op::Sort: return {number(op, "COLOR", true), {Field::Option, "SIDE OUT", 0, 1, true, true}, kSide};
    case Op::Beat: return {number(op, "STEPS"), {Field::Span, "HITS", 1, kTop, false, true}, kSide};
    case Op::Note: return note_settings();
    default: return {}; // TURN has none; CONTROL's depend on its group
    }
}

std::vector<Setting> control_settings(int group) {
    std::vector<Setting> all{{Field::Value, "MOVES", 0, kControlGroupCount - 1, true, false}};
    for (int k = 0; k < control_group_size(group); ++k)
        all.push_back({knob_field(k), short_control_name(control_group_first(group) + k), 0, kTop, false, true});
    return all;
}

const int kMajor[] = {0, 2, 4, 5, 7, 9, 11};
const int kMinor[] = {0, 2, 3, 5, 7, 8, 10};
const int kMajorPenta[] = {0, 2, 4, 7, 9};
const int kMinorPenta[] = {0, 3, 5, 7, 10};

const int kDx[4] = {0, 1, 0, -1};
const int kDy[4] = {-1, 0, 1, 0};

int64_t floor_div(int64_t x, int64_t n) { return (x - floor_mod(x, n)) / n; }

struct ScaleSteps {
    const int* offsets;
    int count;

    int semitones(int degree) const {
        return 12 * static_cast<int>(floor_div(degree, count)) + offsets[floor_mod(degree, count)];
    }
};

ScaleSteps scale_steps(Scale scale) {
    switch (scale) {
    case Scale::Major: return {kMajor, 7};
    case Scale::Minor: return {kMinor, 7};
    case Scale::MajorPenta: return {kMajorPenta, 5};
    case Scale::MinorPenta: return {kMinorPenta, 5};
    }
    return {kMinor, 7};
}

} // namespace

char digit(int v) { return v < 0 || v >= kDigits ? '.' : v < 10 ? static_cast<char>('0' + v) : static_cast<char>('A' + v - 10); }

int digit_value(char c) {
    if (c == '.') return kUnset;
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'Z') return c - 'A' + 10;
    return -2;
}

int percent_digit(int percent) {
    int best = 0;
    for (int v = 1; v < kDigits; ++v)
        if (std::abs(digit_percent(v) - percent) < std::abs(digit_percent(best) - percent)) best = v;
    return best;
}

const char* color_name(Color c) {
    static const char* names[] = {"GREEN", "PURPLE", "BLUE", "YELLOW", "RED", "PINK"};
    return names[static_cast<size_t>(c)];
}

const OpInfo& info(Op op) { return kInfo[static_cast<int>(op)]; }

const char* meet_mode_name(int mode) {
    static const char* names[] = {"SUM", "MAX", "MIN", "DIFF"};
    return mode >= 0 && mode < kMeetModeCount ? names[mode] : "?";
}

const char* part_name(Part part) {
    static const char* names[] = {"TRACK 1", "TRACK 2", "TRACK 3", "TRACK 4"};
    return names[part];
}

const char* control_name(int target) {
    static const char* fx[] = {"DELAY TIME",   "DELAY FEEDBACK", "DELAY TONE", "DELAY LEVEL",
                               "REVERB DECAY", "REVERB TONE",    "REVERB LEVEL"};
    static const char* part[] = {"LEVEL", "PAN", "FILTER", "DELAY SEND", "REVERB SEND", "HARMO", "TIMBRE", "MORPH"};
    return target < kFxTargetCount ? fx[target] : part[(target - kFxTargetCount) % kPartControlCount];
}

const char* short_control_name(int target) {
    static const char* fx[] = {"TIME", "FEEDBACK", "TONE", "LEVEL", "DECAY", "TONE", "LEVEL"};
    if (target < kFxTargetCount) return fx[target];
    switch ((target - kFxTargetCount) % kPartControlCount) {
    case DelaySend: return "DELAY";
    case ReverbSend: return "REVERB";
    default: return control_name(target);
    }
}

int control_group(int target) {
    if (target < kDelayTargets) return 0;
    if (target < kFxTargetCount) return 1;
    return 2 + control_part(target);
}

int control_group_first(int group) {
    if (group == 0) return DelayTime;
    if (group == 1) return ReverbDecay;
    return part_control(static_cast<Part>(group - 2), Level);
}

int control_group_size(int group) {
    if (group == 0) return kDelayTargets;
    if (group == 1) return kFxTargetCount - kDelayTargets;
    return kPartControlCount;
}

const char* control_group_name(int group) {
    if (group == 0) return "DELAY";
    if (group == 1) return "REVERB";
    return part_name(static_cast<Part>(group - 2));
}

const char* delay_mode_name(DelayMode mode) {
    static const char* names[] = {"PING-PONG", "STEREO", "TAPE"};
    return names[static_cast<int>(mode) % kDelayModeCount];
}

int delay_division(int value) { return (std::clamp(value, 0, 100) * (kDelayDivisionCount - 1) + 50) / 100; }

int delay_division_value(int division) {
    const int d = std::clamp(division, 0, kDelayDivisionCount - 1);
    return (d * 100 + (kDelayDivisionCount - 1) / 2) / (kDelayDivisionCount - 1);
}

float delay_sixteenths(int division) {
    static const float lengths[kDelayDivisionCount] = {1, 4.0f / 3, 2, 3, 8.0f / 3, 4, 6, 8};
    return lengths[std::clamp(division, 0, kDelayDivisionCount - 1)];
}

const char* delay_division_name(int division) {
    static const char* names[kDelayDivisionCount] = {"1/16", "1/8T", "1/8", "1/8.", "1/4T", "1/4", "1/4.", "1/2"};
    return names[std::clamp(division, 0, kDelayDivisionCount - 1)];
}

float reverb_decay_seconds(int value) {
    return 0.5f * std::pow(40.0f, std::clamp(value, 0, 99) / 99.0f);
}

Part legacy_part(int channel) {
    switch (channel) {
    case 2: case 4: return Track3;
    case 3: return Track2;
    case 10: return Track4;
    default: return Track1;
    }
}

bool PartSettings::operator==(const PartSettings& other) const {
    return engine == other.engine && harmo == other.harmo && timbre == other.timbre && morph == other.morph && decay == other.decay &&
           level == other.level && mute == other.mute && delay == other.delay && reverb == other.reverb &&
           pan == other.pan && cutoff == other.cutoff;
}

SoundSettings::SoundSettings() {
    for (size_t i = 0; i < parts.size(); ++i) parts[i].pan = kPartPanDefaults[i];
    constexpr Engine engines[kPartCount] = {Fm, String, Noise, Chord};
    for (size_t i = 0; i < parts.size(); ++i) {
        parts[i].engine = engines[i];
        default_macros(parts[i]);
    }
}

const uint8_t& SoundSettings::control(int target) const {
    constexpr uint8_t PartSettings::* fields[] = {&PartSettings::level, &PartSettings::pan, &PartSettings::cutoff,
                                                  &PartSettings::delay, &PartSettings::reverb,
                                                  &PartSettings::harmo, &PartSettings::timbre, &PartSettings::morph};
    if (target < kFxTargetCount) return fx[target];
    return parts[control_part(target)].*fields[(target - kFxTargetCount) % kPartControlCount];
}

uint8_t& SoundSettings::control(int target) {
    return const_cast<uint8_t&>(static_cast<const SoundSettings&>(*this).control(target));
}

const char* engine_name(int engine) {
    static const char* names[kEngineCount] = {"FM", "STRING", "MODAL", "CHORD", "NOISE"};
    return names[engine];
}

void default_macros(PartSettings& p) {
    struct Macros {
        uint8_t harmo, timbre, morph, decay;
    };
    static constexpr Macros all[kEngineCount] = {
        {50, 45, 0, 50},  // FM: a ratio of two, no feedback
        {8, 45, 40, 50},  // STRING: a single string
        {8, 45, 40, 50},  // MODAL: harmonic bars
        {43, 40, 0, 55},  // CHORD: a close triad
        {33, 65, 45, 55}, // NOISE: a soft, tuned wind
    };
    const Macros& m = all[p.engine];
    p.harmo = m.harmo, p.timbre = m.timbre, p.morph = m.morph, p.decay = m.decay;
}

void change_engine(PartSettings& p, int engine) {
    PartSettings plain = p;
    default_macros(plain);
    const bool untouched = plain == p;
    p.engine = static_cast<uint8_t>(engine);
    if (untouched) default_macros(p);
}

const char* scale_name(Scale s) {
    switch (s) {
    case Scale::Major: return "MAJOR";
    case Scale::Minor: return "MINOR";
    case Scale::MajorPenta: return "MAJ PENTA";
    case Scale::MinorPenta: return "MIN PENTA";
    }
    return "?";
}

int32_t floor_mod(int64_t x, int64_t n) {
    const int64_t m = x % n;
    return static_cast<int32_t>(m < 0 ? m + n : m);
}

int32_t wrap_into(int32_t v, int min, int max) {
    if (v >= 0 && v < min) return min; // counts and lengths read 0 as 1
    return min + floor_mod(static_cast<int64_t>(v) - min, max - min + 1);
}

int32_t control_map(Op op, int32_t v) { return wrap_into(v, info(op).min, info(op).max); }

int32_t nudge_map(Op op, int32_t live, int32_t v) {
    const OpInfo& i = info(op);
    return i.min + floor_mod(static_cast<int64_t>(live) + v - i.min, i.max - i.min + 1);
}

int drunk_start(int span) { return (span - 1) / 2; }

int drunk_fold(int64_t position, int span) {
    if (span <= 1) return 0;
    const int period = 2 * (span - 1);
    const int p = floor_mod(position, period);
    return p < span ? p : period - p;
}

int pitch(int32_t degree, int root, Scale scale, int octave) {
    const ScaleSteps steps = scale_steps(scale);
    int key = 12 * (octave + 1) + root + steps.semitones(std::max(0, degree));
    while (key > kTopKey) key -= 12;
    return key;
}

int chord_shape(float harmo) {
    return static_cast<int>(std::lround(std::clamp(harmo, 0.0f, 1.0f) * (kChordShapeCount - 1)));
}

const char* chord_shape_name(int shape) {
    static const char* names[kChordShapeCount] = {"OCTAVE", "FIFTH", "SUSPENDED", "TRIAD", "SIXTH", "SEVENTH", "NINTH", "STACK"};
    return names[shape];
}

ChordTones chord_tones(int key, int root, Scale scale, float harmo, float morph) {
    struct Shape {
        int count;
        std::array<int, 4> steps;
    };
    // Scale steps above the note, for scales of seven notes and of five.
    static constexpr Shape seven[kChordShapeCount] = {{2, {0, 7}}, {3, {0, 4, 7}}, {3, {0, 3, 4}}, {3, {0, 2, 4}},
                                                      {4, {0, 2, 4, 5}}, {4, {0, 2, 4, 6}}, {4, {0, 2, 4, 8}}, {4, {0, 3, 6, 9}}};
    static constexpr Shape five[kChordShapeCount] = {{2, {0, 5}}, {3, {0, 3, 5}}, {3, {0, 1, 3}}, {3, {0, 2, 3}},
                                                     {4, {0, 2, 3, 4}}, {4, {0, 2, 4, 5}}, {4, {0, 2, 3, 6}}, {4, {0, 2, 4, 6}}};
    const ScaleSteps steps = scale_steps(scale);
    const Shape& shape = (steps.count == 7 ? seven : five)[chord_shape(harmo)];
    // The note's degree: the highest one not above it.
    const int above = floor_mod(key - root, 12), base = key - above;
    int degree = 0;
    while (degree + 1 < steps.count && steps.offsets[degree + 1] <= above) ++degree;
    ChordTones out;
    out.count = shape.count;
    // Opened out: the first tones go up an octave one by one, then every second one.
    const int open = static_cast<int>(std::lround(std::clamp(morph, 0.0f, 1.0f) * 4));
    for (int i = 0; i < out.count; ++i) {
        int k = i == 0 ? key : base + steps.semitones(degree + shape.steps[static_cast<size_t>(i)]);
        if (open == 1 || open == 2) k += i < open ? 12 : 0;
        if (open >= 3 && i % 2 == 1) k += 12;
        if (open == 4 && i == 0) k -= 12;
        while (k > kTopKey + 12) k -= 12;
        // Opening out can land on another tone: look for a free octave instead.
        const auto taken = [&](int x) { return std::find(out.keys.begin(), out.keys.begin() + i, x) != out.keys.begin() + i; };
        while (taken(k)) k += 12;
        while (k > 127 || taken(k)) k -= 12;
        out.keys[static_cast<size_t>(i)] = static_cast<uint8_t>(std::max(0, k));
    }
    return out;
}

Cell make_cell(Op op) {
    Cell c;
    c.op = op;
    c.param = info(op).def;
    if (op == Op::Beat) c.span = 1;
    c.listen = default_colors(c);
    return c;
}

Colors default_colors(const Cell& c) {
    Cell d; // only its colors are used
    const auto listen = [&d](Field f, Color color) { d.color(f) = static_cast<int8_t>(color); };
    if (plays_notes(c.op)) {
        listen(Field::Pitch, Color::Green);
        listen(Field::Timbre, Color::Purple);
        listen(Field::Morph, Color::Blue);
        listen(Field::Harmo, Color::Yellow);
        listen(Field::Decay, Color::Red);
        listen(Field::Filter, Color::Pink);
    } else if (c.op == Op::Control && c.param < 2) { // DELAY, REVERB: the knobs in order
        for (int k = 0; k < control_group_size(c.param); ++k) listen(knob_field(k), static_cast<Color>(k));
    } else if (c.op == Op::Control) { // a track: the same colors as a NOTE where it has the same knob
        listen(knob_field(Level), Color::Green);
        listen(knob_field(TimbreKnob), Color::Purple);
        listen(knob_field(MorphKnob), Color::Blue);
        listen(knob_field(HarmoKnob), Color::Yellow);
        listen(knob_field(Pan), Color::Red);
        listen(knob_field(Cutoff), Color::Pink);
    }
    return d.listen;
}

const std::vector<Setting>& settings(const Cell& c) {
    static const auto by_op = [] {
        std::array<std::vector<Setting>, kOpCount> all;
        for (int i = 0; i < kOpCount; ++i) all[static_cast<size_t>(i)] = op_settings(static_cast<Op>(i));
        return all;
    }();
    static const auto by_group = [] {
        std::array<std::vector<Setting>, kControlGroupCount> all;
        for (int i = 0; i < kControlGroupCount; ++i) all[static_cast<size_t>(i)] = control_settings(i);
        return all;
    }();
    return c.op == Op::Control ? by_group[static_cast<size_t>(c.param)] : by_op[static_cast<size_t>(c.op)];
}

const Setting* find_setting(const Cell& c, Field f) {
    for (const Setting& s : settings(c))
        if (s.field == f) return &s;
    return nullptr;
}

int32_t get(const Settings& s, Field f) {
    switch (f) {
    case Field::Value: return s.param;
    case Field::Pitch: return s.pitch;
    case Field::Octave: return s.octave;
    case Field::Length: return static_cast<int32_t>(std::find(kNoteLengths.begin(), kNoteLengths.end(), s.length) - kNoteLengths.begin());
    case Field::Timbre: return s.timbre;
    case Field::Morph: return s.morph;
    case Field::Harmo: return s.harmo;
    case Field::Decay: return s.decay;
    case Field::Filter: return s.filter;
    case Field::Track: return s.part;
    case Field::Option: return s.option;
    case Field::Emit: return s.emit.value;
    case Field::Color: return static_cast<int32_t>(s.emit.color);
    case Field::Trig: return s.emit.trig;
    case Field::Fill: return s.fill;
    case Field::Span: return s.span;
    case Field::Side: return s.nudge;
    default: return 0; // CONTROL's knobs hold nothing: they move the sound
    }
}

void put(Settings& s, Field f, int32_t v) {
    const auto small = static_cast<int8_t>(v);
    switch (f) {
    case Field::Value: s.param = v; break;
    case Field::Pitch: s.pitch = small; break;
    case Field::Octave: s.octave = static_cast<uint8_t>(v); break;
    case Field::Length: s.length = kNoteLengths[static_cast<size_t>(v)]; break;
    case Field::Timbre: s.timbre = small; break;
    case Field::Morph: s.morph = small; break;
    case Field::Harmo: s.harmo = small; break;
    case Field::Decay: s.decay = small; break;
    case Field::Filter: s.filter = small; break;
    case Field::Track: s.part = static_cast<Part>(v); break;
    case Field::Option: s.option = static_cast<uint8_t>(v); break;
    case Field::Emit: s.emit.value = small; break;
    case Field::Color: s.emit.color = static_cast<Color>(v); break;
    case Field::Trig: s.emit.trig = v != 0; break;
    case Field::Fill: s.fill = static_cast<uint8_t>(v); break;
    case Field::Span: s.span = static_cast<uint8_t>(v); break;
    case Field::Side: s.nudge = static_cast<uint8_t>(v); break;
    default: break;
    }
}

const char* listen_name(int color) { return color < 0 ? "OFF" : color_name(static_cast<Color>(color)); }

std::string setting_text(const Cell& c, Field f, int32_t v) {
    const auto either = [v](const char* zero, const char* one) { return std::string(v ? one : zero); };
    switch (f) {
    case Field::Value:
        switch (c.op) {
        case Op::Fork: return either("RIGHT", "LEFT");
        case Op::Switch: return either("FWD", "BRANCH");
        case Op::Meet: return meet_mode_name(v);
        case Op::Sort:
        case Op::Paint: return color_name(static_cast<Color>(v));
        case Op::Control: return control_group_name(v);
        case Op::Note: return std::to_string(v);
        default: return std::string(1, digit(v));
        }
    case Field::Length: {
        const int ticks = kNoteLengths[static_cast<size_t>(v)];
        return ticks ? std::to_string(ticks) + "T" : "WORLD";
    }
    case Field::Track: return std::to_string(v + 1);
    case Field::Option: return plays_notes(c.op) ? either("PASS", "KEEP") : c.op == Op::Meet ? either("1", "2") : either("RIGHT", "LEFT");
    case Field::Color: return color_name(static_cast<Color>(v));
    case Field::Trig: return either("SILENT", "PLAYS");
    case Field::Fill: return v == KeepTrig ? "KEEP" : v == MakePlay ? "PLAYS" : "SILENT";
    case Field::Side: return either("SET", "NUDGE");
    case Field::Timbre:
    case Field::Morph:
    case Field::Harmo:
    case Field::Decay:
    case Field::Filter: return v < 0 ? "TRACK" : std::string(1, digit(v));
    default: return std::string(1, digit(v));
    }
}

bool data_port(const Cell& c, int from) {
    switch (c.op) {
    case Op::Empty:
    case Op::Note: return true;
    case Op::Turn:
    case Op::Meet: return from != c.mount;
    default: return from == opposite(c.mount);
    }
}

int branch_heading(const Cell& c, const Settings& live) {
    const bool left = c.op == Op::Fork ? live.param != 0 : live.option != 0;
    return left ? left_of(c.mount) : right_of(c.mount);
}

bool value_port(const Cell& c, int from, const Settings& live) {
    if (!info(c.op).modulatable) return false;
    if (c.op == Op::Gate || c.op == Op::Switch || c.op == Op::Sort) return from == opposite(branch_heading(c, live));
    return from == left_of(c.mount) || from == right_of(c.mount);
}

void World::set(int x, int y, Op op, int mount, int param, int octave, int option) {
    Cell c = make_cell(op);
    c.mount = static_cast<uint8_t>(mount & 3);
    if (param != INT32_MIN) c.param = param;
    c.listen = default_colors(c); // CONTROL's depend on its group
    if (plays_notes(op)) {
        c.part = legacy_part(c.param);
    }
    c.octave = static_cast<uint8_t>(octave);
    c.option = static_cast<uint8_t>(option & 1);
    at(x, y) = c;
}

void World::control(int x, int y, int mount, int target, Color color) {
    const int group = control_group(target);
    set(x, y, Op::Control, mount, group);
    at(x, y).listen = no_colors();
    at(x, y).color(knob_field(target - control_group_first(group))) = static_cast<int8_t>(color);
}

World expand_map(World world) {
    if (world.width != kLegacyWidth || world.height != kLegacyHeight) return world;
    std::vector<Cell> cells(static_cast<size_t>(kMapWidth * kMapHeight));
    for (int y = 0; y < world.height; ++y)
        std::copy_n(world.cells.begin() + y * world.width, world.width, cells.begin() + y * kMapWidth);
    world.width = kMapWidth;
    world.height = kMapHeight;
    world.cells = std::move(cells);
    return world;
}

Sim::Sim(World w) : world_(std::move(w)) {
    if (world_.seed == 0) world_.seed = 1;
    rt_.resize(world_.cells.size());
    reset();
}

void Sim::reset_runtime(int x, int y) {
    Runtime& r = rt_[static_cast<size_t>(y * world_.width + x)];
    r = Runtime{};
    const Cell& c = world_.at(x, y);
    static_cast<Settings&>(r) = c;
    if (c.op == Op::Drunk) r.counter = drunk_start(c.span);
}

void Sim::reset() {
    pulses_.clear();
    pending_.clear();
    for (int y = 0; y < world_.height; ++y)
        for (int x = 0; x < world_.width; ++x) reset_runtime(x, y);
    tick_ = 0;
    rng_ = world_.seed;
}

void Sim::panic() {
    pulses_.clear();
    pending_.clear();
    for (Runtime& r : rt_) r.held_count = 0; // held pulses are pulses too
}

void Sim::set_world_settings(int bpm, int gate, int root, Scale scale) {
    world_.bpm = std::min(200, std::max(40, bpm));
    world_.gate = std::min(200, std::max(10, gate));
    world_.root = floor_mod(root, 12);
    world_.scale = scale;
}

bool Sim::queue(const Edit& e) {
    if (pending_.size() >= kMaxPendingEdits) return false;
    pending_.push_back(e);
    return true;
}

bool Sim::apply_now(const Edit& e) { return apply(e, nullptr); }

void Sim::flush_edits() {
    for (const Edit& e : pending_) apply(e, nullptr); // Inject is rejected without a tick
    pending_.clear();
}

namespace {
// Positions stay inside a limit that just changed.
void settle(const Cell& c, Runtime& r) {
    if (c.op == Op::Count || c.op == Op::Cycle || c.op == Op::Beat) r.counter %= r.param;
    if (c.op == Op::Drunk) r.counter = std::min<int32_t>(r.counter, r.span - 1);
}

// A pulse reaching a block changes every setting that listens to its color.
// False if none does. CONTROL's knobs are collected in `controls`.
bool hear(const Cell& c, Runtime& r, const Signal& s, ControlValues& controls) {
    bool heard = false;
    for (const Setting& setting : settings(c)) {
        if (!setting.listens || c.color(setting.field) != static_cast<int8_t>(s.color)) continue;
        heard = true;
        if (is_knob(setting.field)) {
            const int target = control_group_first(c.param) + static_cast<int>(setting.field) - static_cast<int>(Field::Knob);
            controls[static_cast<size_t>(target)] = static_cast<int16_t>(digit_percent(s.value));
        } else if (setting.field == Field::Value && r.nudge) {
            r.param = nudge_map(c.op, r.param, s.value);
        } else {
            put(r, setting.field, wrap_into(s.value, setting.min, setting.max));
        }
    }
    if (heard) settle(c, r);
    return heard;
}
} // namespace

bool Sim::apply(const Edit& e, std::vector<Pulse>* injections) {
    if (!world_.in(e.x, e.y)) return false;
    Cell& c = world_.at(e.x, e.y);
    Runtime& r = rt_[static_cast<size_t>(e.y * world_.width + e.x)];
    switch (e.kind) {
    case Edit::Place:
        if (c.op != Op::Empty || e.op == Op::Empty) return false;
        c = make_cell(e.op);
        reset_runtime(e.x, e.y);
        return true;
    case Edit::Erase:
        if (c.op == Op::Empty) return false;
        c = Cell{};
        reset_runtime(e.x, e.y);
        return true;
    case Edit::Rotate:
        if (c.op == Op::Empty || plays_notes(c.op)) return false;
        c.mount = static_cast<uint8_t>((c.mount + 1) & 3);
        return true;
    case Edit::Move: {
        if (c.op == Op::Empty || !world_.in(e.x2, e.y2)) return false;
        Cell& d = world_.at(e.x2, e.y2);
        if (d.op != Op::Empty) return false;
        d = c;
        c = Cell{};
        reset_runtime(e.x, e.y);
        reset_runtime(e.x2, e.y2);
        return true;
    }
    case Edit::Restore:
        c = e.cell;
        reset_runtime(e.x, e.y);
        return true;
    case Edit::Inject:
        if (!injections) return false;
        injections->push_back({e.x, e.y, static_cast<uint8_t>(e.value & 3), e.pulse});
        return true;
    case Edit::Change: {
        const Setting* setting = find_setting(c, e.field);
        if (!setting || is_knob(e.field)) return false;
        const int64_t v = static_cast<int64_t>(get(r, e.field)) + e.value;
        const int32_t next = setting->wraps ? setting->min + floor_mod(v - setting->min, setting->max - setting->min + 1)
                                            : static_cast<int32_t>(std::clamp<int64_t>(v, setting->min, setting->max));
        put(c, e.field, next);
        put(r, e.field, next);
        // A SOURCE's new color starts with its own fill.
        if (c.op == Op::Source && e.field == Field::Color)
            c.emit.trig = r.emit.trig = default_trig(static_cast<Color>(next));
        if (c.op == Op::Control) c.listen = default_colors(c); // other knobs
        settle(c, r);
        return true;
    }
    case Edit::Listen: {
        const Setting* setting = find_setting(c, e.field);
        if (!setting || !setting->listens) return false;
        c.color(e.field) = static_cast<int8_t>(floor_mod(static_cast<int64_t>(c.color(e.field)) + 1 + e.value, kColorCount + 1) - 1);
        return true;
    }
    }
    return false;
}

uint32_t Sim::next_random() {
    uint32_t x = rng_;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng_ = x;
    return x;
}

uint32_t Sim::random_below(uint32_t n) {
    // Reject the low (2^32 mod n) values so every residue is equally likely.
    // Attempts are capped to keep the tick bounded (PRD §3).
    const uint32_t threshold = (0u - n) % n;
    uint32_t r = next_random();
    for (int attempt = 1; r < threshold && attempt < 32; ++attempt) r = next_random();
    return r % n;
}

TickResult Sim::step(bool internal_audio) {
    TickResult result;
    result.tick = tick_;
    const int width = world_.width;
    const size_t ports = world_.cells.size() * 4;

    // 1. Queued edits in input order.
    std::vector<Pulse> injections;
    for (const Edit& e : pending_) apply(e, &injections);
    pending_.clear();

    // 2. Move. Existing pulses are unique per cell/heading, so only
    //    injections can collide on arrival; they lose.
    arrival_.assign(ports, -1);
    arrivals_.clear();
    auto arrive = [&](const Pulse& p, bool injected) {
        const int nx = p.x + kDx[p.heading], ny = p.y + kDy[p.heading];
        if (!world_.in(nx, ny)) return;
        const size_t slot = static_cast<size_t>((ny * width + nx) * 4 + opposite(p.heading));
        if (arrival_[slot] >= 0) {
            if (injected) ++result.dropped_injections;
            return;
        }
        arrival_[slot] = static_cast<int32_t>(arrivals_.size());
        arrivals_.push_back({static_cast<int16_t>(nx), static_cast<int16_t>(ny), p.heading, p.signal});
    };
    for (const Pulse& p : pulses_) arrive(p, false);
    for (const Pulse& p : injections) arrive(p, true);

    // 3. Settings. A pulse whose color a setting listens to changes it, from
    //    any side, and is used up; CONTROL passes on what enters from behind.
    //    Any other pulse into the perpendicular side of a modulatable operator
    //    (GATE only opposite its branch) changes the main number. In N/E/S/W
    //    order, so the last simultaneous arrival wins. NOTE: step 4.
    for (size_t c = 0; c < world_.cells.size(); ++c) {
        const Cell& cell = world_.cells[c];
        if (cell.op == Op::Empty || plays_notes(cell.op)) continue;
        Runtime& r = rt_[c];
        for (int side = 0; side < 4; ++side) {
            int32_t& slot = arrival_[c * 4 + static_cast<size_t>(side)];
            if (slot < 0) continue;
            const Signal& s = arrivals_[static_cast<size_t>(slot)].signal;
            const bool side_input = value_port(cell, side, r);
            if (hear(cell, r, s, result.controls)) {
                if (cell.op != Op::Control || !data_port(cell, side)) slot = -1;
            } else if (side_input) {
                // SWITCH toggles whatever the value; every other operator takes it.
                // NUDGE adds to the live value; SET replaces it.
                if (cell.op == Op::Switch) r.param ^= 1;
                else r.param = r.nudge ? nudge_map(cell.op, r.param, s.value) : control_map(cell.op, s.value);
                settle(cell, r);
            } else {
                continue;
            }
            r.control_tick = tick_;
        }
    }

    // 4. Data: from behind the mounting; TURN from any side but its front;
    //    NOTE and empty cells from every side. Other arrivals are dropped.
    //    Outgoing headings stay unique per cell: TURN keeps only its last data
    //    arrival in N/E/S/W order, and every other cell emits once per heading.
    out_.clear();
    auto emit = [&](size_t c, int heading, const Signal& signal) {
        out_.push_back({static_cast<int16_t>(c % static_cast<size_t>(width)),
                        static_cast<int16_t>(c / static_cast<size_t>(width)),
                        static_cast<uint8_t>(heading), signal});
    };
    // DELAY releases before accepting, so a full 35-tick delay fits 35 slots.
    for (size_t c = 0; c < world_.cells.size(); ++c) {
        Runtime& r = rt_[c];
        if (world_.cells[c].op != Op::Delay || r.held_count == 0 || r.held[r.held_first].due > tick_) continue;
        r.active_tick = tick_;
        emit(c, world_.cells[c].mount, r.held[r.held_first].signal);
        r.held_first = static_cast<uint8_t>((r.held_first + 1) % r.held.size());
        --r.held_count;
    }
    auto already_requested = [&](const Note& note) {
        for (const Note& other : result.notes) {
            if (internal_audio) {
                if (other.part == note.part && other.pitch == note.pitch)
                    return true;
            } else if (other.channel == note.channel && other.pitch == note.pitch) {
                return true;
            }
        }
        return false;
    };
    auto request_note = [&](const Note& note) {
        if (already_requested(note)) return;
        if (result.notes.size() == kMaxNotesPerTick) ++result.dropped_notes;
        else result.notes.push_back(note);
    };
    // One NOTE at its held values.
    auto play = [&](Runtime& r) {
        r.note = static_cast<uint8_t>(pitch(r.pitch, world_.root, world_.scale, r.octave));
        request_note({static_cast<uint8_t>(r.param - 1), r.note, r.part, r.length, r.timbre, r.morph, r.harmo, r.decay, r.filter,
                      static_cast<uint8_t>(world_.root), world_.scale});
    };
    // Everything that arrives on one tick shapes the same note: first the
    // settings change, then each filled pulse that PITCH listens to plays. Any
    // other filled pulse plays the held pitch, unless one of those plays anyway.
    auto play_cell = [&](size_t c) {
        const Cell& cell = world_.cells[c];
        Runtime& r = rt_[c];
        bool trig = false, played = false;
        const auto arrival = [&](int side) -> const Pulse* {
            const int32_t i = arrival_[c * 4 + static_cast<size_t>(side)];
            return i < 0 ? nullptr : &arrivals_[static_cast<size_t>(i)];
        };
        const auto plays = [&cell](const Signal& s) { return s.trig && static_cast<int8_t>(s.color) == cell.color(Field::Pitch); };
        for (int side = 0; side < 4; ++side) {
            const Pulse* p = arrival(side);
            if (!p) continue;
            const Signal& s = p->signal;
            r.has_input = true;
            r.last_input = s;
            if (r.option == 0) emit(c, p->heading, s);
            if (plays(s)) continue;
            hear(cell, r, s, result.controls);
            trig = trig || s.trig;
        }
        for (int side = 0; side < 4; ++side) {
            const Pulse* p = arrival(side);
            if (!p || !plays(p->signal)) continue;
            hear(cell, r, p->signal, result.controls);
            play(r);
            played = true;
        }
        if (trig && !played) play(r);
        if (trig || played) r.active_tick = tick_; // what the display flashes on
    };
    for (size_t c = 0; c < world_.cells.size(); ++c) {
        const Cell& cell = world_.cells[c];
        Runtime& r = rt_[c];
        if (plays_notes(cell.op)) {
            play_cell(c);
            continue;
        }
        bool turned = false;
        Signal turn_signal;
        int met = 0; // MEET: data arrivals this tick, the pulse whose color goes
        Signal carrier; // on, and the running combination of the values
        int meet_sum = 0, meet_max = 0, meet_min = 0;
        for (int side = 0; side < 4; ++side) {
            const size_t slot = c * 4 + static_cast<size_t>(side);
            if (arrival_[slot] < 0 || !data_port(cell, side)) continue;
            const Pulse& p = arrivals_[static_cast<size_t>(arrival_[slot])];
            const int h = cell.mount;
            const Signal& v = p.signal;
            const int x = v.value;
            const auto put = [&](int64_t result) { emit(c, h, v.with(floor_mod(result, kDigits))); };
            r.has_input = true;
            r.last_input = v;
            if (cell.op != Op::Empty) r.active_tick = tick_;
            switch (cell.op) {
            case Op::Empty: emit(c, p.heading, v); break;
            case Op::Source: break;
            case Op::Turn:
                turned = true;
                turn_signal = v;
                break;
            case Op::Fork:
                emit(c, h, v);
                emit(c, branch_heading(cell, r), v);
                break;
            case Op::Add: put(x + r.param); break;
            case Op::Mult: put(x * r.param); break;
            case Op::Mod: put(x % r.param); break;
            case Op::Paint: emit(c, h, Signal(x, given_color(cell.op, r), r.fill == KeepTrig ? v.trig : r.fill == MakePlay)); break;
            // The other painters and BEAT change only their own part of a pulse.
            case Op::Cycle:
                emit(c, h, Signal(x, given_color(cell.op, r, r.counter), v.trig));
                r.counter = (r.counter + 1) % r.param;
                break;
            case Op::Splash:
                r.counter = static_cast<int32_t>(random_below(static_cast<uint32_t>(r.param)));
                emit(c, h, Signal(x, given_color(cell.op, r, r.counter), v.trig));
                break;
            case Op::Sort: emit(c, static_cast<int>(v.color) == r.param ? branch_heading(cell, r) : h, v); break;
            case Op::Beat: // HITS filled pulses spread evenly over STEPS, the first one always filled
                emit(c, h, Signal(x, v.color, r.counter * r.span % r.param < r.span));
                r.counter = (r.counter + 1) % r.param;
                break;
            case Op::Count: {
                const int32_t out = r.counter;
                r.counter = (r.counter + 1) % r.param;
                put(out);
                break;
            }
            case Op::Every:
                if (++r.hits % static_cast<uint64_t>(r.param) == 0) emit(c, h, v);
                break;
            case Op::Random: put(random_below(static_cast<uint32_t>(r.param))); break;
            case Op::Drunk: {
                // One step of -N..N, reflected at the span's ends; the walk
                // rides on the incoming value.
                const int64_t step = static_cast<int64_t>(random_below(static_cast<uint32_t>(2 * r.param + 1))) - r.param;
                r.counter = drunk_fold(static_cast<int64_t>(r.counter) + step, r.span);
                put(x + r.counter);
                break;
            }
            case Op::Note: break; // play_cell
            case Op::Control:
                emit(c, h, v); // its knobs moved in step 3
                break;
            case Op::Gate: emit(c, x >= r.param ? h : branch_heading(cell, r), v); break;
            case Op::Switch: emit(c, r.param ? branch_heading(cell, r) : h, v); break;
            case Op::Meet:
                if (!met || side == opposite(h)) carrier = v;
                ++met;
                meet_sum += x;
                meet_max = met > 1 ? std::max(meet_max, x) : x;
                meet_min = met > 1 ? std::min(meet_min, x) : x;
                break;
            case Op::Chance:
                if (random_below(kTop) < static_cast<uint32_t>(r.param)) // Z always passes
                    emit(c, h, v);
                break;
            case Op::Delay: {
                // Due r.param ticks later, and never on the same tick as the
                // previous held pulse. With one arrival per tick this keeps at
                // most 35 pulses held.
                uint64_t due = tick_ + static_cast<uint64_t>(r.param);
                if (r.held_count > 0) {
                    const auto& last = r.held[(r.held_first + r.held_count - 1) % r.held.size()];
                    due = std::max(due, last.due + 1);
                }
                if (r.held_count < r.held.size()) {
                    r.held[(r.held_first + r.held_count) % r.held.size()] = {due, v};
                    ++r.held_count;
                } else {
                    ++result.dropped_pulses;
                }
                break;
            }
            }
        }
        if (turned) emit(c, cell.mount, turn_signal);
        if (met >= (r.option ? 2 : 1)) {
            const int out = r.param == MeetMax ? meet_max : r.param == MeetMin ? meet_min
                            : r.param == MeetDiff ? meet_max - meet_min : meet_sum % kDigits;
            emit(c, cell.mount, carrier.with(out));
        }
    }
    for (size_t c = 0; c < world_.cells.size(); ++c) {
        const Cell& cell = world_.cells[c];
        Runtime& r = rt_[c];
        if (cell.op == Op::Source && tick_ % static_cast<uint64_t>(r.param) == 0) {
            r.active_tick = tick_;
            emit(c, cell.mount, r.emit);
        }
    }

    // Keep at most kMaxPulses by row-major cell then heading.
    std::sort(out_.begin(), out_.end(), [width](const Pulse& a, const Pulse& b) {
        const int ka = (a.y * width + a.x) * 4 + a.heading, kb = (b.y * width + b.x) * 4 + b.heading;
        return ka < kb;
    });
    if (out_.size() > kMaxPulses) {
        result.dropped_pulses += static_cast<uint32_t>(out_.size() - kMaxPulses);
        out_.resize(kMaxPulses);
    }

    // 6. Publish and advance.
    pulses_.swap(out_);
    ++tick_;
    return result;
}

Color given_color(Op op, const Settings& s, int counter) {
    if (op == Op::Paint) return static_cast<Color>(s.param);
    if (op == Op::Source) return s.emit.color;
    return static_cast<Color>((static_cast<int>(s.emit.color) + counter) % kColorCount);
}

uint64_t trace_hash(uint64_t h, const TickResult& r) {
    auto mix = [&h](uint64_t v) {
        for (int i = 0; i < 8; ++i) {
            h ^= (v >> (i * 8)) & 0xff;
            h *= 0x100000001b3ull;
        }
    };
    mix(r.tick);
    for (const Note& n : r.notes)
        mix(static_cast<uint64_t>(n.channel) << 8 | n.pitch | static_cast<uint64_t>(n.timbre + 1) << 16 |
            static_cast<uint64_t>(n.morph + 1) << 24 | static_cast<uint64_t>(n.harmo + 1) << 32 |
            static_cast<uint64_t>(n.decay + 1) << 40 | static_cast<uint64_t>(n.filter + 1) << 48);
    mix(static_cast<uint64_t>(r.dropped_pulses) << 32 | r.dropped_notes);
    return h;
}

} // namespace spore
