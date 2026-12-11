// Spore engine, scheduler and timing tests (PRD §7). Runs on host and Brick;
// golden trace hashes must match on both.

#include "audio.hpp"
#include "device_volume.hpp"
#include "machines.hpp"
#include "midi_out.hpp"
#include "player.hpp"
#include "sim.hpp"
#include "world_io.hpp"

#include <algorithm>
#include <cmath>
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
    EQ(control_map(Op::Source, 0), 1);
    EQ(control_map(Op::Source, 1), 1);
    EQ(control_map(Op::Source, 65), 1);
    EQ(control_map(Op::Add, 5), 5);
    EQ(control_map(Op::Add, 200), -55);
    EQ(control_map(Op::Add, -128), 127);
    EQ(control_map(Op::Gate, 0), 0);
    EQ(control_map(Op::Chance, 101), 0);
    EQ(control_map(Op::Delay, 0), 16);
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

void test_chord() {
    constexpr auto triad = ChordVoicing::Triad;
    constexpr auto open = ChordVoicing::Open;
    CHECK((chord_pitches(0, 0, Scale::Major, 4, triad) == std::array<uint8_t, 3>{60, 64, 67}));
    CHECK((chord_pitches(0, 0, Scale::Minor, 4, triad) == std::array<uint8_t, 3>{60, 63, 67}));
    CHECK((chord_pitches(-1, 0, Scale::Major, 4, triad) == std::array<uint8_t, 3>{59, 62, 65}));
    CHECK((chord_pitches(0, 0, Scale::MinorPenta, 4, triad) == std::array<uint8_t, 3>{60, 65, 70}));
    CHECK((chord_pitches(0, 0, Scale::Major, 4, open) == std::array<uint8_t, 3>{60, 67, 76}));
    const auto high = chord_pitches(13, 11, Scale::Major, 6, open);
    CHECK(high[0] < high[1] && high[1] < high[2] && high[2] <= 127);
    EQ(high[0] + 12, pitch(13, 11, Scale::Major, 6));

    World w(4, 4);
    w.set(1, 0, Op::Source, S, 64);
    w.set(1, 1, Op::Chord, W, 3);
    w.set(1, 2, Op::Note, E, 1);
    Sim sim(w);
    CHECK(sim.apply_now(at(Edit::Voicing, 1, 1, 1)));
    CHECK(sim.world().at(1, 1).voicing == open);
    CHECK(!sim.apply_now(at(Edit::Rotate, 1, 1)));
    sim.step(true);
    const TickResult chord = sim.step(true);
    EQ(chord.notes.size(), 3);
    if (chord.notes.size() == 3) {
        EQ(chord.notes[0].pitch, 60);
        EQ(chord.notes[1].pitch, 67);
        EQ(chord.notes[2].pitch, 75);
        for (const Note& note : chord.notes) {
            EQ(note.channel, 2);
            CHECK(note.part == Pluck);
            EQ(note.length, 4);
        }
    }
    CHECK(pulse_at(sim, 1, 1, S));
    EQ(sim.step(true).notes.size(), 1);
    CHECK(sim.apply_now(at(Edit::NotePart, 1, 1, 1)));
    CHECK(sim.world().at(1, 1).part == Tone);
    CHECK(sim.apply_now(at(Edit::Option, 1, 1)));
    sim.reset();
    sim.step();
    EQ(sim.step().notes.size(), 3);
    CHECK(!pulse_at(sim, 1, 1));

    World crowded(4, 3);
    for (int y = 0; y < 3; ++y) {
        crowded.set(0, y, Op::Source, E, 64);
        crowded.set(1, y, Op::Chord, E, y + 1);
    }
    Sim limited(crowded);
    limited.step();
    const TickResult batch = limited.step();
    EQ(batch.notes.size(), 6);
    EQ(batch.dropped_notes, 3);
    CHECK(pulse_at(limited, 1, 2, E));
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

    // A value-0 pulse at SOURCE's side input selects the shortest period.
    World c(4, 4);
    c.set(1, 1, Op::Source, E, 4);
    c.set(1, 0, Op::Source, S, 64);
    Sim mod(c);
    for (int i = 0; i < 70; ++i) {
        mod.step();
        CHECK(pulse_at(mod, 1, 1, E));
    }
    EQ(mod.runtime(1, 1).param, 1);
    EQ(mod.world().at(1, 1).param, 4); // modulation never changes authored value
    EQ(mod.runtime(1, 1).control_tick, 65); // source fires again at tick 64
}

void test_every() {
    World w(4, 1);
    w.set(0, 0, Op::Source, E, 1);
    w.set(1, 0, Op::Every, E, 4);
    w.set(2, 0, Op::Note, E, 1);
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
    w.set(2, 1, Op::Note, E, 1);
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
    both.set(3, 2, Op::Note, E, 1);
    Sim priority(both);
    const auto prioritized = run(priority, 4);
    EQ(priority.runtime(2, 2).param, 3);
    EQ(prioritized.size(), 1u);
    if (!prioritized.empty()) EQ(prioritized[0].note.pitch, 65);

    // X behaviour.
    World x(3, 1);
    x.set(0, 0, Op::Turn, N);
    x.set(1, 0, Op::Fork);
    x.set(2, 0, Op::Count);
    Sim e(x);
    CHECK(e.apply_now(at(Edit::Rotate, 0, 0)));
    EQ(e.world().at(0, 0).mount, E);
    CHECK(!e.apply_now(at(Edit::Param, 0, 0, 1))); // TURN has no value
    CHECK(e.apply_now(at(Edit::Rotate, 1, 0)));
    EQ(e.world().at(1, 0).mount, S);
    EQ(e.world().at(1, 0).param, 0);
    CHECK(e.apply_now(at(Edit::Param, 1, 0, 1)));
    EQ(e.world().at(1, 0).param, 1);
    CHECK(e.apply_now(at(Edit::Rotate, 2, 0)));
    EQ(e.world().at(2, 0).mount, S);
    CHECK(e.apply_now(at(Edit::Param, 2, 0, 1))); // params clamp
    EQ(e.world().at(2, 0).param, 128);
}

void test_turn_ports() {
    // Data from any side but the arrow; the last arrival in N/E/S/W order wins.
    World w(5, 5);
    w.set(0, 2, Op::Source, E, 64);
    w.set(1, 2, Op::Add, E, 5); // arrives from W with 5
    w.set(2, 0, Op::Source, S, 64);
    w.set(2, 1, Op::Add, S, 7); // arrives from N with 7
    w.set(2, 2, Op::Turn, E);
    Sim sim(w);
    run(sim, 3);
    int out = 0;
    for (const Pulse& p : sim.pulses())
        if (p.x == 2 && p.y == 2) {
            ++out;
            EQ(p.heading, E);
            EQ(p.value, 5);
        }
    EQ(out, 1);
    EQ(sim.runtime(2, 2).control_tick, UINT64_MAX); // no value inputs
    EQ(sim.runtime(2, 2).param, 0);

    // A pulse entering through the arrow is dropped.
    World front(3, 1);
    front.set(0, 0, Op::Source, E, 64);
    front.set(1, 0, Op::Turn, W);
    Sim blocked(front);
    run(blocked, 2);
    CHECK(!pulse_at(blocked, 1, 0));

    // A side arrival turns.
    World side(3, 3);
    side.set(1, 0, Op::Source, S, 64);
    side.set(1, 1, Op::Turn, W);
    Sim turned(side);
    run(turned, 2);
    CHECK(pulse_at(turned, 1, 1, W));
}

void test_output_ports() {
    // Every side plays; PASS keeps each pulse's own heading.
    World w(3, 3);
    w.set(1, 0, Op::Source, S, 64);
    w.set(0, 1, Op::Source, E, 64);
    w.set(1, 1, Op::Note, E, 1);
    Sim pass(w);
    run(pass, 2);
    CHECK(pulse_at(pass, 1, 1, S));
    CHECK(pulse_at(pass, 1, 1, E));
    EQ(pass.runtime(1, 1).active_tick, 1);
    CHECK(!pass.apply_now(at(Edit::Rotate, 1, 1))); // no direction

    // KEEP plays and absorbs.
    CHECK(pass.apply_now(at(Edit::Option, 1, 1)));
    EQ(pass.world().at(1, 1).option, 1);
    Sim keep(pass.world());
    const auto notes = run(keep, 2);
    EQ(notes.size(), 1u); // both arrivals request C4 on ch 1: deduplicated
    CHECK(!pulse_at(keep, 1, 1));
    CHECK(!keep.apply_now(at(Edit::Option, 0, 1))); // SOURCE has no option
}

void test_gate() {
    World w(6, 3);
    w.set(0, 1, Op::Source, E, 1);
    w.set(1, 1, Op::Count, E, 8);
    w.set(2, 1, Op::Gate, E, 4); // else R: south
    Sim sim(w);
    int high = 0, low = 0;
    for (int t = 0; t < 40; ++t) {
        sim.step();
        for (const Pulse& p : sim.pulses()) {
            if (p.x != 2 || p.y != 1) continue;
            if (p.heading == E) high += p.value >= 4;
            else if (p.heading == S) low += p.value < 4;
            else CHECK(false);
        }
    }
    EQ(high, 18); // 38 values 0..7 reach the gate: 4 cycles + 0..5
    EQ(low, 20);

    // The value input is the side opposite the branch; the branch side is not one.
    World v(5, 5);
    v.set(0, 2, Op::Source, E, 64);
    v.set(2, 0, Op::Source, S, 64); // N side: sets the threshold to 0
    v.set(2, 4, Op::Source, N, 64); // S side, where the branch leaves: dropped
    v.set(2, 2, Op::Gate, E, 4);
    Sim mod(v);
    run(mod, 3);
    EQ(mod.runtime(2, 2).param, 0);
    EQ(mod.world().at(2, 2).param, 4);
    CHECK(pulse_at(mod, 2, 2, E)); // 0 >= 0: forward

    v.at(2, 2).option = 1; // else L: north; the value input moves to the south
    Sim left(v);
    run(left, 3);
    EQ(left.runtime(2, 2).param, 0);
    CHECK(pulse_at(left, 2, 2, E));
    v.at(2, 2).param = 9;
    v.at(2, 4) = Cell{};
    Sim branch(v);
    run(branch, 3);
    CHECK(pulse_at(branch, 2, 2, N));
}

void test_chance() {
    auto passed = [](int percent) {
        World w(3, 1);
        w.set(0, 0, Op::Source, E, 1);
        w.set(1, 0, Op::Chance, E, percent);
        Sim sim(w);
        int n = 0;
        for (int t = 0; t < 1001; ++t) {
            sim.step();
            n += pulse_at(sim, 1, 0, E);
        }
        return n;
    };
    EQ(passed(0), 0);
    EQ(passed(100), 1000);
    const int half = passed(50);
    CHECK(half > 430 && half < 570);
    EQ(passed(50), half); // same seed, same draws
}

void test_delay() {
    World w(3, 1);
    w.set(0, 0, Op::Source, E, 64);
    w.set(1, 0, Op::Delay, E, 3);
    w.set(2, 0, Op::Note, E, 1);
    Sim sim(w);
    const auto notes = run(sim, 10);
    EQ(notes.size(), 1u);
    if (!notes.empty()) EQ(notes[0].tick, 5); // 2 without the delay

    // A steady stream into DELAY 16 holds 16 pulses and drops none.
    World full(3, 1);
    full.set(0, 0, Op::Source, E, 1);
    full.set(1, 0, Op::Delay, E, 16);
    Sim held(full);
    uint32_t dropped = 0;
    for (int t = 0; t < 100; ++t) dropped += held.step().dropped_pulses;
    EQ(held.runtime(1, 0).held_count, 16);
    EQ(dropped, 0);

    // Shortening the delay never releases two pulses in one tick.
    CHECK(held.apply_now(at(Edit::Param, 1, 0, -15)));
    for (int t = 0; t < 40; ++t) {
        held.step();
        int out = 0;
        for (const Pulse& p : held.pulses()) out += p.x == 1;
        CHECK(out <= 1);
    }
    held.panic();
    EQ(held.runtime(1, 0).held_count, 0);
}

void test_arithmetic_bounds() {
    World w(8, 2);
    w.set(0, 0, Op::Source, E, 64);
    w.set(1, 0, Op::Add, E, 127);
    w.set(2, 0, Op::Mult, E, 16);
    w.set(3, 0, Op::Mult, E, 16);
    w.set(4, 0, Op::Mult, E, 16);
    w.set(5, 0, Op::Add, E, 127);
    w.set(6, 0, Op::Note, E, 1);
    w.set(0, 1, Op::Source, E, 64);
    w.set(1, 1, Op::Add, E, 127);
    w.set(2, 1, Op::Mult, E, -16);
    w.set(3, 1, Op::Mult, E, 16);
    w.set(4, 1, Op::Mult, E, 16);
    w.set(5, 1, Op::Add, E, -127);
    w.set(6, 1, Op::Note, E, 1);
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
        w.set(2, r, Op::Note, E, 1);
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
    std::set<int> thresholds;
    uint64_t first_control = UINT64_MAX, second_control = UINT64_MAX;
    for (int i = 0; i < 400; ++i) {
        sim.step();
        const uint64_t c = sim.runtime(5, 6).control_tick;
        if (c != UINT64_MAX && first_control == UINT64_MAX) first_control = c;
        if (c != UINT64_MAX && c != first_control && second_control == UINT64_MAX) second_control = c;
        thresholds.insert(sim.runtime(5, 6).param);
    }
    EQ(first_control, 5); // RANDOM at tick 2, three cells to the value input
    EQ(second_control, 13);
    CHECK(thresholds.size() >= 5);
    CHECK(sim.runtime(8, 6).active_tick != UINT64_MAX);  // high route played
    CHECK(sim.runtime(5, 10).active_tick != UINT64_MAX); // low route played
}

void test_echo_machine() {
    const Machine& m = machine("echo");
    Sim sim(m.world);
    int dry = 0, wet = 0;
    for (int i = 0; i < 400; ++i) {
        const uint64_t t = sim.tick();
        sim.step();
        dry += sim.runtime(8, 4).active_tick == t;
        wet += sim.runtime(5, 10).active_tick == t;
    }
    EQ(dry, 99);
    CHECK(wet > 55 && wet < 85); // 70% of 99
    CHECK(!pulse_at(sim, 5, 10)); // KEEP
}

uint64_t replay_hash() {
    Sim sim(machine("selfmod").world);
    uint64_t h = 0xcbf29ce484222325ull;
    for (int t = 0; t < 5000; ++t) {
        if (t == 100) sim.queue(at(Edit::Param, 5, 3, 3)); // RANDOM 8 -> 11
        if (t == 900) sim.queue(at(Edit::Option, 5, 6));   // GATE else L
        if (t == 1200) sim.queue(at(Edit::Rotate, 5, 6));
        if (t == 1500) sim.queue(inject(4, 4, E));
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
    CHECK(a == 0x60b2c8b863ea7dbdull);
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
    EQ(sm.runtime(5, 6).param, 4);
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

void test_groovebox_grid() {
    World w(6, 4);
    for (int y = 0; y < 2; ++y) {
        w.set(0, y, Op::Source, E, 64);
        w.set(1, y, Op::Add, E, y == 0 ? 127 : -17);
        w.set(2, y, Op::Control, E, DelayFeedback);
        w.set(3, y, Op::Note, E, 1);
    }
    w.set(0, 2, Op::Source, E, 64);
    w.set(1, 2, Op::Note, E, 1);
    w.set(0, 3, Op::Source, E, 64);
    w.set(1, 3, Op::Note, E, 1);
    Sim sim(w);
    CHECK(sim.apply_now(at(Edit::NotePart, 1, 3, 1)));
    CHECK(sim.apply_now(at(Edit::NoteLength, 1, 3, -1)));
    World edited = sim.world();
    Sim midi(edited);
    sim.step(true);
    midi.step();
    const TickResult audio_tick = sim.step(true);
    const TickResult midi_tick = midi.step();
    EQ(audio_tick.notes.size(), 2);
    EQ(midi_tick.notes.size(), 1);
    if (audio_tick.notes.size() == 2) {
        CHECK(audio_tick.notes[0].part == Tone);
        CHECK(audio_tick.notes[1].part == Pluck);
        EQ(audio_tick.notes[1].length, 32);
    }
    const TickResult fx_tick = sim.step(true);
    EQ(fx_tick.controls[DelayFeedback], 0); // last row wins and -17 clamps to zero
    EQ(fx_tick.controls[ReverbReturn], -1);
    CHECK(pulse_at(sim, 2, 0, E));
    const TickResult next = sim.step(true);
    EQ(next.notes.size(), 2);
    if (next.notes.size() == 2) {
        EQ(next.notes[0].pitch, pitch(127, w.root, w.scale, 4));
        EQ(next.notes[1].pitch, pitch(-17, w.root, w.scale, 4));
    }

    Sim factory(machine("ambient").world);
    std::set<Part> parts;
    bool modulates_delay = false;
    for (int i = 0; i < 128; ++i) {
        const TickResult r = factory.step(true);
        for (const Note& note : r.notes) parts.insert(note.part);
        if (r.controls[DelayFeedback] >= 0) modulates_delay = true;
    }
    EQ(parts.size(), kPartCount);
    CHECK(modulates_delay);
}

void test_nextui_volume() {
    std::array<int32_t, 33> words{};
    words[0] = 11;
    words[4] = 13;
    words[3] = 6;
    auto volume = [&] { return nextui_volume(words.data(), words.size()); };
    EQ(volume(), 65);
    words[27] = 1; // 3.5 mm jack
    EQ(volume(), 30);
    words[27] = 0;
    words[28] = 2; // USB DAC
    EQ(volume(), 30);
    words[5] = 1;
    EQ(volume(), 0);
    words[14] = -69;
    EQ(volume(), 30);
    words[5] = 0;
    words[28] = 0;
    words[4] = 20;
    EQ(volume(), 100);
    words[4] = 21;
    EQ(volume(), -1);
    words[4] = 13;
    EQ(nextui_volume(words.data(), 29), -1);
    EQ(nextui_volume(words.data(), 28), -1);
    words[0] = 10;
    EQ(nextui_volume(words.data(), 29), 65);
    EQ(volume(), -1);
}

void test_large_map() {
    World legacy;
    legacy.bpm = 73;
    legacy.sound.fx[DelayFeedback] = 62;
    legacy.set(15, 11, Op::Note, W, 3, 5, 1);
    legacy.at(15, 11).length = 16;
    World w = expand_map(legacy);
    EQ(w.width, 64);
    EQ(w.height, 48);
    EQ(w.cells.size(), 64 * 48);
    EQ(w.bpm, legacy.bpm);
    CHECK(w.sound == legacy.sound);
    CHECK(w.at(15, 11).op == Op::Note && w.at(15, 11).part == Pluck);
    EQ(w.at(15, 11).length, 16);
    EQ(w.at(15, 11).option, 1);
    CHECK(w.at(16, 11).op == Op::Empty && w.at(15, 12).op == Op::Empty);
    CHECK(world_to_json(expand_map(w)) == world_to_json(w));

    w.set(0, 0, Op::Source, E, 64);
    w.set(1, 0, Op::Add, E, 7);
    w.set(18, 0, Op::Note, E, 1);
    w.set(63, 0, Op::Turn, S);
    w.set(63, 16, Op::Control, S, DelayFeedback);
    w.set(63, 17, Op::Control, S, part_control(Pluck, Pan));
    w.set(63, 47, Op::Note, S, 3);
    Sim sim(w);
    for (int t = 0; t <= 111; ++t) {
        const TickResult r = sim.step(true);
        if (t == 16 || t == 32 || t == 48) CHECK(pulse_at(sim, t, 0, E));
        if (t == 75 || t == 87 || t == 99) CHECK(pulse_at(sim, 63, t - 63, S));
        if (t == 79) EQ(r.controls[DelayFeedback], 7);
        if (t == 80) EQ(r.controls[part_control(Pluck, Pan)], 7);
        if (t == 18 || t == 110) {
            EQ(r.notes.size(), 1);
            if (!r.notes.empty()) {
                CHECK(r.notes[0].part == (t == 18 ? Tone : Pluck));
                EQ(r.notes[0].pitch, pitch(7, w.root, w.scale, 4));
            }
        }
        if (t == 110) CHECK(pulse_at(sim, 63, 47, S));
        if (t == 111) CHECK(!pulse_at(sim, 63, 47));
    }
    World back;
    std::string err;
    CHECK(world_from_json(world_to_json(w), back, err));
    CHECK(world_to_json(back) == world_to_json(w));

    Sim crossing(machine("crossing").world);
    for (int t = 0; t <= 61; ++t) {
        const TickResult r = crossing.step(true);
        if (t == 6) CHECK(r.notes.size() == 1 && r.notes[0].part == Pluck);
        if (t == 55) EQ(r.controls[DelayFeedback], 20);
        if (t == 61) EQ(r.controls[part_control(Tone, Pan)], 20);
    }
}

float render_peak(AudioEngine& audio, int blocks) {
    float peak = 0;
    bool valid = true;
    std::array<float, 1024> stereo{};
    for (int i = 0; i < blocks; ++i) {
        audio.render(stereo.data(), stereo.size() / 2);
        for (float sample : stereo) {
            valid = valid && std::isfinite(sample) && std::abs(sample) < 1;
            peak = std::max(peak, std::abs(sample));
        }
    }
    CHECK(valid);
    return peak;
}

void test_audio() {
    AudioEngine audio;
    audio.prepare(48000);
    SoundSettings dry;
    for (PartSettings& p : dry.parts) p.delay = p.reverb = 0;
    TickResult hit;
    for (int i = 0; i < kPartCount; ++i) {
        const auto part = static_cast<Part>(i);
        hit.notes = {{0, 57, part, 32, 0}};
        for (int preset = 0; preset < 2; ++preset) {
            dry.parts[part].preset = static_cast<uint8_t>(preset);
            audio.silence(true);
            CHECK(audio.submit(dry, 120, 50, &hit));
            CHECK(render_peak(audio, 35) > 0.003f);
        }
    }

    // At 120 BPM the inherited 10% gate is 600 samples at 48 kHz.
    hit.notes = {{0, 57, Drone, 0, 0}};
    audio.silence(true);
    CHECK(audio.submit(dry, 120, 10, &hit));
    const float short_gate = render_peak(audio, 50);
    hit.notes[0].length = 8;
    audio.silence(true);
    CHECK(audio.submit(dry, 120, 10, &hit));
    CHECK(render_peak(audio, 50) > short_gate * 5);

    SoundSettings wet = dry;
    wet.parts[Tone].delay = 100;
    hit.notes = {{0, 57, Tone, 0, 0}};
    audio.silence(true);
    CHECK(audio.submit(wet, 120, 10, &hit));
    CHECK(render_peak(audio, 10) > 0.003f);
    audio.silence(false);
    render_peak(audio, 25);
    CHECK(render_peak(audio, 8) > 0.003f); // dotted eighth echo at 375 ms
    audio.silence(true);
    CHECK(render_peak(audio, 45) == 0);

    wet.parts[Tone].delay = 0;
    wet.parts[Tone].reverb = 100;
    wet.fx[ReverbReturn] = 100;
    CHECK(audio.submit(wet, 120, 10, &hit));
    render_peak(audio, 30);
    const float room_tail = render_peak(audio, 12);
    wet.fx[ReverbReturn] = 0;
    audio.silence(true);
    CHECK(audio.submit(wet, 120, 10, &hit));
    render_peak(audio, 30);
    CHECK(room_tail > render_peak(audio, 12) + 0.0001f);

    // A hard stop invalidates every pending trigger, even with a full queue.
    int queued = 0;
    while (queued < 100 && audio.submit(wet, 120, 50, &hit)) ++queued;
    CHECK(queued > 0 && queued < 100);
    audio.silence(true);
    audio.silence(false);
    CHECK(render_peak(audio, 10) == 0);
    CHECK(audio.submit(wet, 120, 50, &hit));
    CHECK(render_peak(audio, 10) > 0.003f);
}

void test_audio_player() {
    World w(4, 2);
    const int pan = part_control(Pluck, Pan);
    w.set(0, 0, Op::Source, E, 64);
    w.set(1, 0, Op::Add, E, 127);
    w.set(2, 0, Op::Control, E, ReverbReturn);
    w.set(3, 0, Op::Note, E, 1, 4, 1);
    w.set(0, 1, Op::Source, E, 64);
    w.set(2, 1, Op::Control, E, pan);
    AudioEngine audio;
    audio.prepare(48000);
    Sim sim(w);
    Player player(sim, nullptr, &audio);
    const int64_t tick = player.tick_ns();
    player.play(0);
    for (int i = 0; i < 4; ++i) player.update(i * tick);
    EQ(player.control_value(ReverbReturn), 100);
    EQ(player.control_value(pan), 0);
    EQ(sim.world().sound.control(pan), kPartPanDefaults[Pluck]);
    player.pause();
    EQ(player.control_value(ReverbReturn), 100);
    CHECK(render_peak(audio, 10) == 0); // unconsumed trigger discarded
    player.edit_control(ReverbReturn, -5);
    EQ(player.control_value(ReverbReturn), 95);
    EQ(sim.world().sound.fx[ReverbReturn], 95);
    EQ(player.control_overrides()[ReverbReturn], -1);
    EQ(player.control_value(pan), 0);

    player.reset();
    player.play(0);
    for (int i = 0; i < 4; ++i) player.update(i * tick);
    CHECK(render_peak(audio, 15) > 0.003f);
    player.panic();
    EQ(player.control_value(ReverbReturn), 95);
    EQ(player.control_value(pan), kPartPanDefaults[Pluck]);
    CHECK(render_peak(audio, 40) == 0);
}

void test_mixer_audio() {
    AudioEngine audio;
    audio.prepare(48000);
    SoundSettings sound;
    PartSettings& tone = sound.parts[Tone];
    tone.delay = tone.reverb = 0;
    tone.pan = 0;
    TickResult hit;
    hit.notes = {{0, 84, Tone, 32, 0}};
    CHECK(audio.submit(sound, 120, 50, &hit));

    auto settled_peak = [&] {
        std::array<float, 1024> samples{};
        std::array<float, 2> peak{};
        for (int block = 0; block < 36; ++block) {
            audio.render(samples.data(), samples.size() / 2);
            if (block < 30) continue;
            for (size_t i = 0; i < samples.size(); ++i)
                peak[i % 2] = std::max(peak[i % 2], std::abs(samples[i]));
        }
        return peak;
    };
    const auto left = settled_peak();
    CHECK(left[0] > 0.02f && left[1] == 0);
    tone.pan = 100;
    CHECK(audio.submit(sound, 120, 50, nullptr));
    const auto right = settled_peak();
    CHECK(right[1] > 0.02f && right[0] < 0.00001f);
    tone.cutoff = 0;
    CHECK(audio.submit(sound, 120, 50, nullptr));
    const auto filtered = settled_peak();
    CHECK(filtered[1] > 0.0005f && filtered[1] < right[1] * 0.35f);
    sound.master = 0;
    CHECK(audio.submit(sound, 120, 50, nullptr));
    CHECK(settled_peak()[1] < 0.00001f);
}

void test_chord_voice_stealing() {
    constexpr int rate = 48000;
    AudioEngine audio;
    audio.prepare(rate);
    SoundSettings dry;
    dry.parts[Tone].delay = dry.parts[Tone].reverb = dry.parts[Tone].brightness = 0;
    TickResult old;
    for (uint8_t key = 30; key < 34; ++key) old.notes.push_back({0, key, Tone, 32, 0});
    CHECK(audio.submit(dry, 120, 50, &old));
    constexpr int frames = 8192;
    std::array<float, frames * 2> samples{};
    audio.render(samples.data(), frames);
    TickResult chord;
    const auto keys = chord_pitches(0, 0, Scale::Major, 5, ChordVoicing::Triad);
    for (uint8_t key : keys) chord.notes.push_back({0, key, Tone, 4, 0});
    CHECK(audio.submit(dry, 120, 50, &chord));
    audio.render(samples.data(), 2048);
    audio.render(samples.data(), frames);
    for (uint8_t key : keys) {
        // Check the fundamental of each newly allocated voice in the dry mix.
        const double step = 6.28318530718 * 440.0 * std::exp2((key - 69) / 12.0) / rate;
        double re = 0, im = 0;
        for (int i = 0; i < frames; ++i) {
            re += samples[i * 2] * std::cos(step * i);
            im += samples[i * 2] * std::sin(step * i);
        }
        CHECK(2 * std::hypot(re, im) / frames > 0.01);
    }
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
    {
        World w(2, 1);
        w.set(0, 0, Op::Source, E, 64);
        w.set(1, 0, Op::Chord, E, 2);
        Sim sim(w);
        MockTransport transport;
        MidiOut midi(transport);
        Player player(sim, midi);
        player.play(0);
        player.update(0);
        transport.bytes.clear();
        const int64_t tick = player.tick_ns();
        player.update(tick);
        CHECK((transport.bytes == std::vector<uint8_t>{0x91, 60, 100, 0x91, 63, 100, 0x91, 67, 100}));
        transport.bytes.clear();
        player.update(5 * tick - 1);
        CHECK(transport.bytes.empty());
        player.update(5 * tick);
        const auto offs = msgs(transport);
        EQ(offs.size(), 3);
        for (const Msg& off : offs) EQ(off.s, 0x81);
    }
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
        w.set(1, 0, Op::Note, E, 1);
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
        w.set(15, 11, Op::Note, W, 16, 6);
        w.set(0, 0, Op::Turn, S);
        w.set(1, 0, Op::Gate, W, 9, 4, 1);
        w.set(2, 0, Op::Note, E, 3, 4, 1);
        w.at(2, 0).length = 16;
        w.set(3, 0, Op::Control, W, ReverbReturn);
        w.sound.parts[Pluck] = {1, 72, 81, 32, true, 92, 0};
        w.sound.parts[Pluck].pan = 28;
        w.sound.parts[Pluck].cutoff = 64;
        w.sound.master = 73;
        w.sound.fx[ReverbReturn] = 62;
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
        EQ(back.at(1, 0).option, 1);
        EQ(back.at(2, 0).option, 1);
        CHECK(back.at(2, 0).part == Pluck);
        EQ(back.at(2, 0).length, 16);
        CHECK(back.at(3, 0).op == Op::Control);
        EQ(back.at(3, 0).param, ReverbReturn);
        CHECK(back.sound == w.sound);
        EQ(back.at(1, 0).param, 9);
        // A restored world replays exactly like the original.
        Sim a(w), b(back);
        uint64_t ha = 0, hb = 0;
        for (int i = 0; i < 200; ++i) {
            ha = trace_hash(ha, a.step());
            hb = trace_hash(hb, b.step());
        }
        EQ(ha, hb);
    }
    {
        // Version 1: TURN's heading becomes its mounting; no option field.
        const std::string v1 = "{\"format_version\": 1, \"width\": 16, \"height\": 12, \"bpm\": 120, \"gate\": 50, "
                               "\"root\": 0, \"scale\": \"MINOR\", \"seed\": 1, \"cells\": ["
                               "{\"x\": 0, \"y\": 0, \"op\": \"TURN\", \"mount\": \"N\", \"param\": 1, \"octave\": 4},"
                               "{\"x\": 1, \"y\": 0, \"op\": \"OUTPUT\", \"mount\": \"E\", \"param\": 2, \"octave\": 4}]}";
        World old;
        std::string err;
        CHECK(world_from_json(v1, old, err));
        EQ(old.at(0, 0).mount, E);
        EQ(old.at(0, 0).param, 0);
        EQ(old.at(1, 0).option, 0);
        CHECK(old.at(1, 0).part == Drone);
        EQ(old.at(1, 0).length, 0);
        std::string bad = v1;
        bad.replace(bad.find("\"param\": 1"), 11, "\"param\": 7");
        CHECK(!world_from_json(bad, old, err));
    }
    {
        const std::string v2 = "{\"format_version\": 2, \"width\": 16, \"height\": 12, \"bpm\": 120, \"gate\": 50, "
                               "\"root\": 0, \"scale\": \"MINOR\", \"seed\": 1, \"cells\": ["
                               "{\"x\": 1, \"y\": 0, \"op\": \"OUTPUT\", \"mount\": \"W\", \"param\": 10, "
                               "\"octave\": 2, \"option\": 1}]}";
        World old;
        std::string err;
        CHECK(world_from_json(v2, old, err));
        CHECK(old.at(1, 0).op == Op::Note && old.at(1, 0).part == Percussion);
        EQ(old.at(1, 0).param, 10);
        EQ(old.at(1, 0).option, 1);
        EQ(old.at(1, 0).octave, 2);
        CHECK(old.sound == SoundSettings{});
    }
    {
        const std::string part = R"({"preset":0,"brightness":45,"decay":50,"level":65,"mute":0,"delay":25,"reverb":35})";
        const std::string v3 = R"({"format_version":3,"width":64,"height":48,"bpm":120,"gate":50,"root":0,"scale":"MINOR","seed":1,)"
                R"("sound":{"delay_feedback":38,"reverb_return":45,"parts":[)" + part + "," + part + "," + part + "," + part +
                R"(]},"cells":[{"x":49,"y":36,"op":"FX","mount":"S","param":1,"octave":4,"option":0}]})";
        World old;
        std::string err;
        CHECK(world_from_json(v3, old, err));
        CHECK(old.in(49, 36));
        if (old.in(49, 36)) {
            CHECK(old.at(49, 36).op == Op::Control);
            EQ(old.at(49, 36).param, ReverbReturn);
            EQ(old.at(49, 36).mount, S);
        }
        CHECK(old.sound == SoundSettings{});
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
    CHECK(rejects(swap("\"format_version\": 5", "\"format_version\": 6")));
    CHECK(rejects(swap("\"pan\": 45", "\"pan\": 101")));
    CHECK(rejects(swap("\"part\": 0", "\"part\": 4")));
    CHECK(rejects(swap("\"length\": 0", "\"length\": 3")));
    CHECK(rejects(swap("\"preset\": 0", "\"preset\": 2")));
    CHECK(rejects(swap("\"width\": 16", "\"width\": 20")));
    CHECK(rejects(swap("\"width\": 16", "\"width\": 64")));
    CHECK(rejects(swap("\"bpm\": 120", "\"bpm\": 999")));
    CHECK(rejects(swap("\"scale\": \"MINOR\"", "\"scale\": \"LYDIAN\"")));
    CHECK(rejects(swap("\"op\": \"SOURCE\"", "\"op\": \"SPLAT\"")));
    CHECK(rejects(swap("\"option\": 0", "\"option\": 2")));
    CHECK(rejects(swap(", \"option\": 0", "")));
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
    test_chord();
    test_pulse_machine();
    test_melody_machine();
    test_source_phase();
    test_every();
    test_ports_and_simultaneous_control();
    test_turn_ports();
    test_output_ports();
    test_gate();
    test_chance();
    test_delay();
    test_arithmetic_bounds();
    test_prng();
    test_count_wrap();
    test_collisions();
    test_feedback_machine();
    test_midi_dedup_and_cap();
    test_selfmod_machine();
    test_echo_machine();
    test_determinism();
    test_panic_and_reset();
    test_move_and_undo_semantics();
    test_groovebox_grid();
    test_nextui_volume();
    test_large_map();
    test_audio();
    test_audio_player();
    test_mixer_audio();
    test_chord_voice_stealing();
    test_midi_out();
    test_player();
    test_world_io();
    std::printf("%d/%d checks passed\n", checks - failures, checks);
    return failures ? 1 : 0;
}
