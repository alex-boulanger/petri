#include "sim.hpp"

#include <algorithm>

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
    {'O', "OUTPUT", true, false, 1, 16, 1},
    {'=', "GATE", true, true, 0, 128, 4},
    {'?', "CHANCE", true, true, 0, 100, 50},
    {'~', "DELAY", true, true, 1, 16, 2},
};

const int kMajor[] = {0, 2, 4, 5, 7, 9, 11};
const int kMinor[] = {0, 2, 3, 5, 7, 8, 10};
const int kMajorPenta[] = {0, 2, 4, 7, 9};
const int kMinorPenta[] = {0, 3, 5, 7, 10};

const int kDx[4] = {0, 1, 0, -1};
const int kDy[4] = {-1, 0, 1, 0};

int64_t floor_div(int64_t x, int64_t n) { return (x - floor_mod(x, n)) / n; }
} // namespace

const OpInfo& info(Op op) { return kInfo[static_cast<int>(op)]; }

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
    return i.min + floor_mod(static_cast<int64_t>(v) - i.min, i.max - i.min + 1);
}

int pitch(int32_t degree, int root, Scale scale, int octave) {
    const int* steps = kMinor;
    int len = 7;
    switch (scale) {
    case Scale::Major: steps = kMajor; break;
    case Scale::Minor: steps = kMinor; break;
    case Scale::MajorPenta: steps = kMajorPenta; len = 5; break;
    case Scale::MinorPenta: steps = kMinorPenta; len = 5; break;
    }
    const int64_t d = floor_mod(static_cast<int64_t>(degree) + len, 3 * len) - len;
    return 12 * (octave + 1) + root + 12 * static_cast<int>(floor_div(d, len)) + steps[floor_mod(d, len)];
}

Cell make_cell(Op op) {
    Cell c;
    c.op = op;
    c.param = info(op).def;
    return c;
}

bool data_port(const Cell& c, int from) {
    switch (c.op) {
    case Op::Empty:
    case Op::Output: return true;
    case Op::Turn: return from != c.mount;
    default: return from == opposite(c.mount);
    }
}

int branch_heading(const Cell& c) {
    const bool left = c.op == Op::Fork ? c.param != 0 : c.option != 0;
    return left ? left_of(c.mount) : right_of(c.mount);
}

bool value_port(const Cell& c, int from) {
    if (!info(c.op).modulatable) return false;
    if (c.op == Op::Gate) return from == opposite(branch_heading(c));
    return from == left_of(c.mount) || from == right_of(c.mount);
}

void World::set(int x, int y, Op op, int mount, int param, int octave, int option) {
    Cell c = make_cell(op);
    c.mount = static_cast<uint8_t>(mount & 3);
    if (param != INT32_MIN) c.param = param;
    c.octave = static_cast<uint8_t>(octave);
    c.option = static_cast<uint8_t>(option & 1);
    at(x, y) = c;
}

Sim::Sim(World w) : world_(std::move(w)) {
    if (world_.seed == 0) world_.seed = 1;
    rt_.resize(world_.cells.size());
    reset();
}

void Sim::reset_runtime(int x, int y) {
    Runtime& r = rt_[static_cast<size_t>(y * world_.width + x)];
    r = Runtime{};
    r.param = world_.at(x, y).param;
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
        if (c.op == Op::Empty || c.op == Op::Output) return false; // OUTPUT has no direction
        c.mount = static_cast<uint8_t>((c.mount + 1) & 3);
        return true;
    case Edit::Option:
        if (c.op != Op::Output && c.op != Op::Gate) return false;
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
        if (c.op != Op::Output) return false;
        c.octave = static_cast<uint8_t>(std::min(6, std::max(2, c.octave + e.value)));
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
        injections->push_back({e.x, e.y, static_cast<uint8_t>(e.value & 3), 0});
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

TickResult Sim::step() {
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
            rt_[c].param = control_map(cell.op, arrivals_[static_cast<size_t>(arrival_[slot])].value);
            if (cell.op == Op::Count) rt_[c].counter %= rt_[c].param;
            rt_[c].control_tick = tick_;
        }
    }

    // 4. Data: from behind the mounting; TURN from any side but its front;
    //    OUTPUT and empty cells from every side. Other arrivals are dropped.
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
    std::vector<Note> requests;
    for (size_t c = 0; c < world_.cells.size(); ++c) {
        const Cell& cell = world_.cells[c];
        Runtime& r = rt_[c];
        bool turned = false;
        int16_t turn_value = 0;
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
            case Op::Output:
                r.note = static_cast<uint8_t>(pitch(v, world_.root, world_.scale, cell.octave));
                requests.push_back({static_cast<uint8_t>(r.param - 1), r.note});
                if (cell.option == 0) emit(c, p.heading, v);
                break;
            case Op::Gate: emit(c, v >= r.param ? h : branch_heading(cell), v); break;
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
    }
    for (size_t c = 0; c < world_.cells.size(); ++c) {
        const Cell& cell = world_.cells[c];
        Runtime& r = rt_[c];
        if (cell.op == Op::Source && tick_ % static_cast<uint64_t>(r.param) == 0) {
            r.active_tick = tick_;
            emit(c, cell.mount, 0);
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

    // MIDI: first request per channel/pitch wins, then cap Note Ons.
    for (const Note& n : requests) {
        const bool dup = std::any_of(result.notes.begin(), result.notes.end(), [&](const Note& o) {
            return o.channel == n.channel && o.pitch == n.pitch;
        });
        if (dup) continue;
        if (result.notes.size() >= kMaxNotesPerTick) ++result.dropped_notes;
        else result.notes.push_back(n);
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
