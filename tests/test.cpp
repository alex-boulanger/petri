// Spore engine, scheduler and timing tests (PRD §7). Runs on host and Brick;
// golden trace hashes must match on both.

#include "machines.hpp"
#include "midi_out.hpp"
#include "player.hpp"
#include "sim.hpp"
#include "world_io.hpp"

#include <algorithm>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

using namespace spore;

static int failures = 0, checks = 0;
#define CHECK(c)                                                                                   \
    do {                                                                                           \
        ++checks;                                                                                  \
        if (!(c)) {                                                                                \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                               \
            ++failures;                                                                            \
        }                                                                                          \
    } while (0)
#define EQ(a, b)                                                                                   \
    do {                                                                                           \
        ++checks;                                                                                  \
        const long long va = static_cast<long long>(a), vb = static_cast<long long>(b);            \
        if (va != vb) {                                                                            \
            std::printf("FAIL %s:%d: %s == %s (%lld vs %lld)\n", __FILE__, __LINE__, #a, #b, va, vb); \
            ++failures;                                                                            \
        }                                                                                          \
    } while (0)

namespace {

const Machine& machine(const char* name) {
    static const auto all = machines();
    return *find_machine(all, name);
}

Edit inject(int x, int y, int dir) {
    Edit e{Edit::Inject};
    e.x = static_cast<int16_t>(x);
    e.y = static_cast<int16_t>(y);
    e.value = dir;
    return e;
}

Edit at(Edit::Kind k, int x, int y, int value = 0) {
    Edit e{k};
    e.x = static_cast<int16_t>(x);
    e.y = static_cast<int16_t>(y);
    e.value = value;
    return e;
}

// Tick -> notes for every tick that produced notes.
struct NoteAt {
    uint64_t tick;
    Note note;
};
std::vector<NoteAt> run(Sim& sim, int ticks) {
    std::vector<NoteAt> out;
    for (int i = 0; i < ticks; ++i) {
        const TickResult r = sim.step();
        for (const Note& n : r.notes) out.push_back({r.tick, n});
    }
    return out;
}

bool pulse_at(const Sim& sim, int x, int y, int heading = -1) {
    return std::any_of(sim.pulses().begin(), sim.pulses().end(), [&](const Pulse& p) {
        return p.x == x && p.y == y && (heading < 0 || p.heading == heading);
    });
}

void test_math() {
    EQ(floor_mod(-1, 7), 6);
    EQ(floor_mod(-7, 7), 0);
    EQ(floor_mod(-8, 7), 6);
    EQ(floor_mod(15, 7), 1);
    EQ(saturate(40000), 32767);
    EQ(saturate(-40000), -32768);
    EQ(control_map(Op::Source, 0), 64); // zero wraps to max for positive-only ranges
    EQ(control_map(Op::Source, 1), 1);
    EQ(control_map(Op::Source, 65), 1);
    EQ(control_map(Op::Add, 5), 5);
    EQ(control_map(Op::Add, 200), -55);
    EQ(control_map(Op::Add, -128), 127);
    EQ(control_map(Op::Turn, -1), W);
    EQ(control_map(Op::Mod, 0), 128);
    EQ(control_map(Op::Random, 4), 4);
}

void test_pitch() {
    EQ(pitch(0, 0, Scale::Minor, 4), 60);
    EQ(pitch(-1, 0, Scale::Major, 4), 59); // C major degree -1 = B3
    EQ(pitch(7, 0, Scale::Major, 4), 72);
    EQ(pitch(13, 0, Scale::Major, 4), 83); // top of the three-octave window
    EQ(pitch(14, 0, Scale::Major, 4), 48); // wraps cyclically, never clamps
    EQ(pitch(-7, 0, Scale::Major, 4), 48);
    EQ(pitch(-8, 0, Scale::Major, 4), 83);
    EQ(pitch(32767, 0, Scale::Minor, 6) <= 127, 1);
    EQ(pitch(1, 0, Scale::MinorPenta, 4), 63);
    EQ(pitch(5, 0, Scale::MinorPenta, 4), 72);
    EQ(pitch(-1, 0, Scale::MinorPenta, 4), 58);
    EQ(pitch(2, 0, Scale::MajorPenta, 4), 64);
    EQ(pitch(0, 11, Scale::Minor, 2), 47); // B2
}

void test_pulse_machine() {
    Sim sim(machine("pulse").world);
    const auto notes = run(sim, 16);
    EQ(notes.size(), 3u);
    EQ(notes[0].tick, 4);
    EQ(notes[1].tick, 8);
    EQ(notes[2].tick, 12);
    EQ(notes[0].note.pitch, 60);
    EQ(notes[0].note.channel, 0);
}

void test_melody_machine() {
    Sim sim(machine("melody").world);
    const auto notes = run(sim, 6 + 2 * 14);
    const int expected[] = {60, 62, 63, 65, 67, 68, 70, 60, 62, 63, 65, 67, 68, 70};
    EQ(notes.size(), 14u);
    EQ(notes[0].tick, 6);
    for (int i = 0; i < 14 && i < static_cast<int>(notes.size()); ++i) EQ(notes[i].note.pitch, expected[i]);

    // Negative degrees: ADD -3 after MOD 7 gives degrees -3..3.
    World w = machine("melody").world;
    w.set(6, 3, Op::Add, E, -3);
    Sim neg(w);
    const auto n2 = run(neg, 6 + 2 * 7);
    const int expected_neg[] = {55, 56, 58, 60, 62, 63, 65};
    EQ(n2.size(), 7u);
    for (int i = 0; i < 7 && i < static_cast<int>(n2.size()); ++i) EQ(n2[i].note.pitch, expected_neg[i]);
}

void test_source_phase() {
    World w(4, 4);
    w.set(0, 0, Op::Source, S, 4);
    Sim sim(w);
    std::vector<uint64_t> emits;
    auto step = [&] {
        const uint64_t t = sim.tick();
        sim.step();
        if (pulse_at(sim, 0, 0)) emits.push_back(t);
    };
    for (int i = 0; i < 5; ++i) step();
    CHECK(sim.apply_now(at(Edit::Param, 0, 0, -1))); // period 4 -> 3 at tick 5
    for (int i = 0; i < 8; ++i) step();
    // Global phase: tick % period, not time since the change.
    CHECK((emits == std::vector<uint64_t>{0, 4, 6, 9, 12}));
    EQ(sim.world().at(0, 0).param, 3);

    // A value-0 pulse from either side of SOURCE sets period 64.
    World c(4, 4);
    c.set(1, 1, Op::Source, E, 4);
    c.set(1, 0, Op::Source, S, 64);
    Sim mod(c);
    std::vector<uint64_t> a;
    for (int i = 0; i < 70; ++i) {
        const uint64_t t = mod.tick();
        mod.step();
        if (pulse_at(mod, 1, 1, E)) a.push_back(t);
    }
    CHECK((a == std::vector<uint64_t>{0, 64}));
    EQ(mod.runtime(1, 1).param, 64);
    EQ(mod.world().at(1, 1).param, 4); // modulation never changes authored value
    EQ(mod.runtime(1, 1).control_tick, 65); // source fires again at tick 64
}

void test_every() {
    World w(4, 1);
    w.set(0, 0, Op::Source, E, 1);
    w.set(1, 0, Op::Every, E, 4);
    w.set(2, 0, Op::Output, E, 1);
    Sim sim(w);
    auto ticks = [](const std::vector<NoteAt>& v) {
        std::vector<uint64_t> t;
        for (const auto& n : v) t.push_back(n.tick);
        return t;
    };
    CHECK((ticks(run(sim, 20)) == std::vector<uint64_t>{5, 9, 13, 17}));

    Sim change(w);
    auto before = ticks(run(change, 7)); // hits 1..6
    EQ(change.runtime(1, 0).hits, 6);
    CHECK(change.apply_now(at(Edit::Param, 1, 0, -1))); // N 4 -> 3, count retained
    auto after = ticks(run(change, 10));
    CHECK((before == std::vector<uint64_t>{5}));
    CHECK((after == std::vector<uint64_t>{10, 13, 16}));
}

void test_ports_and_simultaneous_control() {
    World w(4, 4);
    w.set(0, 1, Op::Source, E, 64); // data into ADD's W side
    w.set(1, 0, Op::Source, S, 64); // value into ADD's N side
    w.set(1, 2, Op::Source, N, 64); // value into ADD's S side
    w.set(1, 1, Op::Add, E, 1);
    w.set(2, 1, Op::Output, E, 1);
    Sim sim(w);
    auto notes = run(sim, 4);
    // Both side arrivals set the value before same-tick data.
    EQ(notes.size(), 1u);
    if (!notes.empty()) EQ(notes[0].note.pitch, 60);
    EQ(sim.runtime(1, 1).param, 0);
    EQ(sim.runtime(1, 1).control_tick, 1);

    // Rotating moves all ports: N is now data, W is a value input.
    w.at(1, 1).mount = S;
    Sim rot(w);
    rot.step();
    rot.step();
    EQ(rot.runtime(1, 1).param, 0);
    CHECK(pulse_at(rot, 1, 1, S));
    CHECK(!pulse_at(rot, 1, 1, E));

    // A pulse entering through the output side is discarded.
    World front(3, 1);
    front.set(2, 0, Op::Source, W, 1);
    front.set(1, 0, Op::Add, E, 5);
    Sim blocked(front);
    blocked.step();
    blocked.step();
    CHECK(!pulse_at(blocked, 1, 0));

    // Simultaneous side values are applied N/E/S/W; the last side wins.
    World both(5, 5);
    both.set(0, 2, Op::Source, E, 64);
    both.set(2, 0, Op::Source, S, 64);
    both.set(2, 1, Op::Add, S, 2);
    both.set(2, 4, Op::Source, N, 64);
    both.set(2, 3, Op::Add, N, 3);
    both.set(2, 2, Op::Add, E, 1);
    both.set(3, 2, Op::Output, E, 1);
    Sim priority(both);
    const auto prioritized = run(priority, 4);
    EQ(priority.runtime(2, 2).param, 3);
    EQ(prioritized.size(), 1u);
    if (!prioritized.empty()) EQ(prioritized[0].note.pitch, 65);

    // TURN's input stays fixed by X while a side value changes its output.
    World turn(3, 3);
    turn.set(0, 1, Op::Source, E, 64);
    turn.set(1, 0, Op::Source, S, 64);
    turn.set(1, 1, Op::Turn, E, E);
    Sim routed(turn);
    routed.step();
    routed.step();
    EQ(routed.world().at(1, 1).mount, E);
    EQ(routed.runtime(1, 1).param, N);
    CHECK(pulse_at(routed, 1, 1, N));

    // X behaviour.
    World x(3, 1);
    x.set(0, 0, Op::Turn, E, N);
    x.set(1, 0, Op::Fork);
    x.set(2, 0, Op::Count);
    Sim e(x);
    CHECK(e.apply_now(at(Edit::Rotate, 0, 0)));
    EQ(e.world().at(0, 0).mount, S);
    EQ(e.world().at(0, 0).param, E);
    EQ(e.runtime(0, 0).param, E);
    CHECK(e.apply_now(at(Edit::Rotate, 1, 0)));
    EQ(e.world().at(1, 0).mount, S);
    EQ(e.world().at(1, 0).param, 0);
    CHECK(e.apply_now(at(Edit::Param, 1, 0, 1)));
    EQ(e.world().at(1, 0).param, 1);
    CHECK(e.apply_now(at(Edit::Rotate, 2, 0)));
    EQ(e.world().at(2, 0).mount, S);
    // TURN heading wraps on manual edit; other params clamp.
    CHECK(e.apply_now(at(Edit::Param, 0, 0, -2)));
    EQ(e.runtime(0, 0).param, W);
    CHECK(e.apply_now(at(Edit::Param, 2, 0, 1)));
    EQ(e.world().at(2, 0).param, 128);
}

void test_arithmetic_bounds() {
    World w(8, 2);
    w.set(0, 0, Op::Source, E, 64);
    w.set(1, 0, Op::Add, E, 127);
    w.set(2, 0, Op::Mult, E, 16);
    w.set(3, 0, Op::Mult, E, 16);
    w.set(4, 0, Op::Mult, E, 16);
    w.set(5, 0, Op::Add, E, 127);
    w.set(6, 0, Op::Output, E, 1);
    w.set(0, 1, Op::Source, E, 64);
    w.set(1, 1, Op::Add, E, 127);
    w.set(2, 1, Op::Mult, E, -16);
    w.set(3, 1, Op::Mult, E, 16);
    w.set(4, 1, Op::Mult, E, 16);
    w.set(5, 1, Op::Add, E, -127);
    w.set(6, 1, Op::Output, E, 1);
    Sim sim(w);
    run(sim, 8);
    EQ(sim.runtime(6, 0).last_input, 32767);
    EQ(sim.runtime(6, 1).last_input, -32768);
}

void test_prng() {
    World w(1, 1);
    w.seed = 1;
    Sim sim(w);
    const uint32_t golden[] = {270369u, 67634689u, 2647435461u, 307599695u, 2398689233u};
    for (uint32_t g : golden) EQ(sim.next_random(), g);
    int buckets[3] = {};
    for (int i = 0; i < 30000; ++i) {
        const uint32_t r = sim.random_below(3);
        CHECK(r < 3);
        if (r < 3) ++buckets[r];
    }
    for (int b : buckets) CHECK(b > 9000 && b < 11000);
    World zero(1, 1);
    zero.seed = 0; // invalid seed is replaced, never a stuck generator
    Sim z(zero);
    CHECK(z.next_random() != 0);
}

void test_count_wrap() {
    World w(3, 1);
    w.set(0, 0, Op::Source, E, 1);
    w.set(1, 0, Op::Count);
    Sim sim(w);
    for (int i = 0; i < 128; ++i) sim.step(); // 127 hits
    EQ(sim.runtime(1, 0).counter, 127);
    sim.step();
    EQ(sim.runtime(1, 0).counter, 0);
    bool saw = false;
    for (const Pulse& p : sim.pulses())
        if (p.x == 1 && p.y == 0) saw = p.value == 127;
    CHECK(saw);
    CHECK(sim.apply_now(at(Edit::Param, 1, 0, -120))); // limit 8
    for (int i = 0; i < 8; ++i) sim.step();
    EQ(sim.runtime(1, 0).counter, 0);
    EQ(sim.world().at(1, 0).param, 8);

    World mod(3, 4);
    mod.set(1, 0, Op::Source, S, 64);
    mod.set(1, 1, Op::Add, S, 8);
    mod.set(1, 2, Op::Count, E, 128);
    Sim controlled(mod);
    run(controlled, 3);
    EQ(controlled.runtime(1, 2).param, 8);
    EQ(controlled.world().at(1, 2).param, 128);
}

void test_collisions() {
    // Injection loses to an existing pulse on the same cell/arrival side.
    World w(4, 4);
    w.set(0, 0, Op::Source, E, 1);
    Sim sim(w);
    sim.step();
    CHECK(sim.queue(inject(0, 0, E)));
    CHECK(sim.queue(inject(0, 0, S))); // injected from an operator cell: not processed there
    TickResult r = sim.step();
    EQ(r.dropped_injections, 1);
    CHECK(pulse_at(sim, 0, 1, S));
    // Injection is rejected when not playing (paused edits).
    CHECK(!sim.apply_now(inject(1, 1, E)));

    // Overload: keep 256 outgoing pulses by row-major cell then heading.
    World big(32, 32);
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 32; ++x) big.set(x, y, Op::Source, E, 1);
    Sim over(big);
    r = over.step();
    EQ(over.pulses().size(), 256u);
    EQ(r.dropped_pulses, 1024 - 256);
    EQ(over.pulses().back().x, 31);
    EQ(over.pulses().back().y, 7);
}

void test_feedback_machine() {
    const Machine& m = machine("feedback");
    Sim sim(m.world);
    CHECK(sim.queue(inject(m.cx, m.cy, E)));
    const int laps = 120;
    const auto notes = run(sim, 2 + 18 * laps);
    EQ(notes.size(), static_cast<size_t>(laps));
    const int degrees[] = {60, 62, 63, 65, 67, 68, 70}; // C minor
    bool ok = notes.size() == static_cast<size_t>(laps);
    for (int k = 0; ok && k < laps; ++k)
        ok = notes[k].tick == static_cast<uint64_t>(2 + 18 * k) && notes[k].note.pitch == degrees[(k + 1) % 7];
    CHECK(ok);
    EQ(sim.pulses().size(), 1u);
}

void test_midi_dedup_and_cap() {
    World w(4, 12);
    for (int r = 0; r < 12; ++r) {
        w.set(0, r, Op::Source, E, 64);
        w.set(1, r, Op::Add, E, r < 2 ? 0 : r - 1); // rows 0 and 1: same pitch
        w.set(2, r, Op::Output, E, 1);
    }
    w.at(2, 11).param = 2; // different channel, same pitch as row 0/1 would be kept
    w.at(1, 11).param = 0;
    Sim sim(w);
    sim.step();
    sim.step();
    const TickResult r = sim.step();
    // 12 requests: row 1 duplicates row 0; row 11 is channel 2. 11 unique -> 8 kept, 3 dropped.
    EQ(r.notes.size(), kMaxNotesPerTick);
    EQ(r.dropped_notes, 3);
    EQ(r.notes[0].pitch, 60);
    EQ(r.notes[1].pitch, 62); // row 2 (degree 1): row 1 was deduplicated
}

void test_selfmod_machine() {
    Sim sim(machine("selfmod").world);
    std::set<int> pitches, headings;
    uint64_t first_control = UINT64_MAX, second_control = UINT64_MAX;
    for (int i = 0; i < 400; ++i) {
        const TickResult r = sim.step();
        for (const Note& n : r.notes) pitches.insert(n.pitch);
        const uint64_t c = sim.runtime(6, 6).control_tick;
        if (c != UINT64_MAX && first_control == UINT64_MAX) first_control = c;
        if (c != UINT64_MAX && c != first_control && second_control == UINT64_MAX) second_control = c;
        headings.insert(sim.runtime(6, 6).param);
        if (i == 4) EQ(r.notes.size(), 1u); // E route before any control arrives
    }
    EQ(first_control, 17); // 4th EVERY hit at tick 9, 8 cells to the control port
    EQ(second_control, 25);
    CHECK(pitches.count(60)); // E route
    CHECK(pitches.count(63)); // S route via ADD 2
    CHECK(headings.size() >= 3);
    EQ(sim.runtime(3, 5).hits, 199);
}

uint64_t replay_hash() {
    Sim sim(machine("selfmod").world);
    uint64_t h = 0xcbf29ce484222325ull;
    for (int t = 0; t < 5000; ++t) {
        if (t == 100) sim.queue(at(Edit::Param, 3, 4, 3)); // RANDOM 4 -> 7
        if (t == 900) sim.queue(at(Edit::Rotate, 6, 6));
        if (t == 1500) sim.queue(inject(5, 5, E));
        if (t == 2500) {
            Edit e = at(Edit::Move, 8, 6);
            e.x2 = 9;
            e.y2 = 7;
            sim.queue(e);
        }
        h = trace_hash(h, sim.step());
    }
    return h;
}

void test_determinism() {
    const uint64_t a = replay_hash(), b = replay_hash();
    CHECK(a == b);
    // Golden value: must match on host and Brick.
    std::printf("replay hash %016llx\n", static_cast<unsigned long long>(a));
    CHECK(a == 0x5552f0f4412096daull);
}

void test_panic_and_reset() {
    Sim sim(machine("melody").world);
    run(sim, 20);
    const uint64_t tick = sim.tick();
    const int32_t counter = sim.runtime(3, 3).counter;
    sim.panic();
    CHECK(sim.pulses().empty());
    EQ(sim.tick(), tick);
    EQ(sim.runtime(3, 3).counter, counter);
    sim.reset();
    EQ(sim.tick(), 0);
    EQ(sim.runtime(3, 3).counter, 0);
    EQ(sim.rng_state(), sim.world().seed);

    Sim sm(machine("selfmod").world);
    run(sm, 30);
    sm.reset();
    EQ(sm.runtime(6, 6).param, E);
}

void test_move_and_undo_semantics() {
    World w(4, 1);
    w.set(0, 0, Op::Count);
    Sim sim(w);
    Edit m = at(Edit::Move, 0, 0);
    m.x2 = 2;
    CHECK(sim.apply_now(m));
    CHECK(sim.world().at(2, 0).op == Op::Count);
    CHECK(sim.world().at(0, 0).op == Op::Empty);
    m.x = 2;
    m.x2 = 2; // onto itself: occupied, rejected (no overwrite)
    CHECK(!sim.apply_now(m));
    Edit r{Edit::Restore};
    r.x = 0;
    r.cell = make_cell(Op::Add);
    CHECK(sim.apply_now(r));
    CHECK(sim.world().at(0, 0).op == Op::Add);
    CHECK(!sim.apply_now(at(Edit::Place, 0, 0))); // place only on empty
}

// ---- MIDI scheduler ----

struct Msg {
    uint8_t s, d1, d2;
};
std::vector<Msg> msgs(const MockTransport& t) {
    std::vector<Msg> m;
    for (size_t i = 0; i + 2 < t.bytes.size(); i += 3) m.push_back({t.bytes[i], t.bytes[i + 1], t.bytes[i + 2]});
    return m;
}

void test_midi_out() {
    MockTransport t;
    MidiOut out(t);
    CHECK(!out.ready());
    out.service(0);
    auto m = msgs(t);
    EQ(m.size(), 32u); // CC123 + CC120 on all 16 channels before playback
    EQ(m[0].s, 0xB0);
    EQ(m[0].d1, 123);
    EQ(m[31].s, 0xBF);
    EQ(m[31].d1, 120);
    CHECK(out.ready());
    t.bytes.clear();

    CHECK(out.note_on(0, 60, 100));
    out.service(50);
    EQ(msgs(t).size(), 1u);
    out.service(100);
    m = msgs(t);
    EQ(m.size(), 2u);
    EQ(m[1].s, 0x80);
    EQ(m[1].d1, 60);
    t.bytes.clear();

    // Retrigger: Note Off before the new Note On.
    out.note_on(1, 64, 300);
    out.note_on(1, 64, 400);
    m = msgs(t);
    EQ(m.size(), 3u);
    EQ(m[1].s, 0x81);
    EQ(m[2].s, 0x91);
    EQ(out.active(), 1u);
    t.bytes.clear();

    out.panic();
    m = msgs(t);
    EQ(m.size(), 33u);
    EQ(m[0].s, 0x81);
    EQ(out.active(), 0u);
    t.bytes.clear();

    // Write failure stops output; reconnect sends cleanup again.
    t.fail_writes = true;
    CHECK(!out.note_on(0, 60, 500));
    CHECK(out.failed());
    CHECK(!out.ready());
    t.fail_writes = false;
    t.up = true;
    out.clear_failure();
    out.service(600);
    EQ(msgs(t).size(), 32u);
    CHECK(out.ready());
}

// Every Note On is followed by its Note Off; never two Ons without an Off.
bool balanced(const std::vector<Msg>& m) {
    std::set<int> active;
    for (const Msg& x : m) {
        const int key = (x.s & 15) << 8 | x.d1;
        if ((x.s & 0xF0) == 0x90 && x.d2) {
            if (active.count(key)) return false;
            active.insert(key);
        } else if ((x.s & 0xF0) == 0x80) {
            active.erase(key);
        }
    }
    return active.empty();
}

void test_player() {
    const int64_t ms = 1'000'000;
    {
        Sim sim(machine("pulse").world); // 120 BPM: 125 ms ticks
        MockTransport t;
        MidiOut out(t);
        Player p(sim, out);
        p.play(0);
        for (int64_t now = 0; now <= 1100 * ms; now += ms) p.update(now);
        p.pause();
        auto m = msgs(t);
        int ons = 0;
        for (const Msg& x : m) ons += (x.s & 0xF0) == 0x90;
        EQ(ons, 2); // ticks 4 and 8 (500 ms, 1000 ms)
        EQ(p.misses(), 0);
        CHECK(balanced(m));
        EQ(sim.tick(), 9);
    }
    {
        // One whole missed tick: simulated, Note Ons dropped, counted.
        Sim sim(machine("pulse").world);
        MockTransport t;
        MidiOut out(t);
        Player p(sim, out);
        p.play(0);
        p.update(0);
        p.update(300 * ms); // tick 1 (deadline 125) is a full tick late; tick 2 is fine
        EQ(p.misses(), 1);
        EQ(sim.tick(), 3);
        CHECK(p.playing());
        // Sustained lag pauses.
        for (int i = 2; i <= 6 && p.playing(); ++i) p.update((300 + 260 * (i - 1)) * ms);
        CHECK(!p.playing());
        CHECK(!p.fault().empty());
    }
    {
        // Clock jump (suspend): pause, never catch up or auto-resume.
        Sim sim(machine("pulse").world);
        MockTransport t;
        MidiOut out(t);
        Player p(sim, out);
        p.play(0);
        p.update(0);
        p.update(5000 * ms);
        CHECK(!p.playing());
        EQ(sim.tick(), 1);
    }
    {
        // Gate 200% on a note every tick: retriggers stay balanced.
        World w(3, 1);
        w.set(0, 0, Op::Source, E, 1);
        w.set(1, 0, Op::Output, E, 1);
        w.gate = 200;
        Sim sim(w);
        MockTransport t;
        MidiOut out(t);
        Player p(sim, out);
        p.play(0);
        for (int64_t now = 0; now <= 2000 * ms; now += ms) p.update(now);
        p.panic();
        CHECK(balanced(msgs(t)));
    }
    {
        // Pause applies queued edits immediately and discards injections.
        Sim sim(machine("pulse").world);
        MockTransport t;
        MidiOut out(t);
        Player p(sim, out);
        p.play(0);
        p.update(0);
        sim.queue(at(Edit::Erase, 5, 1));
        sim.queue(inject(8, 8, E));
        p.pause();
        CHECK(sim.world().at(5, 1).op == Op::Empty);
        const size_t pulses = sim.pulses().size();
        p.play(1000 * ms);
        p.update(1000 * ms);
        EQ(sim.pulses().size(), pulses); // source pulse moved; no injected pulse
    }
    {
        // Stop keeps a patch edit queued just before the next tick.
        Sim sim(machine("pulse").world);
        MockTransport t;
        MidiOut out(t);
        Player p(sim, out);
        sim.queue(at(Edit::Erase, 5, 1));
        sim.queue(inject(1, 1, E));
        p.reset();
        CHECK(sim.world().at(5, 1).op == Op::Empty);
        CHECK(sim.pulses().empty());
        EQ(sim.tick(), 0);
    }
}

} // namespace

void test_world_io() {
    // Round trip: every reference machine, plus edited settings and a seed.
    for (const Machine& m : machines()) {
        World w = m.world;
        std::string err;
        World back;
        CHECK(world_from_json(world_to_json(w), back, err));
        CHECK(world_to_json(back) == world_to_json(w));
        EQ(back.bpm, w.bpm);
        bool same = true;
        for (size_t i = 0; i < w.cells.size(); ++i)
            same = same && back.cells[i].op == w.cells[i].op && back.cells[i].mount == w.cells[i].mount &&
                   back.cells[i].param == w.cells[i].param && back.cells[i].octave == w.cells[i].octave;
        CHECK(same);
    }
    {
        std::string old = world_to_json(machine("melody").world);
        const size_t at = old.find("\"param\": 128");
        CHECK(at != std::string::npos);
        if (at != std::string::npos) old.replace(at, 12, "\"param\": 0");
        World migrated;
        std::string err;
        CHECK(world_from_json(old, migrated, err));
        EQ(migrated.at(3, 3).param, 128);
    }
    {
        World w;
        w.bpm = 97;
        w.gate = 130;
        w.root = 11;
        w.scale = Scale::MajorPenta;
        w.seed = 0xFFFFFFFFu;
        w.set(15, 11, Op::Output, W, 16, 6);
        w.set(0, 0, Op::Turn, S, N);
        World back;
        std::string err;
        CHECK(world_from_json(world_to_json(w), back, err));
        EQ(back.bpm, 97);
        EQ(back.gate, 130);
        EQ(back.root, 11);
        CHECK(back.scale == Scale::MajorPenta);
        EQ(back.seed, 0xFFFFFFFFu);
        EQ(back.at(15, 11).param, 16);
        EQ(back.at(15, 11).octave, 6);
        EQ(back.at(0, 0).mount, S);
        // A restored world replays exactly like the original.
        Sim a(w), b(back);
        uint64_t ha = 0, hb = 0;
        for (int i = 0; i < 200; ++i) {
            ha = trace_hash(ha, a.step());
            hb = trace_hash(hb, b.step());
        }
        EQ(ha, hb);
    }
    // Rejections leave the destination untouched.
    const std::string good = world_to_json(machines()[1].world);
    auto rejects = [&](std::string json) {
        World out;
        out.bpm = 123;
        std::string err;
        const bool ok = world_from_json(json, out, err);
        return !ok && !err.empty() && out.bpm == 123;
    };
    auto swap = [&](const std::string& a, const std::string& b) {
        std::string s2 = good;
        const size_t at = s2.find(a);
        if (at != std::string::npos) s2.replace(at, a.size(), b);
        return s2;
    };
    CHECK(rejects(""));
    CHECK(rejects("[]"));
    CHECK(rejects(good.substr(0, good.size() / 2)));         // truncated
    CHECK(rejects(swap("\"format_version\": 1", "\"format_version\": 2")));
    CHECK(rejects(swap("\"width\": 16", "\"width\": 20")));
    CHECK(rejects(swap("\"bpm\": 120", "\"bpm\": 999")));
    CHECK(rejects(swap("\"scale\": \"MINOR\"", "\"scale\": \"LYDIAN\"")));
    CHECK(rejects(swap("\"op\": \"SOURCE\"", "\"op\": \"DELAY\"")));
    CHECK(rejects(swap("\"mount\": \"E\"", "\"mount\": \"Q\"")));
    CHECK(rejects(swap("\"param\": 4", "\"param\": 65")));     // SOURCE period max 64
    CHECK(rejects(swap("\"octave\": 4", "\"octave\": 9")));
    CHECK(rejects(swap("\"x\": 5", "\"x\": 1")));               // duplicate of the SOURCE cell
    CHECK(rejects(swap("\"seed\"", "\"sead\"")));
    CHECK(rejects(good + "x"));

    // Atomic save and load through a file; a missing file is not an error.
    const std::string path = "build/test-world.json";
    std::string err;
    CHECK(save_world(path, machines()[2].world, err));
    World back;
    CHECK(load_world(path, back, err));
    CHECK(world_to_json(back) == world_to_json(machines()[2].world));
    std::remove(path.c_str());
    CHECK(!load_world(path, back, err));
    CHECK(err.empty());
}

int main() {
    test_math();
    test_pitch();
    test_pulse_machine();
    test_melody_machine();
    test_source_phase();
    test_every();
    test_ports_and_simultaneous_control();
    test_arithmetic_bounds();
    test_prng();
    test_count_wrap();
    test_collisions();
    test_feedback_machine();
    test_midi_dedup_and_cap();
    test_selfmod_machine();
    test_determinism();
    test_panic_and_reset();
    test_move_and_undo_semantics();
    test_midi_out();
    test_player();
    test_world_io();
    std::printf("%d/%d checks passed\n", checks - failures, checks);
    return failures ? 1 : 0;
}
