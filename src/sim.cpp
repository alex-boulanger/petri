#include "sim.hpp"

#include <algorithm>
#include <cmath>

namespace spore {

namespace {
const OpInfo kInfo[kOpCount] = {
    {'.', "EMPTY", false, false, 0, 0, 0},
    {'S', "SOURCE", true, true, 1, 64, 4},
    {'>', "TURN", false, false, 0, 0, 0},
    {'Y', "FORK", true, false, 0, 1, 0},
    {'+', "ADD", true, true, -127, 127, 1},
    {'*', "MULT", true, true, -16, 16, 2},
    {'%', "MOD", true, true, 1, 128, 7},
    {'#', "COUNT", true, true, 1, 128, 128},
    {'/', "EVERY", true, true, 1, 64, 4},
    {'R', "RANDOM", true, true, 1, 128, 4},
    {'O', "NOTE", true, false, 1, 16, 1},
    {'=', "GATE", true, true, 0, 128, 4},
    {'?', "CHANCE", true, true, 0, 100, 50},
    {'~', "DELAY", true, true, 1, 16, 2},
    {'f', "CONTROL", true, false, 0, kControlCount - 1, DelayFeedback},
    {'h', "CHORD", true, false, 1, 16, 1},
    {'&', "MEET", true, false, 0, kMeetModeCount - 1, MeetSum},
    {'j', "SWITCH", true, true, 0, 1, 0},
    {'w', "DRUNK", true, true, 1, 8, 2},
};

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

int wrapped_degree(int32_t degree, int count) {
    return floor_mod(static_cast<int64_t>(degree) + count, 3 * count) - count;
}
} // namespace

const OpInfo& info(Op op) { return kInfo[static_cast<int>(op)]; }

const char* meet_mode_name(int mode) {
    static const char* names[] = {"SUM", "MAX", "MIN", "DIFF"};
    return mode >= 0 && mode < kMeetModeCount ? names[mode] : "?";
}

const char* part_name(Part part) {
    static const char* names[] = {"TONE", "PLUCK", "DRONE", "PERCUSSION"};
    return names[part];
}

const char* control_name(int target) {
    static const char* fx[] = {"DELAY TIME",   "DELAY FEEDBACK", "DELAY TONE", "DELAY LEVEL",
                               "REVERB DECAY", "REVERB TONE",    "REVERB LEVEL"};
    static const char* part[] = {"LEVEL", "PAN", "FILTER", "DELAY SEND", "REVERB SEND"};
    return target < kFxTargetCount ? fx[target] : part[(target - kFxTargetCount) % kPartControlCount];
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
    case 2: case 4: return Drone;
    case 3: return Pluck;
    case 10: return Percussion;
    default: return Tone;
    }
}

bool PartSettings::operator==(const PartSettings& other) const {
    return preset == other.preset && brightness == other.brightness && decay == other.decay &&
           level == other.level && mute == other.mute && delay == other.delay && reverb == other.reverb &&
           pan == other.pan && cutoff == other.cutoff;
}

SoundSettings::SoundSettings() {
    for (size_t i = 0; i < parts.size(); ++i) parts[i].pan = kPartPanDefaults[i];
}

const uint8_t& SoundSettings::control(int target) const {
    constexpr uint8_t PartSettings::* fields[] = {&PartSettings::level, &PartSettings::pan, &PartSettings::cutoff,
                                                  &PartSettings::delay, &PartSettings::reverb};
    if (target < kFxTargetCount) return fx[target];
    return parts[control_part(target)].*fields[(target - kFxTargetCount) % kPartControlCount];
}

uint8_t& SoundSettings::control(int target) {
    return const_cast<uint8_t&>(static_cast<const SoundSettings&>(*this).control(target));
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

int16_t saturate(int64_t v) {
    return static_cast<int16_t>(std::min<int64_t>(32767, std::max<int64_t>(-32768, v)));
}

int32_t control_map(Op op, int32_t v) {
    const OpInfo& i = info(op);
    if (op == Op::Source && v == 0) return i.min;
    return i.min + floor_mod(static_cast<int64_t>(v) - i.min, i.max - i.min + 1);
}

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
    return 12 * (octave + 1) + root + steps.semitones(wrapped_degree(degree, steps.count));
}

const char* voicing_name(ChordVoicing voicing) {
    return voicing == ChordVoicing::Open ? "OPEN" : "TRIAD";
}

std::array<uint8_t, 3> chord_pitches(int32_t degree, int root, Scale scale, int octave, ChordVoicing voicing) {
    const ScaleSteps steps = scale_steps(scale);
    const int d = wrapped_degree(degree, steps.count);
    const bool open = voicing == ChordVoicing::Open;
    int base = 12 * (octave + 1) + root;
    const int top = steps.semitones(d + (open ? steps.count + 2 : 4));
    if (base + top > 127) base -= 12;
    return {static_cast<uint8_t>(base + steps.semitones(d)),
            static_cast<uint8_t>(base + steps.semitones(d + (open ? 4 : 2))),
            static_cast<uint8_t>(base + top)};
}

Cell make_cell(Op op) {
    Cell c;
    c.op = op;
    c.param = info(op).def;
    if (op == Op::Chord) c.length = 4;
    return c;
}

bool data_port(const Cell& c, int from) {
    switch (c.op) {
    case Op::Empty:
    case Op::Chord:
    case Op::Note: return true;
    case Op::Turn:
    case Op::Meet: return from != c.mount;
    default: return from == opposite(c.mount);
    }
}

int branch_heading(const Cell& c) {
    const bool left = c.op == Op::Fork ? c.param != 0 : c.option != 0;
    return left ? left_of(c.mount) : right_of(c.mount);
}

bool value_port(const Cell& c, int from) {
    if (!info(c.op).modulatable) return false;
    if (c.op == Op::Gate || c.op == Op::Switch) return from == opposite(branch_heading(c));
    return from == left_of(c.mount) || from == right_of(c.mount);
}

void World::set(int x, int y, Op op, int mount, int param, int octave, int option) {
    Cell c = make_cell(op);
    c.mount = static_cast<uint8_t>(mount & 3);
    if (param != INT32_MIN) c.param = param;
    if (plays_notes(op)) {
        const Part part = legacy_part(c.param);
        if (part < part_count(op)) c.part = part;
    }
    c.octave = static_cast<uint8_t>(octave);
    c.option = static_cast<uint8_t>(option & 1);
    at(x, y) = c;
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
    r.param = c.param;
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

bool Sim::apply(const Edit& e, std::vector<Pulse>* injections) {
    if (!world_.in(e.x, e.y)) return false;
    Cell& c = world_.at(e.x, e.y);
    Runtime& r = rt_[static_cast<size_t>(e.y * world_.width + e.x)];
    const OpInfo& i = info(c.op);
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
    case Edit::Option:
        if (!plays_notes(c.op) && c.op != Op::Gate && c.op != Op::Switch && c.op != Op::Meet) return false;
        c.option ^= 1;
        return true;
    case Edit::Param: {
        if (!i.has_param) return false;
        const int64_t v = static_cast<int64_t>(r.param) + e.value;
        r.param = static_cast<int32_t>(std::min<int64_t>(i.max, std::max<int64_t>(i.min, v)));
        c.param = r.param;
        if (c.op == Op::Count) r.counter %= r.param;
        return true;
    }
    case Edit::Octave:
        if (!plays_notes(c.op)) return false;
        c.octave = static_cast<uint8_t>(std::min(6, std::max(2, c.octave + e.value)));
        return true;
    case Edit::NotePart:
        if (!plays_notes(c.op)) return false;
        c.part = static_cast<Part>(floor_mod(static_cast<int64_t>(c.part) + e.value, part_count(c.op)));
        return true;
    case Edit::NoteLength: {
        if (!plays_notes(c.op)) return false;
        const auto index = std::find(kNoteLengths.begin(), kNoteLengths.end(), c.length) - kNoteLengths.begin();
        c.length = kNoteLengths[static_cast<size_t>(floor_mod(index + e.value, kNoteLengths.size()))];
        return true;
    }
    case Edit::Voicing:
        if (c.op != Op::Chord) return false;
        c.voicing = static_cast<ChordVoicing>(floor_mod(static_cast<int64_t>(c.voicing) + e.value, kChordVoicingCount));
        return true;
    case Edit::ControlDestination: {
        if (c.op != Op::Control) return false;
        c.param = control_group_first(floor_mod(static_cast<int64_t>(control_group(c.param)) + e.value, kControlGroupCount));
        r.param = c.param;
        return true;
    }
    case Edit::ControlParameter: {
        if (c.op != Op::Control) return false;
        const int group = control_group(c.param);
        const int first = control_group_first(group);
        c.param = first + floor_mod(static_cast<int64_t>(c.param) - first + e.value, control_group_size(group));
        r.param = c.param;
        return true;
    }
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
    case Edit::Emit:
        if (c.op != Op::Source) return false;
        c.emit = static_cast<int16_t>(std::clamp<int64_t>(static_cast<int64_t>(c.emit) + e.value, kEmitMin, kEmitMax));
        return true;
    case Edit::Span:
        if (c.op != Op::Drunk) return false;
        c.span = static_cast<uint8_t>(std::clamp<int64_t>(static_cast<int64_t>(c.span) + e.value, kSpanMin, kSpanMax));
        r.counter = std::min<int32_t>(r.counter, c.span - 1);
        return true;
    case Edit::Nudge:
        if (!i.modulatable || !nudgeable(c.op)) return false;
        c.nudge ^= 1;
        return true;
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
        arrivals_.push_back({static_cast<int16_t>(nx), static_cast<int16_t>(ny), p.heading, p.value});
    };
    for (const Pulse& p : pulses_) arrive(p, false);
    for (const Pulse& p : injections) arrive(p, true);

    // 3. Value inputs: the perpendicular sides of modulatable operators (GATE
    //    only opposite its branch). N/E/S/W order makes the last simultaneous
    //    value arrival win.
    for (size_t c = 0; c < world_.cells.size(); ++c) {
        const Cell& cell = world_.cells[c];
        if (!info(cell.op).modulatable) continue;
        for (int side = 0; side < 4; ++side) {
            const size_t slot = c * 4 + static_cast<size_t>(side);
            if (arrival_[slot] < 0 || !value_port(cell, side)) continue;
            // SWITCH toggles whatever the value; every other operator takes it.
            // NUDGE adds to the live value; SET replaces it.
            const int16_t v = arrivals_[static_cast<size_t>(arrival_[slot])].value;
            if (cell.op == Op::Switch) rt_[c].param ^= 1;
            else if (cell.nudge) rt_[c].param = nudge_map(cell.op, rt_[c].param, v);
            else rt_[c].param = control_map(cell.op, v);
            if (cell.op == Op::Count) rt_[c].counter %= rt_[c].param;
            rt_[c].control_tick = tick_;
        }
    }

    // 4. Data: from behind the mounting; TURN from any side but its front;
    //    NOTE, CHORD and empty cells from every side. Other arrivals are dropped.
    //    Outgoing headings stay unique per cell: TURN keeps only its last data
    //    arrival in N/E/S/W order, and every other cell emits once per heading.
    out_.clear();
    auto emit = [&](size_t c, int heading, int32_t value) {
        out_.push_back({static_cast<int16_t>(c % static_cast<size_t>(width)),
                        static_cast<int16_t>(c / static_cast<size_t>(width)),
                        static_cast<uint8_t>(heading), static_cast<int16_t>(value)});
    };
    // DELAY releases before accepting, so a full 16-tick delay fits 16 slots.
    for (size_t c = 0; c < world_.cells.size(); ++c) {
        Runtime& r = rt_[c];
        if (world_.cells[c].op != Op::Delay || r.held_count == 0 || r.held[r.held_first].due > tick_) continue;
        r.active_tick = tick_;
        emit(c, world_.cells[c].mount, r.held[r.held_first].value);
        r.held_first = static_cast<uint8_t>((r.held_first + 1) % r.held.size());
        --r.held_count;
    }
    auto already_requested = [&](const Note& note) {
        for (const Note& other : result.notes) {
            if (internal_audio) {
                if (other.part == note.part && (note.part == Percussion ? other.drum == note.drum : other.pitch == note.pitch))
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
    for (size_t c = 0; c < world_.cells.size(); ++c) {
        const Cell& cell = world_.cells[c];
        Runtime& r = rt_[c];
        bool turned = false;
        int16_t turn_value = 0;
        int met = 0; // MEET: data arrivals this tick and their running combination
        int64_t meet_sum = 0;
        int16_t meet_max = 0, meet_min = 0;
        for (int side = 0; side < 4; ++side) {
            const size_t slot = c * 4 + static_cast<size_t>(side);
            if (arrival_[slot] < 0 || !data_port(cell, side)) continue;
            const Pulse& p = arrivals_[static_cast<size_t>(arrival_[slot])];
            const int h = cell.mount;
            const int16_t v = p.value;
            r.has_input = true;
            r.last_input = v;
            if (cell.op != Op::Empty) r.active_tick = tick_;
            switch (cell.op) {
            case Op::Empty: emit(c, p.heading, v); break;
            case Op::Source: break;
            case Op::Turn:
                turned = true;
                turn_value = v;
                break;
            case Op::Fork:
                emit(c, h, v);
                emit(c, branch_heading(cell), v);
                break;
            case Op::Add: emit(c, h, saturate(static_cast<int64_t>(v) + r.param)); break;
            case Op::Mult: emit(c, h, saturate(static_cast<int64_t>(v) * r.param)); break;
            case Op::Mod: emit(c, h, floor_mod(v, r.param)); break;
            case Op::Count: {
                const int32_t out = r.counter;
                r.counter = (r.counter + 1) % r.param;
                emit(c, h, out);
                break;
            }
            case Op::Every:
                if (++r.hits % static_cast<uint64_t>(r.param) == 0) emit(c, h, v);
                break;
            case Op::Random: emit(c, h, static_cast<int32_t>(random_below(static_cast<uint32_t>(r.param)))); break;
            case Op::Drunk: {
                // One step of -N..N, reflected at the span's ends; the walk
                // rides on the incoming value.
                const int64_t step = static_cast<int64_t>(random_below(static_cast<uint32_t>(2 * r.param + 1))) - r.param;
                r.counter = drunk_fold(static_cast<int64_t>(r.counter) + step, cell.span);
                emit(c, h, saturate(static_cast<int64_t>(v) + r.counter));
                break;
            }
            case Op::Note:
                r.note = static_cast<uint8_t>(pitch(v, world_.root, world_.scale, cell.octave));
                request_note({static_cast<uint8_t>(cell.param - 1), r.note, cell.part, cell.length,
                              static_cast<uint8_t>(floor_mod(v, 3))});
                if (cell.option == 0) emit(c, p.heading, v);
                break;
            case Op::Chord: {
                const auto pitches = chord_pitches(v, world_.root, world_.scale, cell.octave, cell.voicing);
                r.note = pitches.front();
                std::array<Note, 3> new_notes{};
                size_t count = 0;
                for (uint8_t key : pitches) {
                    const Note note{static_cast<uint8_t>(cell.param - 1), key, cell.part, cell.length, 0};
                    if (!already_requested(note)) new_notes[count++] = note;
                }
                if (result.notes.size() + count > kMaxNotesPerTick) result.dropped_notes += static_cast<uint32_t>(count);
                else result.notes.insert(result.notes.end(), new_notes.begin(), new_notes.begin() + count);
                if (cell.option == 0) emit(c, p.heading, v);
                break;
            }
            case Op::Control:
                result.controls[static_cast<size_t>(cell.param)] = std::clamp<int16_t>(v, 0, 100);
                r.control_tick = tick_;
                emit(c, h, v);
                break;
            case Op::Gate: emit(c, v >= r.param ? h : branch_heading(cell), v); break;
            case Op::Switch: emit(c, r.param ? branch_heading(cell) : h, v); break;
            case Op::Meet:
                meet_sum += v;
                meet_max = met ? std::max(meet_max, v) : v;
                meet_min = met ? std::min(meet_min, v) : v;
                ++met;
                break;
            case Op::Chance:
                if (random_below(100) < static_cast<uint32_t>(r.param)) emit(c, h, v);
                break;
            case Op::Delay: {
                // Due r.param ticks later, and never on the same tick as the
                // previous held pulse. With one arrival per tick this keeps at
                // most 16 pulses held.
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
        if (turned) emit(c, cell.mount, turn_value);
        if (met >= (cell.option ? 2 : 1)) {
            switch (r.param) {
            case MeetMax: emit(c, cell.mount, meet_max); break;
            case MeetMin: emit(c, cell.mount, meet_min); break;
            case MeetDiff: emit(c, cell.mount, saturate(static_cast<int64_t>(meet_max) - meet_min)); break;
            default: emit(c, cell.mount, saturate(meet_sum)); break;
            }
        }
    }
    for (size_t c = 0; c < world_.cells.size(); ++c) {
        const Cell& cell = world_.cells[c];
        Runtime& r = rt_[c];
        if (cell.op == Op::Source && tick_ % static_cast<uint64_t>(r.param) == 0) {
            r.active_tick = tick_;
            emit(c, cell.mount, cell.emit);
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

uint64_t trace_hash(uint64_t h, const TickResult& r) {
    auto mix = [&h](uint64_t v) {
        for (int i = 0; i < 8; ++i) {
            h ^= (v >> (i * 8)) & 0xff;
            h *= 0x100000001b3ull;
        }
    };
    mix(r.tick);
    for (const Note& n : r.notes) mix(static_cast<uint64_t>(n.channel) << 8 | n.pitch);
    mix(static_cast<uint64_t>(r.dropped_pulses) << 32 | r.dropped_notes);
    return h;
}

} // namespace spore
