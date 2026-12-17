// Spore engine, scheduler and timing tests (PRD §7). Runs on host and Brick;
// golden trace hashes must match on both.

#include "audio.hpp"
#include "device_volume.hpp"
#include "fixtures.hpp"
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

// Rewrites a current save as an older format: the version, and the shared FX
// keys from before ADR 0005.
std::string with_version(std::string json, int version) {
    const std::string tag = "\"format_version\": " + std::to_string(kWorldFormatVersion);
    json.replace(json.find(tag), tag.size(), "\"format_version\": " + std::to_string(version));
    const auto all = [&json](const std::string& a, const std::string& b) {
        for (size_t at = json.find(a); at != std::string::npos; at = json.find(a, at + b.size())) json.replace(at, a.size(), b);
    };
    if (version < 15) { // engines were numbers
        for (const char* name : {"FM", "STRING", "CHORD", "NOISE"}) all(std::string("\"") + name + "\",", "0,");
        all("\"MODAL\",", "1,");
    }
    if (version < 12) { // the macros' old names
        all("\"engine\"", "\"preset\"");
        all("\"timbre\"", "\"brightness\"");
    }
    return json;
}

std::string legacy_json(std::string json, int version) {
    json = with_version(json, version);
    const size_t from = json.find("\"delay_mode\"");
    const size_t to = json.find("\"master\"");
    json.replace(from, to - from, "\"delay_feedback\": 38, \"reverb_return\": 45, ");
    return json;
}

const Machine& machine(const char* name) {
    static const auto all = fixtures();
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

Edit change(Field field, int x, int y, int steps = 1) {
    Edit e = at(Edit::Change, x, y, steps);
    e.field = field;
    return e;
}

Edit listen(Field field, int x, int y, int steps = 1) {
    Edit e = at(Edit::Listen, x, y, steps);
    e.field = field;
    return e;
}

// A CONTROL with green on this one target, as World::control() makes it.
void expect_control(const World& w, int x, int y, int target) {
    World one(1, 1);
    one.control(0, 0, E, target);
    CHECK(w.at(x, y).op == Op::Control && w.at(x, y).param == one.at(0, 0).param && w.at(x, y).listen == one.at(0, 0).listen);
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
    EQ(control_map(Op::Source, 0), 1);
    EQ(control_map(Op::Source, 1), 1);
    EQ(control_map(Op::Add, 5), 5);
    EQ(control_map(Op::Gate, 0), 0);
    // Every digit means something on every input; 0 counts as 1 where 0 makes no sense.
    for (int op = 1; op < kOpCount; ++op) {
        const Op o = static_cast<Op>(op);
        if (!info(o).modulatable || o == Op::Switch || info(o).max == kColorCount || info(o).max == kColorCount - 1) continue; // a toggle, and colors
        EQ(info(o).max, kTop);
        for (int v = 0; v < kDigits; ++v) EQ(control_map(o, v), std::max(info(o).min, v));
    }
    // Digits: 0-9 then A-Z, and their place on a 0-100 knob.
    EQ(digit(0), '0'); EQ(digit(9), '9'); EQ(digit(10), 'A'); EQ(digit(35), 'Z'); EQ(digit(kUnset), '.');
    for (int v = kUnset; v < kDigits; ++v) EQ(digit_value(digit(v)), v);
    EQ(digit_value('a'), -2);
    EQ(digit_percent(0), 0); EQ(digit_percent(18), 50); EQ(digit_percent(kTop), 100);
    for (int v = 0; v < kDigits; ++v) EQ(percent_digit(digit_percent(v)), v);
    EQ(control_map(Op::Random, 4), 4);
}

void test_pitch() {
    EQ(pitch(0, 0, Scale::Minor, 4), 60);
    EQ(pitch(7, 0, Scale::Major, 4), 72);
    EQ(pitch(21, 0, Scale::Major, 4), kTopKey);
    EQ(pitch(22, 0, Scale::Major, 4), 86); // folds down an octave, same note name
    // Any digit in any key, scale and octave is playable and keeps its note name.
    for (int scale = 0; scale < kScaleCount; ++scale)
        for (int root = 0; root < 12; ++root)
            for (int octave = 2; octave <= 6; ++octave)
                for (int v = 0; v < kDigits; ++v) {
                    const int key = pitch(v, root, static_cast<Scale>(scale), octave);
                    CHECK(key >= 12 * (octave + 1) + root - 12 && key <= kTopKey);
                    EQ(key % 12, pitch(v % (scale < 2 ? 7 : 5), root, static_cast<Scale>(scale), 2) % 12);
                }
    EQ(pitch(1, 0, Scale::MinorPenta, 4), 63);
    EQ(pitch(5, 0, Scale::MinorPenta, 4), 72);
    EQ(pitch(2, 0, Scale::MajorPenta, 4), 64);
    EQ(pitch(0, 11, Scale::Minor, 2), 47); // B2
}

void test_chord() {
    const auto keys = [](int key, int root, Scale scale, int shape, float morph = 0) {
        const ChordTones t = chord_tones(key, root, scale, static_cast<float>(shape) / (kChordShapeCount - 1), morph);
        return std::vector<int>(t.keys.begin(), t.keys.begin() + t.count);
    };
    using Keys = std::vector<int>;
    CHECK((keys(60, 0, Scale::Major, 0) == Keys{60, 72}));
    CHECK((keys(60, 0, Scale::Major, 1) == Keys{60, 67, 72}));
    CHECK((keys(60, 0, Scale::Major, 2) == Keys{60, 65, 67}));
    CHECK((keys(60, 0, Scale::Major, 3) == Keys{60, 64, 67}));
    CHECK((keys(60, 0, Scale::Minor, 3) == Keys{60, 63, 67}));
    CHECK((keys(62, 2, Scale::Minor, 3) == Keys{62, 65, 69}));
    CHECK((keys(60, 0, Scale::Major, 4) == Keys{60, 64, 67, 69}));
    CHECK((keys(60, 0, Scale::Major, 5) == Keys{60, 64, 67, 71}));
    CHECK((keys(67, 0, Scale::Major, 5) == Keys{67, 71, 74, 77})); // on the fifth: a dominant seventh
    CHECK((keys(60, 0, Scale::Major, 6) == Keys{60, 64, 67, 74}));
    CHECK((keys(60, 0, Scale::Major, 7) == Keys{60, 65, 71, 76}));
    CHECK((keys(60, 0, Scale::MinorPenta, 1) == Keys{60, 67, 72}));
    CHECK((keys(60, 0, Scale::MinorPenta, 3) == Keys{60, 65, 67}));
    CHECK((keys(60, 0, Scale::Major, 3, 0.25f) == Keys{72, 64, 67}));
    CHECK((keys(60, 0, Scale::Major, 3, 0.5f) == Keys{72, 76, 67}));
    CHECK((keys(60, 0, Scale::Major, 3, 0.75f) == Keys{60, 76, 67}));
    CHECK((keys(60, 0, Scale::Major, 3, 1) == Keys{48, 76, 67}));
    // Whatever the note, shape and spread: in the scale, in range, no doubles.
    for (int scale = 0; scale < kScaleCount; ++scale)
        for (int root = 0; root < 12; ++root) {
            std::set<int> allowed;
            for (int d = 0; d < 7; ++d) allowed.insert(pitch(d, root, static_cast<Scale>(scale), 4) % 12);
            for (int octave = 2; octave <= 6; ++octave)
                for (int degree = 0; degree < kDigits; ++degree)
                    for (int shape = 0; shape < kChordShapeCount; ++shape)
                        for (int morph = 0; morph <= 4; ++morph) {
                            const Keys got = keys(pitch(degree, root, static_cast<Scale>(scale), octave), root,
                                                  static_cast<Scale>(scale), shape, static_cast<float>(morph) / 4);
                            CHECK(std::all_of(got.begin(), got.end(), [&](int k) { return k >= 0 && k <= 127 && allowed.count(k % 12); }));
                            CHECK(std::set<int>(got.begin(), got.end()).size() == got.size());
                        }
        }

    // A NOTE carries the key, so the engine can stay in the scale.
    World w(3, 3);
    w.root = 7;
    w.scale = Scale::Major;
    w.set(0, 1, Op::Source, E, 35);
    w.set(1, 1, Op::Note, E, 1);
    Sim sim(w);
    sim.step(true);
    const TickResult r = sim.step(true);
    EQ(r.notes.size(), 1);
    if (!r.notes.empty()) CHECK(r.notes[0].root == 7 && r.notes[0].scale == Scale::Major);

    // Picking another engine brings settings that suit it, unless they were changed.
    PartSettings p;
    p.engine = Fm;
    default_macros(p);
    change_engine(p, Noise);
    PartSettings plain;
    plain.engine = Noise;
    default_macros(plain);
    CHECK(p == plain);
    p.morph = 77;
    change_engine(p, Chord);
    CHECK(p.engine == Chord && p.morph == 77 && p.harmo == plain.harmo);
}

// Pulses leaving (x, y) this tick.
std::vector<Pulse> pulses_from(const Sim& sim, int x, int y) {
    std::vector<Pulse> out;
    for (const Pulse& p : sim.pulses())
        if (p.x == x && p.y == y) out.push_back(p);
    return out;
}

// MEET at (2, 2) facing E. Each enabled side gets a pulse on tick 2 through
// an ADD: 5 from the west (back), 3 from the north, 1 from the south.
Sim meet_world(int mode, int need, bool west, bool north, bool south, bool front = false) {
    World w(5, 5);
    w.set(2, 2, Op::Meet, E, mode, 4, need == 2);
    if (west) w.set(0, 2, Op::Source, E, 35), w.set(1, 2, Op::Add, E, 5);
    if (north) w.set(2, 0, Op::Source, S, 35), w.set(2, 1, Op::Add, S, 3);
    if (south) w.set(2, 4, Op::Source, N, 35), w.set(2, 3, Op::Add, N, 1);
    if (front) w.set(4, 2, Op::Source, W, 35), w.set(3, 2, Op::Add, W, 9);
    Sim sim(w);
    run(sim, 3);
    return sim;
}

void test_meet() {
    // Ports: data from every side but the front; no value inputs.
    Cell m = make_cell(Op::Meet);
    CHECK(data_port(m, W) && data_port(m, N) && data_port(m, S) && !data_port(m, E));
    for (int side = 0; side < 4; ++side) CHECK(!value_port(m, side));

    const int want[kMeetModeCount] = {9, 5, 1, 4}; // SUM, MAX, MIN, DIFF of {5, 3, 1}
    for (int mode = 0; mode < kMeetModeCount; ++mode) {
        const Sim sim = meet_world(mode, 1, true, true, true);
        const auto out = pulses_from(sim, 2, 2);
        EQ(out.size(), 1); // one pulse, forward
        if (out.size() == 1) {
            EQ(out[0].heading, E);
            EQ(out[0].signal.value, want[mode]);
        }
    }
    // Two arrivals; DIFF is |a - b|.
    {
        const auto out = pulses_from(meet_world(MeetDiff, 1, false, true, true), 2, 2);
        EQ(out.size(), 1);
        if (!out.empty()) EQ(out[0].signal.value, 2);
    }
    // A lone pulse passes under NEED 1 (DIFF of one value is 0) and is consumed under NEED 2.
    for (int mode = 0; mode < kMeetModeCount; ++mode) {
        const auto out = pulses_from(meet_world(mode, 1, true, false, false), 2, 2);
        EQ(out.size(), 1);
        if (!out.empty()) EQ(out[0].signal.value, mode == MeetDiff ? 0 : 5);
        CHECK(pulses_from(meet_world(mode, 2, true, false, false), 2, 2).empty());
    }
    {
        const auto out = pulses_from(meet_world(MeetSum, 2, true, false, true), 2, 2);
        EQ(out.size(), 1);
        if (!out.empty()) EQ(out[0].signal.value, 6);
    }
    // The front discards: it neither passes nor counts towards NEED 2.
    CHECK(pulses_from(meet_world(MeetSum, 1, false, false, false, true), 2, 2).empty());
    CHECK(pulses_from(meet_world(MeetSum, 2, true, false, false, true), 2, 2).empty());

    // SUM wraps: 30 + 10 = 40, which is 4.
    {
        World w(6, 6);
        w.set(4, 4, Op::Meet, E, MeetSum);
        w.set(0, 4, Op::Source, E, 35), w.set(1, 4, Op::Add, E, 30);
        w.set(4, 0, Op::Source, S, 35), w.set(4, 1, Op::Add, S, 10);
        Sim sim(w);
        run(sim, 5);
        const auto out = pulses_from(sim, 4, 4);
        EQ(out.size(), 1);
        if (!out.empty()) EQ(out[0].signal.value, 4);
    }

    // Coincidence: periods 3 and 4 meet once every 12 ticks under NEED 2.
    {
        World w(5, 5);
        w.set(0, 2, Op::Source, E, 3);
        w.set(2, 0, Op::Source, S, 4);
        w.set(2, 2, Op::Meet, E, MeetSum, 4, 1);
        w.set(4, 2, Op::Note, E, 1);
        Sim sim(w);
        const auto notes = run(sim, 62);
        EQ(notes.size(), 5);
        for (size_t i = 0; i < notes.size(); ++i) EQ(notes[i].tick, 4 + 12 * i);
    }

    // Editing: the mode goes round, NEED toggles, X rotates.
    {
        World w(3, 3);
        w.set(1, 1, Op::Meet, E);
        Sim sim(w);
        CHECK(sim.apply_now(change(Field::Value, 1, 1, 7)));
        EQ(sim.world().at(1, 1).param, MeetDiff);
        CHECK(sim.apply_now(change(Field::Option, 1, 1, 1)));
        EQ(sim.world().at(1, 1).option, 1);
        CHECK(sim.apply_now(at(Edit::Rotate, 1, 1)));
        EQ(sim.world().at(1, 1).mount, S);
        CHECK(std::string(meet_mode_name(MeetDiff)) == "DIFF");
    }
}

void test_switch() {
    // Ports: data from behind; the value input is opposite the branch, like GATE.
    Cell c = make_cell(Op::Switch);
    CHECK(data_port(c, W) && !data_port(c, N) && !data_port(c, S) && !data_port(c, E));
    CHECK(value_port(c, N) && !value_port(c, S));
    c.option = 1;
    CHECK(value_port(c, S) && !value_port(c, N));
    EQ(branch_heading(c), N);

    // Authored position: forward, or the branch.
    {
        World w(5, 5);
        w.set(0, 2, Op::Source, E, 1);
        w.set(2, 2, Op::Switch, E, 0);
        Sim fwd(w);
        run(fwd, 3);
        CHECK(pulse_at(fwd, 2, 2, E) && !pulse_at(fwd, 2, 2, S));
        w.at(2, 2).param = 1;
        Sim branch(w);
        run(branch, 3);
        CHECK(pulse_at(branch, 2, 2, S) && !pulse_at(branch, 2, 2, E));
    }

    // A toggle and a data pulse on the same tick: the data takes the new way.
    // The value is irrelevant: a raw SOURCE 0 flips it.
    World w(5, 5);
    w.set(0, 2, Op::Source, E, 35);
    w.set(2, 0, Op::Source, S, 35); // reaches the north value input on tick 2
    w.set(2, 2, Op::Switch, E, 0);
    {
        Sim sim(w);
        run(sim, 3);
        EQ(sim.runtime(2, 2).param, 1);
        EQ(sim.world().at(2, 2).param, 0); // authored position unchanged
        CHECK(pulse_at(sim, 2, 2, S) && !pulse_at(sim, 2, 2, E));
        sim.panic(); // keeps live values
        EQ(sim.runtime(2, 2).param, 1);
        sim.reset(); // restores the authored position
        EQ(sim.runtime(2, 2).param, 0);
    }
    // ELSE L: the branch moves north and the value input south, so the
    // northern SOURCE now hits the branch side and is discarded.
    {
        World left = w;
        left.at(2, 2).option = 1;
        Sim sim(left);
        run(sim, 3);
        EQ(sim.runtime(2, 2).param, 0);
        CHECK(pulse_at(sim, 2, 2, E));
        left.set(2, 4, Op::Source, N, 35);
        Sim south(left);
        run(south, 3);
        EQ(south.runtime(2, 2).param, 1);
        CHECK(pulse_at(south, 2, 2, N));
    }
    // A toggle every tick alternates the route every tick.
    {
        World every(5, 5);
        every.set(0, 2, Op::Source, E, 1);
        every.set(2, 1, Op::Source, S, 1);
        every.set(2, 2, Op::Switch, E, 0);
        Sim sim(every);
        run(sim, 2);
        int last = -1;
        for (int t = 0; t < 10; ++t) {
            sim.step();
            const auto out = pulses_from(sim, 2, 2);
            EQ(out.size(), 1);
            if (out.size() != 1) continue;
            CHECK(out[0].heading == E || out[0].heading == S);
            CHECK(out[0].heading != last);
            last = out[0].heading;
        }
    }
    // Editing: L1/R1 set the authored and live position together.
    {
        Sim sim(w);
        CHECK(sim.apply_now(change(Field::Value, 2, 2, 5)));
        EQ(sim.world().at(2, 2).param, 1);
        EQ(sim.runtime(2, 2).param, 1);
        CHECK(sim.apply_now(change(Field::Value, 2, 2, -1)));
        EQ(sim.runtime(2, 2).param, 0);
        CHECK(sim.apply_now(change(Field::Option, 2, 2, 1)));
        CHECK(sim.apply_now(at(Edit::Rotate, 2, 2)));
    }
}

void test_new_machines() {
    // The load list: `first` is the default and `stress` last; `meet` plays its NEED 2 chord every
    // 12 ticks; both routes of `switch` play.
    const auto all = machines();
    CHECK(all.size() == 15 && all[0].name == "first" && all.back().name == "stress");
    {
        Sim sim(find_machine(all, "meet")->world);
        int hits = 0;
        uint64_t first = 0, last = 0;
        for (const NoteAt& n : run(sim, 120))
            if (n.note.part == Track4 && n.tick != last) {
                if (!hits++) first = n.tick;
                last = n.tick;
            }
        EQ(hits, 10);
        EQ(last - first, 12 * 9);
    }
    {
        Sim sim(find_machine(all, "switch")->world);
        std::set<int> channels;
        for (const NoteAt& n : run(sim, 200)) channels.insert(n.note.channel);
        CHECK((channels == std::set<int>{0, 2}));
    }
    // `rhythm`: only timbre pulses play, and the pattern rests on every fourth tick.
    {
        Sim sim(find_machine(all, "rhythm")->world);
        std::set<int> accents, pitches;
        for (const NoteAt& n : run(sim, 400)) {
            if (n.note.channel != 2) continue;
            accents.insert(n.note.timbre);
            pitches.insert(n.note.pitch);
        }
        CHECK((accents == std::set<int>{8, 16, 24}));
        EQ(pitches.size(), 8);
    }
    // `paint`: each note arrives together with the timbre made from its own pitch.
    {
        Sim sim(find_machine(all, "paint")->world);
        const auto notes = run(sim, 200);
        CHECK(notes.size() > 80);
        for (const NoteAt& n : notes) EQ(n.note.pitch, pitch(n.note.timbre / 5, 0, Scale::Minor, 4));
    }
    // The demos drop nothing and stay audible without clipping.
    for (const Machine& m : all) {
        if (m.name == "stress") continue;
        Sim sim(m.world);
        AudioEngine audio;
        audio.prepare(48000);
        uint32_t dropped = 0;
        float peak = 0;
        std::set<int> morph, harmo;
        for (int t = 0; t < 300; ++t) {
            const TickResult r = sim.step(true);
            dropped += r.dropped_pulses + r.dropped_notes;
            for (const Note& n : r.notes) morph.insert(n.morph), harmo.insert(n.harmo);
            CHECK(audio.submit(sim.world().sound, sim.world().bpm, sim.world().gate, &r));
            std::array<float, 1024> out{};
            for (int b = 0; b < 12; ++b) {
                audio.render(out.data(), 512);
                for (float s : out) peak = std::max(peak, std::abs(s));
            }
        }
        EQ(dropped, 0);
        CHECK(peak > 0.05f && peak < 0.95f);
        if (m.name == "morph") CHECK(morph.size() > 15);
        if (m.name == "harmo") CHECK(harmo.size() >= 6);
        if (m.name == "chord") CHECK(harmo.size() >= 4 && morph.size() > 8);
        if (m.name == "noise") CHECK(morph.size() > 8);
        if (m.name == "warp") CHECK(morph.size() > 5 && harmo.size() > 5);
        std::printf("demo %-8s peak %.2f\n", m.name.c_str(), static_cast<double>(peak));
    }
    for (const Machine& m : all) {
        World back;
        std::string err;
        CHECK(world_from_json(world_to_json(m.world), back, err));
        CHECK(world_to_json(back) == world_to_json(m.world));
    }
}

void test_nudge_and_emit() {
    // NUDGE wraps the sum into the parameter's range, without SET's 0 -> min rule.
    EQ(nudge_map(Op::Add, 30, 10), 4);
    EQ(nudge_map(Op::Add, 5, kTop), 4); // Z subtracts 1
    EQ(nudge_map(Op::Source, 4, 0), 4);
    EQ(nudge_map(Op::Source, kTop, 1), 1);

    // SOURCE emits its authored value.
    {
        World w(6, 3);
        w.set(0, 1, Op::Source, E, 4);
        w.set(2, 1, Op::Note, E, 1);
        Sim sim(w);
        CHECK(sim.apply_now(change(Field::Emit, 0, 1, 2)));
        EQ(sim.world().at(0, 1).emit.value, 2);
        const auto notes = run(sim, 3);
        EQ(notes.size(), 1);
        if (!notes.empty()) EQ(notes[0].note.pitch, pitch(2, 0, Scale::Minor, 4));
        CHECK(sim.apply_now(change(Field::Emit, 0, 1, 1000)));
        EQ(sim.world().at(0, 1).emit.value, kTop);
        CHECK(sim.apply_now(change(Field::Emit, 0, 1, -1000)));
        EQ(sim.world().at(0, 1).emit.value, 0);
        CHECK(!sim.apply_now(change(Field::Emit, 2, 1, 1))); // only SOURCE emits
    }

    // NUDGE accumulates: a SOURCE emitting 1 into ADD's side raises it by 1 each hit.
    World w(5, 5);
    w.set(0, 2, Op::Source, E, 4);
    w.set(2, 0, Op::Source, S, 4); // reaches the north value input on ticks 2, 6, 10...
    w.at(2, 0).emit = 1;
    w.set(2, 2, Op::Add, E, 0);
    w.at(2, 2).nudge = 1;
    {
        Sim sim(w);
        for (int hit = 1; hit <= 5; ++hit) {
            run(sim, 4);
            EQ(sim.runtime(2, 2).param, hit);
        }
        EQ(sim.world().at(2, 2).param, 0); // authored value unchanged
        sim.reset();
        EQ(sim.runtime(2, 2).param, 0);
        // The same patch under SET holds the value at 1.
        World set = w;
        set.at(2, 2).nudge = 0;
        Sim held(set);
        run(held, 20);
        EQ(held.runtime(2, 2).param, 1);
        // A raw 0 nudges nothing.
        World zero = w;
        zero.at(2, 0).emit = 0;
        Sim still(zero);
        run(still, 20);
        EQ(still.runtime(2, 2).param, 0);
    }
    // NUDGE keeps COUNT's counter below its live limit.
    {
        World c = w;
        c.set(2, 2, Op::Count, E, 3);
        c.at(2, 2).nudge = 1;
        c.at(2, 0).emit = kTop;
        Sim sim(c);
        for (int t = 0; t < 40; ++t) {
            sim.step();
            CHECK(sim.runtime(2, 2).counter < sim.runtime(2, 2).param);
        }
    }
    // Which operators take NUDGE.
    {
        World e(6, 1);
        e.set(0, 0, Op::Add);
        e.set(1, 0, Op::Switch);
        e.set(2, 0, Op::Note);
        e.set(3, 0, Op::Fork);
        e.set(4, 0, Op::Gate);
        e.set(5, 0, Op::Source);
        Sim sim(e);
        CHECK(sim.apply_now(change(Field::Side, 0, 0, 1)));
        EQ(sim.world().at(0, 0).nudge, 1);
        CHECK(!sim.apply_now(change(Field::Side, 1, 0, 1))); // SWITCH toggles instead
        CHECK(!sim.apply_now(change(Field::Side, 2, 0, 1)));
        CHECK(!sim.apply_now(change(Field::Side, 3, 0, 1)));
        CHECK(sim.apply_now(change(Field::Side, 4, 0, 1)));
        CHECK(sim.apply_now(change(Field::Side, 5, 0, 1)));
    }

    // An injection carries the chosen value.
    {
        World i(5, 3);
        i.set(3, 1, Op::Note, E, 1);
        Sim sim(i);
        Edit e = inject(1, 1, E);
        e.pulse = 9;
        CHECK(sim.queue(e));
        sim.step();
        CHECK(pulse_at(sim, 2, 1, E));
        const TickResult r = sim.step();
        EQ(r.notes.size(), 1);
        if (!r.notes.empty()) EQ(r.notes[0].pitch, pitch(9, 0, Scale::Minor, 4));
    }

    // Save: v7 round-trips both fields; v6 patches load with SET and emit 0;
    // a v7 patch without them is rejected.
    {
        World s2; // patches are 16x12 or 64x48
        s2.set(0, 2, Op::Source, E, 4);
        s2.set(2, 0, Op::Source, S, 4);
        s2.at(2, 0).emit = 1;
        s2.set(2, 2, Op::Add, E, 0);
        s2.at(2, 2).nudge = 1;
        s2.at(0, 2).emit = Signal(7, Color::Purple, true);
        s2.set(4, 4, Op::Gate, E, 2);
        World back;
        std::string err;
        const std::string json = world_to_json(s2);
        CHECK(world_from_json(json, back, err));
        CHECK(back.at(0, 2).emit == Signal(7, Color::Purple, true));
        CHECK(back.at(2, 0).emit == Signal(1));
        EQ(back.at(2, 2).nudge, 1);
        EQ(back.at(4, 4).nudge, 0);
        CHECK(world_to_json(back) == json);
        std::string v6 = json;
        v6 = legacy_json(v6, 6);
        CHECK(world_from_json(v6, back, err));
        CHECK(back.at(0, 2).emit == Signal(0));
        EQ(back.at(2, 2).nudge, 0);
        std::string missing = json;
        missing.replace(missing.find(", \"nudge\": 1"), 12, "");
        CHECK(!world_from_json(missing, back, err));
        std::string wide = json;
        wide.replace(wide.find("\"emit\": 7"), 9, "\"emit\": 36");
        CHECK(!world_from_json(wide, back, err));
    }
}

void test_drunk() {
    // Reflection keeps the walk inside 0..span-1.
    EQ(drunk_fold(-1, 8), 1);
    EQ(drunk_fold(8, 8), 6);
    EQ(drunk_fold(20, 8), 6);
    EQ(drunk_fold(-15, 8), 1);
    EQ(drunk_fold(5, 1), 0);
    EQ(drunk_start(8), 3);
    Cell d = make_cell(Op::Drunk);
    EQ(d.span, kSpanDefault);
    CHECK(data_port(d, W) && value_port(d, N) && value_port(d, S));

    // Each step moves at most N, the walk stays in its span, rides on the
    // incoming value, and visits the whole span.
    World w(5, 3);
    w.set(0, 1, Op::Source, E, 1);
    w.at(0, 1).emit = 10;
    w.set(1, 1, Op::Drunk, E, 2);
    Sim sim(w);
    EQ(sim.runtime(1, 1).counter, 3);
    int last = 3;
    std::set<int> seen;
    for (int t = 0; t < 400; ++t) {
        sim.step();
        const int pos = sim.runtime(1, 1).counter;
        CHECK(pos >= 0 && pos < 8);
        CHECK(std::abs(pos - last) <= 2);
        last = pos;
        seen.insert(pos);
        for (const Pulse& p : sim.pulses())
            if (p.x == 1 && p.y == 1) EQ(p.signal.value, 10 + pos);
    }
    EQ(seen.size(), 8);
    // Deterministic: the same world walks the same way.
    Sim a(w), b(w);
    uint64_t ha = 0, hb = 0;
    for (int t = 0; t < 200; ++t) {
        a.step();
        b.step();
        ha = ha * 31 + static_cast<uint64_t>(a.runtime(1, 1).counter);
        hb = hb * 31 + static_cast<uint64_t>(b.runtime(1, 1).counter);
    }
    EQ(ha, hb);
    // Reset returns to the middle; SPAN clamps and pulls the position in.
    sim.reset();
    EQ(sim.runtime(1, 1).counter, 3);
    CHECK(sim.apply_now(change(Field::Span, 1, 1, -100)));
    EQ(sim.world().at(1, 1).span, kSpanMin);
    EQ(sim.runtime(1, 1).counter, 0);
    CHECK(sim.apply_now(change(Field::Span, 1, 1, 100)));
    EQ(sim.world().at(1, 1).span, kSpanMax);
    CHECK(!sim.apply_now(change(Field::Span, 0, 1, 1)));
    // A side value sets STEP like any parameter.
    CHECK(sim.apply_now(change(Field::Value, 1, 1, 100)));
    EQ(sim.world().at(1, 1).param, kTop);

    // Save: span round-trips; before version 8 DRUNK is unknown.
    World s2;
    s2.set(3, 3, Op::Drunk, E, 5);
    s2.at(3, 3).span = 13;
    World back;
    std::string err;
    const std::string json = world_to_json(s2);
    CHECK(world_from_json(json, back, err));
    EQ(back.at(3, 3).span, 13);
    EQ(back.at(3, 3).param, 5);
    std::string old = json;
    old = legacy_json(old, 7);
    CHECK(!world_from_json(old, back, err));
    std::string wide = json;
    wide.replace(wide.find("\"span\": 13"), 10, "\"span\": 36");
    CHECK(!world_from_json(wide, back, err));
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

    // ADD Y (34) subtracts 2; below 0 it wraps to the top of the scale.
    World w = machine("melody").world;
    w.set(6, 3, Op::Add, E, 34);
    Sim neg(w);
    const auto n2 = run(neg, 6 + 2 * 7);
    const int expected_neg[] = {pitch(34, 0, Scale::Minor, 4), pitch(35, 0, Scale::Minor, 4), 60, 62, 63, 65, 67};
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
    CHECK(sim.apply_now(change(Field::Value, 0, 0, -1))); // period 4 -> 3 at tick 5
    for (int i = 0; i < 8; ++i) step();
    // Global phase: tick % period, not time since the change.
    CHECK((emits == std::vector<uint64_t>{0, 4, 6, 9, 12}));
    EQ(sim.world().at(0, 0).param, 3);

    // A value-0 pulse at SOURCE's side input selects the shortest period.
    World c(4, 4);
    c.set(1, 1, Op::Source, E, 4);
    c.set(1, 0, Op::Source, S, 35);
    Sim mod(c);
    for (int i = 0; i < 70; ++i) {
        mod.step();
        CHECK(pulse_at(mod, 1, 1, E));
    }
    EQ(mod.runtime(1, 1).param, 1);
    EQ(mod.world().at(1, 1).param, 4); // modulation never changes authored value
    EQ(mod.runtime(1, 1).control_tick, 36); // source fires again at tick 35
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

    Sim edited(w);
    auto before = ticks(run(edited, 7)); // hits 1..6
    EQ(edited.runtime(1, 0).hits, 6);
    CHECK(edited.apply_now(change(Field::Value, 1, 0, -1))); // N 4 -> 3, count retained
    auto after = ticks(run(edited, 10));
    CHECK((before == std::vector<uint64_t>{5}));
    CHECK((after == std::vector<uint64_t>{10, 13, 16}));
}

void test_ports_and_simultaneous_control() {
    World w(4, 4);
    w.set(0, 1, Op::Source, E, 35); // data into ADD's W side
    w.set(1, 0, Op::Source, S, 35); // value into ADD's N side
    w.set(1, 2, Op::Source, N, 35); // value into ADD's S side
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
    both.set(0, 2, Op::Source, E, 35);
    both.set(2, 0, Op::Source, S, 35);
    both.set(2, 1, Op::Add, S, 2);
    both.set(2, 4, Op::Source, N, 35);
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
    CHECK(!e.apply_now(change(Field::Value, 0, 0, 1))); // TURN has no value
    CHECK(e.apply_now(at(Edit::Rotate, 1, 0)));
    EQ(e.world().at(1, 0).mount, S);
    EQ(e.world().at(1, 0).param, 0);
    CHECK(e.apply_now(change(Field::Value, 1, 0, 1)));
    EQ(e.world().at(1, 0).param, 1);
    CHECK(e.apply_now(at(Edit::Rotate, 2, 0)));
    EQ(e.world().at(2, 0).mount, S);
    CHECK(e.apply_now(change(Field::Value, 2, 0, 1))); // params clamp
    EQ(e.world().at(2, 0).param, 9);
    CHECK(e.apply_now(change(Field::Value, 2, 0, 100)));
    EQ(e.world().at(2, 0).param, kTop);
}

void test_turn_ports() {
    // Data from any side but the arrow; the last arrival in N/E/S/W order wins.
    World w(5, 5);
    w.set(0, 2, Op::Source, E, 35);
    w.set(1, 2, Op::Add, E, 5); // arrives from W with 5
    w.set(2, 0, Op::Source, S, 35);
    w.set(2, 1, Op::Add, S, 7); // arrives from N with 7
    w.set(2, 2, Op::Turn, E);
    Sim sim(w);
    run(sim, 3);
    int out = 0;
    for (const Pulse& p : sim.pulses())
        if (p.x == 2 && p.y == 2) {
            ++out;
            EQ(p.heading, E);
            EQ(p.signal.value, 5);
        }
    EQ(out, 1);
    EQ(sim.runtime(2, 2).control_tick, UINT64_MAX); // no value inputs
    EQ(sim.runtime(2, 2).param, 0);

    // A pulse entering through the arrow is dropped.
    World front(3, 1);
    front.set(0, 0, Op::Source, E, 35);
    front.set(1, 0, Op::Turn, W);
    Sim blocked(front);
    run(blocked, 2);
    CHECK(!pulse_at(blocked, 1, 0));

    // A side arrival turns.
    World side(3, 3);
    side.set(1, 0, Op::Source, S, 35);
    side.set(1, 1, Op::Turn, W);
    Sim turned(side);
    run(turned, 2);
    CHECK(pulse_at(turned, 1, 1, W));
}

void test_output_ports() {
    // Every side plays; PASS keeps each pulse's own heading.
    World w(3, 3);
    w.set(1, 0, Op::Source, S, 35);
    w.set(0, 1, Op::Source, E, 35);
    w.set(1, 1, Op::Note, E, 1);
    Sim pass(w);
    run(pass, 2);
    CHECK(pulse_at(pass, 1, 1, S));
    CHECK(pulse_at(pass, 1, 1, E));
    EQ(pass.runtime(1, 1).active_tick, 1);
    CHECK(!pass.apply_now(at(Edit::Rotate, 1, 1))); // no direction

    // KEEP plays and absorbs.
    CHECK(pass.apply_now(change(Field::Option, 1, 1, 1)));
    EQ(pass.world().at(1, 1).option, 1);
    Sim keep(pass.world());
    const auto notes = run(keep, 2);
    EQ(notes.size(), 1u); // both arrivals request C4 on ch 1: deduplicated
    CHECK(!pulse_at(keep, 1, 1));
    CHECK(!keep.apply_now(change(Field::Option, 0, 1, 1))); // SOURCE has no option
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
            if (p.heading == E) high += p.signal.value >= 4;
            else if (p.heading == S) low += p.signal.value < 4;
            else CHECK(false);
        }
    }
    EQ(high, 18); // 38 values 0..7 reach the gate: 4 cycles + 0..5
    EQ(low, 20);

    // The value input is the side opposite the branch; the branch side is not one.
    World v(5, 5);
    v.set(0, 2, Op::Source, E, 35);
    v.set(2, 0, Op::Source, S, 35); // N side: sets the threshold to 0
    v.set(2, 4, Op::Source, N, 35); // S side, where the branch leaves: dropped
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
    auto passed = [](int chance) {
        World w(3, 1);
        w.set(0, 0, Op::Source, E, 1);
        w.set(1, 0, Op::Chance, E, chance);
        Sim sim(w);
        int n = 0;
        for (int t = 0; t < 1001; ++t) {
            sim.step();
            n += pulse_at(sim, 1, 0, E);
        }
        return n;
    };
    EQ(passed(0), 0);
    EQ(passed(kTop), 1000);
    const int half = passed(18);
    CHECK(half > 440 && half < 590);
    EQ(passed(18), half); // same seed, same draws
}

void test_delay() {
    World w(3, 1);
    w.set(0, 0, Op::Source, E, 35);
    w.set(1, 0, Op::Delay, E, 3);
    w.set(2, 0, Op::Note, E, 1);
    Sim sim(w);
    const auto notes = run(sim, 10);
    EQ(notes.size(), 1u);
    if (!notes.empty()) EQ(notes[0].tick, 5); // 2 without the delay

    // A steady stream into DELAY Z holds 35 pulses and drops none.
    World full(3, 1);
    full.set(0, 0, Op::Source, E, 1);
    full.set(1, 0, Op::Delay, E, kTop);
    Sim held(full);
    uint32_t dropped = 0;
    for (int t = 0; t < 100; ++t) dropped += held.step().dropped_pulses;
    EQ(held.runtime(1, 0).held_count, kTop);
    EQ(dropped, 0);

    // Shortening the delay never releases two pulses in one tick.
    CHECK(held.apply_now(change(Field::Value, 1, 0, -34)));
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
    // Arithmetic wraps on the 0-Z scale.
    World w(6, 2);
    w.set(0, 0, Op::Source, E, 35);
    w.set(1, 0, Op::Add, E, 35);
    w.set(2, 0, Op::Add, E, 3);   // 38 -> 2
    w.set(3, 0, Op::Mult, E, 20); // 40 -> 4
    w.set(4, 0, Op::Add, E, 35);  // Z subtracts 1
    w.set(5, 0, Op::Note, E, 1);
    Sim sim(w);
    run(sim, 6);
    EQ(sim.runtime(5, 0).last_input.value, 3);
}

// One signal through one operator at (1, 0).
Signal through(const Signal& in, Op op, int param = INT32_MIN) {
    World w(3, 1);
    w.set(0, 0, Op::Source, E, 35);
    w.at(0, 0).emit = in;
    w.set(1, 0, op, E, param);
    Sim sim(w);
    run(sim, op == Op::Delay ? 3 : 2);
    const auto out = pulses_from(sim, 1, 0);
    EQ(out.size(), 1);
    return out.empty() ? Signal(-1) : out[0].signal;
}

// A NOTE at (2, 2) with a one-shot SOURCE on each chosen side, all arriving on tick 2.
World note_cross(const std::vector<std::pair<int, Signal>>& in) {
    World w(5, 5);
    w.set(2, 2, Op::Note, E, 1);
    for (const auto& [side, signal] : in) {
        const int x = side == E ? 4 : side == W ? 0 : 2, y = side == S ? 4 : side == N ? 0 : 2;
        w.set(x, y, Op::Source, opposite(side), 35);
        w.at(x, y).emit = signal;
    }
    return w;
}

void test_signals() {
    // Operators change the value and keep the color and the fill.
    for (int c = 0; c < kColorCount; ++c)
        for (bool trig : {false, true}) {
            const Color color = static_cast<Color>(c);
            const Signal in(7, color, trig);
            CHECK(through(in, Op::Add, 5) == Signal(12, color, trig));
            CHECK(through(in, Op::Mult, 2) == Signal(14, color, trig));
            CHECK(through(in, Op::Mod, 4) == Signal(3, color, trig));
            CHECK(through(in, Op::Count, 4) == Signal(0, color, trig));
            for (Op op : {Op::Random, Op::Drunk}) CHECK(through(in, op, 5).with(7) == in);
            CHECK(through(in, Op::Every, 1) == in && through(in, Op::Chance, kTop) == in && through(in, Op::Switch, 0) == in);
            CHECK(through(in, Op::Turn) == in && through(in, Op::Gate, 7) == in && through(in, Op::Meet, MeetSum) == in);
            CHECK(through(in, Op::Delay, 1) == in && through(in, Op::Control, 1) == in);
            // Painters change the color only, and BEAT the trig only.
            for (Op op : {Op::Paint, Op::Sort}) CHECK(through(in, op).trig == trig && through(in, op).value == 7);
            CHECK(through(in, Op::Paint) == Signal(7, Color::Purple, trig));
            CHECK(through(in, Op::Paint, static_cast<int>(Color::Yellow)) == Signal(7, Color::Yellow, trig));
            CHECK(through(in, Op::Cycle) == Signal(7, Color::Green, trig) && through(in, Op::Splash, 1) == Signal(7, Color::Green, trig));
            CHECK(through(in, Op::Beat) == Signal(7, color, true));
        }

    // Defaults: pitch plays, the others only set.
    CHECK(Signal(3).trig && !Signal(3, Color::Purple).trig && !Signal(3, Color::Blue).trig && !Signal(3, Color::Yellow).trig);

    const auto notes_of = [](const World& w) {
        Sim sim(w);
        std::vector<Note> out;
        for (const NoteAt& n : run(sim, 3)) out.push_back(n.note);
        return out;
    };
    const int middle = pitch(0, 0, Scale::Minor, 4);
    // A NOTE takes any color from any side. Outlines never play.
    for (int side = 0; side < 4; ++side) {
        CHECK(notes_of(note_cross({{side, Signal(5)}})).size() == 1);
        CHECK(notes_of(note_cross({{side, Signal(5, Color::Green, false)}})).empty());
        CHECK(notes_of(note_cross({{side, Signal(5, Color::Purple)}})).empty());
        CHECK(notes_of(note_cross({{side, Signal(5, Color::Purple)}})).empty());
        const auto accent = notes_of(note_cross({{side, Signal(5, Color::Purple, true)}}));
        CHECK(accent.size() == 1 && accent[0].timbre == 5 && accent[0].pitch == middle && accent[0].morph == kUnset);
    }
    // All that arrives together shapes one note, whatever the sides.
    for (int turn = 0; turn < 4; ++turn) {
        const auto n = notes_of(note_cross({{turn, Signal(4)}, {(turn + 1) & 3, Signal(20, Color::Blue, true)},
                                            {(turn + 2) & 3, Signal(30, Color::Yellow)}}));
        CHECK(n.size() == 1);
        if (n.size() == 1) {
            EQ(n[0].pitch, pitch(4, 0, Scale::Minor, 4));
            EQ(n[0].morph, 20);
            EQ(n[0].harmo, 30);
        }
    }
    // Two filled pitches still play two notes.
    EQ(notes_of(note_cross({{W, Signal(1)}, {N, Signal(3)}})).size(), 2);
    // Every pulse goes on, whatever its color.
    {
        Sim sim(note_cross({{W, Signal(4)}, {N, Signal(0, Color::Purple)}}));
        EQ(run(sim, 3).size(), 1);
        CHECK(pulse_at(sim, 2, 2, E) && pulse_at(sim, 2, 2, S));
    }
    // PAINT's side picks the color, going round; the trig stays as set.
    for (int v : {0, 1, 2, 3, 4, 7, 35}) {
        World w(3, 3);
        w.set(1, 0, Op::Source, S, 35);
        w.at(1, 0).emit = Signal(v, Color::Blue);
        w.set(0, 1, Op::Source, E, 35);
        w.at(0, 1).emit = Signal(9);
        w.set(1, 1, Op::Paint, E);
        Sim sim(w);
        run(sim, 2);
        const auto out = pulses_from(sim, 1, 1);
        CHECK(out.size() == 1 && out[0].signal == Signal(9, static_cast<Color>(v % kColorCount), true));
        CHECK(sim.world().at(1, 1).param == static_cast<int>(Color::Purple)); // only the live color moved
    }
    // Set values are held for later notes, until Stop.
    {
        World w(6, 3);
        w.set(0, 1, Op::Source, E, 4);
        w.set(5, 1, Op::Note, E, 1);
        Sim sim(w);
        Edit e = inject(5, 0, S);
        e.pulse = Signal(9, Color::Purple);
        CHECK(sim.queue(e));
        const auto notes = run(sim, 20);
        EQ(notes.size(), 4);
        for (const NoteAt& n : notes) EQ(n.note.timbre, 9);
        sim.reset();
        EQ(sim.runtime(5, 1).timbre, kUnset);
    }
    // On other blocks any color sets the number from the side, filled or not.
    for (bool trig : {false, true}) {
        World w(3, 3);
        w.set(1, 0, Op::Source, S, 35);
        w.at(1, 0).emit = Signal(9, Color::Purple, trig);
        w.set(1, 1, Op::Add, E, 1);
        Sim sim(w);
        run(sim, 2);
        EQ(sim.runtime(1, 1).param, 9);
        CHECK(pulses_from(sim, 1, 1).empty());
    }
    // MEET keeps the color of the pulse from behind.
    {
        World w = note_cross({{N, Signal(3, Color::Purple)}, {W, Signal(5, Color::Purple, true)}});
        w.set(2, 2, Op::Meet, E, MeetSum);
        Sim sim(w);
        run(sim, 3);
        const auto out = pulses_from(sim, 2, 2);
        CHECK(out.size() == 1 && out[0].signal == Signal(8, Color::Purple, true));
    }
    // CONTROL spreads 0-Z over the setting.
    {
        World w(3, 1);
        w.set(0, 0, Op::Source, E, 35);
        w.at(0, 0).emit = Signal(kTop, Color::Purple);
        w.control(1, 0, E, ReverbDecay, Color::Purple);
        Sim sim(w);
        sim.step();
        EQ(sim.step().controls[ReverbDecay], kReverbFreeze);
    }

    // Editing: a new color brings its own fill, which can then be changed.
    {
        World w(3, 1);
        w.set(0, 0, Op::Source);
        w.set(1, 0, Op::Paint);
        w.set(2, 0, Op::Add);
        Sim sim(w);
        CHECK(sim.apply_now(change(Field::Color, 0, 0, 1)));
        CHECK(sim.world().at(0, 0).emit == Signal(0, Color::Purple, false));
        CHECK(sim.apply_now(change(Field::Trig, 0, 0, 1)));
        CHECK(sim.world().at(0, 0).emit == Signal(0, Color::Purple, true));
        CHECK(sim.apply_now(change(Field::Color, 0, 0, -1)));
        CHECK(sim.world().at(0, 0).emit == Signal(0));
        CHECK(sim.apply_now(change(Field::Value, 1, 0, kColorCount - 1))); // PAINT's colors go round
        EQ(sim.world().at(1, 0).param, static_cast<int>(Color::Green));
        CHECK(sim.apply_now(change(Field::Value, 1, 0, 1)) && sim.apply_now(at(Edit::Rotate, 1, 0)));
        CHECK(!sim.apply_now(change(Field::Emit, 1, 0, 1)));
        CHECK(!sim.apply_now(change(Field::Color, 2, 0, 1)) && !sim.apply_now(change(Field::Trig, 2, 0, 1)));
    }

    // Saves keep color and fill.
    {
        World w;
        w.set(0, 0, Op::Source, E, 4);
        w.at(0, 0).emit = Signal(9, Color::Purple, true);
        w.set(2, 0, Op::Paint, S);
        w.at(2, 0).param = static_cast<int>(Color::Yellow);
        w.at(2, 0).fill = MakeSilent;
        World back;
        std::string err;
        int version = 0;
        const std::string json = world_to_json(w);
        CHECK(world_from_json(json, back, err, &version));
        EQ(version, kWorldFormatVersion);
        CHECK(world_to_json(back) == json);
        CHECK(back.at(0, 0).emit == w.at(0, 0).emit && back.at(2, 0).fill == MakeSilent && back.at(2, 0).param == w.at(2, 0).param);
        std::string bad = json;
        bad.replace(bad.find("\"color\": 1"), 10, "\"color\": 6");
        CHECK(!world_from_json(bad, back, err));
    }
    // Format 11: five controls per part, and colors PITCH, LOUDNESS, TIMBRE.
    {
        World w;
        w.sound.parts[Track1].timbre = 72;
        w.set(0, 0, Op::Control);
        w.set(1, 0, Op::Source, E, 4);
        w.at(1, 0).emit = Signal(5, static_cast<Color>(2), true);
        w.set(2, 0, Op::Paint, E, 1);
        std::string json = with_version(world_to_json(w), 11);
        json.replace(json.find("\"fill\": 0"), 9, "\"color\": 1, \"trig\": 0");
        const std::string param = "\"param\": 0"; // the CONTROL is the first cell
        json.replace(json.find(param), param.size(), "\"param\": " + std::to_string(kFxTargetCount + 3 * 5 + 1));
        World back;
        std::string err;
        CHECK(world_from_json(json, back, err));
        expect_control(back, 0, 0, part_control(Track4, Pan));
        CHECK(back.at(1, 0).emit == Signal(5, Color::Purple, true));
        EQ(back.at(2, 0).param, static_cast<int>(Color::Purple));
        EQ(back.sound.parts[Track1].timbre, 72);
        EQ(back.sound.parts[Track2].harmo, SoundSettings{}.parts[Track2].harmo);
    }
    // Format 10 (four values per pulse) keeps the pitch path and drops the rest.
    {
        std::string json = with_version(world_to_json(World()), 10);
        const std::string cell = R"({"x": %, "y": 0, "op": "@", "mount": "E", "param": 4, "octave": 4, "option": 0#})";
        const auto make = [&](int x, const std::string& op, const std::string& more) {
            std::string c = cell;
            c.replace(c.find('%'), 1, std::to_string(x));
            c.replace(c.find('@'), 1, op);
            c.replace(c.find('#'), 1, more);
            return c;
        };
        std::string patch = make(3, "PATCH", R"(, "on": 1, "from": 0)");
        patch.replace(patch.find("\"param\": 4"), 10, "\"param\": 0");
        const std::string cells = make(0, "SOURCE", R"(, "emit": "7A.Z", "nudge": 0)") + "," + make(1, "ADD", R"(, "on": 0, "nudge": 0)") + "," +
                                  make(2, "RANDOM", R"(, "on": 1, "nudge": 0)") + "," + patch + "," +
                                  make(4, "NOTE", R"(, "part": 1, "length": 0, "extra": 5)");
        json.replace(json.find("\"cells\": ["), 10, "\"cells\": [" + cells);
        World back;
        std::string err;
        CHECK(world_from_json(json, back, err));
        CHECK(back.at(0, 0).emit == Signal(7));
        CHECK(back.at(1, 0).op == Op::Add && back.at(2, 0).op == Op::Empty && back.at(3, 0).op == Op::Empty);
        CHECK(back.at(4, 0).op == Op::Note);
    }
    {
        const auto old = [](const char* op, int param, const char* more) {
            const std::string cell = std::string("{\"x\": 0, \"y\": 0, \"op\": \"") + op + "\", \"mount\": \"E\", \"param\": " +
                                     std::to_string(param) + ", \"octave\": 4, \"option\": 0, \"nudge\": 0" + more + "}";
            std::string json = world_to_json(World());
            json = legacy_json(json, 8);
            json.replace(json.find("\"cells\": ["), 10, "\"cells\": [" + cell);
            World out;
            std::string err;
            int version = 0;
            CHECK(world_from_json(json, out, err, &version));
            EQ(version, 8);
            return out.at(0, 0);
        };
        EQ(old("COUNT", 128, "").param, kTop);
        EQ(old("ADD", -3, "").param, 33);
        EQ(old("CHANCE", 50, "").param, 18);
        EQ(old("CHANCE", 100, "").param, kTop);
        CHECK(old("SOURCE", 64, ", \"emit\": -1").emit == Signal(kTop));
        EQ(old("SOURCE", 64, ", \"emit\": 5").param, kTop);
    }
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
    w.set(1, 0, Op::Count, E, 35);
    Sim sim(w);
    for (int i = 0; i < 35; ++i) sim.step(); // 34 hits
    EQ(sim.runtime(1, 0).counter, 34);
    sim.step();
    EQ(sim.runtime(1, 0).counter, 0);
    bool saw = false;
    for (const Pulse& p : sim.pulses())
        if (p.x == 1 && p.y == 0) saw = p.signal.value == 34;
    CHECK(saw);
    CHECK(sim.apply_now(change(Field::Value, 1, 0, -27))); // limit 8
    for (int i = 0; i < 8; ++i) sim.step();
    EQ(sim.runtime(1, 0).counter, 0);
    EQ(sim.world().at(1, 0).param, 8);

    World mod(3, 4);
    mod.set(1, 0, Op::Source, S, 35);
    mod.set(1, 1, Op::Add, S, 8);
    mod.set(1, 2, Op::Count, E, 30);
    Sim controlled(mod);
    run(controlled, 3);
    EQ(controlled.runtime(1, 2).param, 8);
    EQ(controlled.world().at(1, 2).param, 30);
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
        w.set(0, r, Op::Source, E, 35);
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
        if (t == 100) sim.queue(change(Field::Value, 5, 3, 3)); // RANDOM 8 -> 11
        if (t == 900) sim.queue(change(Field::Option, 5, 6, 1));   // GATE else L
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
        w.set(0, y, Op::Source, E, 35);
        w.set(1, y, Op::Add, E, y == 0 ? 35 : 18);
        w.control(2, y, E, DelayFeedback);
        w.set(3, y, Op::Note, E, 1);
    }
    w.set(0, 2, Op::Source, E, 35);
    w.set(1, 2, Op::Note, E, 1);
    w.set(0, 3, Op::Source, E, 35);
    w.set(1, 3, Op::Note, E, 1);
    Sim sim(w);
    CHECK(sim.apply_now(change(Field::Track, 1, 3, 1)));
    CHECK(sim.apply_now(change(Field::Length, 1, 3, -1)));
    World edited = sim.world();
    Sim midi(edited);
    sim.step(true);
    midi.step();
    const TickResult audio_tick = sim.step(true);
    const TickResult midi_tick = midi.step();
    EQ(audio_tick.notes.size(), 2);
    EQ(midi_tick.notes.size(), 1);
    if (audio_tick.notes.size() == 2) {
        CHECK(audio_tick.notes[0].part == Track1);
        CHECK(audio_tick.notes[1].part == Track2);
        EQ(audio_tick.notes[1].length, 32);
    }
    const TickResult fx_tick = sim.step(true);
    EQ(fx_tick.controls[DelayFeedback], 50); // last row wins; I is the middle
    EQ(fx_tick.controls[ReverbLevel], -1);
    CHECK(pulse_at(sim, 2, 0, E));
    const TickResult next = sim.step(true);
    EQ(next.notes.size(), 2);
    if (next.notes.size() == 2) {
        EQ(next.notes[0].pitch, pitch(35, w.root, w.scale, 4));
        EQ(next.notes[1].pitch, pitch(18, w.root, w.scale, 4));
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
    CHECK(w.at(15, 11).op == Op::Note && w.at(15, 11).part == Track2);
    EQ(w.at(15, 11).length, 16);
    EQ(w.at(15, 11).option, 1);
    CHECK(w.at(16, 11).op == Op::Empty && w.at(15, 12).op == Op::Empty);
    CHECK(world_to_json(expand_map(w)) == world_to_json(w));

    w.set(0, 0, Op::Source, E, 35);
    w.set(1, 0, Op::Add, E, 7);
    w.set(18, 0, Op::Note, E, 1);
    w.set(63, 0, Op::Turn, S);
    w.control(63, 16, S, DelayFeedback);
    w.control(63, 17, S, part_control(Track2, Pan));
    w.set(63, 47, Op::Note, S, 3);
    Sim sim(w);
    for (int t = 0; t <= 111; ++t) {
        const TickResult r = sim.step(true);
        if (t == 16 || t == 32 || t == 48) CHECK(pulse_at(sim, t, 0, E));
        if (t == 75 || t == 87 || t == 99) CHECK(pulse_at(sim, 63, t - 63, S));
        if (t == 79) EQ(r.controls[DelayFeedback], digit_percent(7));
        if (t == 80) EQ(r.controls[part_control(Track2, Pan)], digit_percent(7));
        if (t == 18 || t == 110) {
            EQ(r.notes.size(), 1);
            if (!r.notes.empty()) {
                CHECK(r.notes[0].part == (t == 18 ? Track1 : Track2));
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
        if (t == 6) CHECK(r.notes.size() == 1 && r.notes[0].part == Track2);
        if (t == 55) EQ(r.controls[DelayFeedback], digit_percent(7));
        if (t == 61) EQ(r.controls[part_control(Track1, Pan)], digit_percent(7));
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
        hit.notes = {{0, 57, part, 32}};
        for (int engine = 0; engine < kEngineCount; ++engine) {
            dry.parts[part].engine = static_cast<uint8_t>(engine);
            audio.silence(true);
            CHECK(audio.submit(dry, 120, 50, &hit));
            CHECK(render_peak(audio, 35) > 0.003f);
        }
    }
    for (PartSettings& p : dry.parts) p.engine = Fm;

    // No DECAY makes an engine vanish, whatever the note's length, and notes
    // repeated at one pitch are all heard.
    for (int engine = 0; engine < kEngineCount; ++engine) {
        SoundSettings one = dry;
        one.parts[Track1].engine = static_cast<uint8_t>(engine);
        default_macros(one.parts[Track1]);
        const auto peak = [&](int decay, int length, int times) {
            one.parts[Track1].decay = static_cast<uint8_t>(decay);
            audio.silence(true);
            CHECK(audio.submit(one, 120, 50, nullptr));
            render_peak(audio, 12); // the mixer fades in
            float quietest = 9;
            for (int k = 0; k < times; ++k) {
                hit.notes = {{0, 69, Track1, static_cast<uint8_t>(length)}};
                CHECK(audio.submit(one, 120, 50, &hit));
                const float p = render_peak(audio, times > 1 ? 12 : 150);
                if (k || times == 1) quietest = std::min(quietest, p);
            }
            return quietest;
        };
        const float usual = peak(50, 0, 1);
        for (int decay = 0; decay <= 100; decay += 10) {
            CHECK(peak(decay, 0, 1) > usual * 0.25f);
            if (decay <= 30) CHECK(peak(decay, 4, 8) > usual * 0.25f);
        }
        if (engine == Chord || engine == Noise) CHECK(peak(100, 1, 16) > 0.01f);
    }

    // At 120 BPM the inherited 10% gate is 600 samples at 48 kHz.
    hit.notes = {{0, 57, Track3, 0}};
    audio.silence(true);
    CHECK(audio.submit(dry, 120, 10, &hit));
    render_peak(audio, 50); // over by now
    const float short_gate = render_peak(audio, 20);
    hit.notes[0].length = 8;
    audio.silence(true);
    CHECK(audio.submit(dry, 120, 10, &hit));
    render_peak(audio, 50);
    CHECK(render_peak(audio, 20) > short_gate * 5);

    SoundSettings wet = dry;
    wet.parts[Track1].delay = 100;
    hit.notes = {{0, 57, Track1, 0}};
    audio.silence(true);
    CHECK(audio.submit(wet, 120, 10, &hit));
    CHECK(render_peak(audio, 10) > 0.003f);
    audio.silence(false);
    render_peak(audio, 25);
    CHECK(render_peak(audio, 8) > 0.003f); // dotted eighth echo at 375 ms
    audio.silence(true);
    CHECK(render_peak(audio, 45) == 0);

    wet.parts[Track1].delay = 0;
    wet.parts[Track1].reverb = 100;
    wet.fx[ReverbLevel] = 100;
    CHECK(audio.submit(wet, 120, 10, &hit));
    render_peak(audio, 30);
    const float room_tail = render_peak(audio, 12);
    wet.fx[ReverbLevel] = 0;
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

// Peak of each channel over the next `blocks` blocks of 512 frames.
std::array<float, 2> render_sides(AudioEngine& audio, int blocks) {
    std::array<float, 1024> stereo{};
    std::array<float, 2> peak{};
    for (int i = 0; i < blocks; ++i) {
        audio.render(stereo.data(), stereo.size() / 2);
        for (size_t k = 0; k < stereo.size(); ++k) peak[k % 2] = std::max(peak[k % 2], std::abs(stereo[k]));
    }
    return peak;
}

// CYCLE, SPLASH, SORT and BEAT (ADR 0010, step 2), and PAINT's TRIG.
void test_painters() {
    // What leaves a block at (2, 1), one pulse per tick from behind.
    const auto stream = [](const Cell& block, int ticks, Signal in = Signal(7)) {
        World w(4, 3);
        w.set(0, 1, Op::Source, E, 1);
        w.at(0, 1).emit = in;
        w.at(2, 1) = block;
        w.seed = 5;
        Sim sim(w);
        std::vector<Pulse> out;
        sim.step();
        sim.step();
        for (int i = 0; i < ticks; ++i) {
            sim.step();
            for (const Pulse& p : sim.pulses())
                if (p.x == 2 && p.y == 1) out.push_back(p);
        }
        return out;
    };
    {
        Cell c = make_cell(Op::Cycle);
        c.param = 4;
        c.emit.color = Color::Red; // red pink green purple, round the end
        const auto out = stream(c, 9, Signal(7, Color::Blue, false));
        CHECK(out.size() == 9);
        for (size_t i = 0; i < out.size(); ++i) CHECK(out[i].signal == Signal(7, static_cast<Color>((4 + i % 4) % 6), false));
    }
    {
        Cell c = make_cell(Op::Splash);
        c.param = 3;
        c.emit.color = Color::Purple;
        std::array<int, kColorCount> seen{};
        for (const Pulse& p : stream(c, 600)) ++seen[static_cast<size_t>(p.signal.color)];
        CHECK(seen[0] == 0 && seen[4] == 0 && seen[5] == 0);
        for (int i = 1; i < 4; ++i) CHECK(seen[static_cast<size_t>(i)] > 150);
    }
    for (int option : {0, 1}) {
        Cell c = make_cell(Op::Sort);
        c.option = static_cast<uint8_t>(option);
        for (int color = 0; color < kColorCount; ++color) {
            const auto out = stream(c, 1, Signal(7, static_cast<Color>(color)));
            CHECK(out.size() == 1 && out[0].heading == (color == 1 ? (option ? N : S) : E));
        }
        CHECK(value_port(c, option ? S : N) && !value_port(c, option ? N : S));
    }
    const auto beat = [&](int steps, int hits) {
        Cell c = make_cell(Op::Beat);
        c.param = steps;
        c.span = static_cast<uint8_t>(hits);
        std::string s;
        for (const Pulse& p : stream(c, 2 * steps, Signal(7, Color::Purple, false))) {
            CHECK(p.signal.value == 7 && p.signal.color == Color::Purple);
            s += p.signal.trig ? 'x' : '.';
        }
        CHECK(s.substr(0, s.size() / 2) == s.substr(s.size() / 2));
        return s.substr(0, s.size() / 2);
    };
    CHECK(beat(4, 1) == "x...");
    CHECK(beat(8, 3) == "x..x..x.");
    CHECK(beat(4, 9) == "xxxx");
    for (int steps = 1; steps <= kTop; ++steps)
        for (int hits = 1; hits <= steps; ++hits) {
            const std::string s = beat(steps, hits);
            CHECK(s[0] == 'x' && std::count(s.begin(), s.end(), 'x') == hits);
        }
    for (bool trig : {false, true})
        for (int fill = 0; fill < kPaintTrigCount; ++fill) {
            Cell c = make_cell(Op::Paint);
            c.fill = static_cast<uint8_t>(fill);
            const auto out = stream(c, 1, Signal(7, Color::Green, trig));
            CHECK(out.size() == 1 && out[0].signal.trig == (fill == KeepTrig ? trig : fill == MakePlay));
        }
    // A limit that shrinks keeps the position inside it.
    for (Op op : {Op::Cycle, Op::Beat}) {
        World w(4, 1);
        w.set(0, 0, Op::Source, E, 1);
        w.set(1, 0, op, E, 6);
        Sim sim(w);
        for (int i = 0; i < 6; ++i) sim.step();
        EQ(sim.runtime(1, 0).counter, 5);
        CHECK(sim.apply_now(change(Field::Value, 1, 0, -3)));
        EQ(sim.runtime(1, 0).counter, 2);
    }
    // Saved and back; the last format's PAINT kept its trig in another field.
    {
        World w;
        w.set(0, 0, Op::Cycle, S, 5);
        w.at(0, 0).emit.color = Color::Pink;
        w.set(1, 0, Op::Splash, E, 2);
        w.at(1, 0).emit.color = Color::Blue;
        w.set(2, 0, Op::Sort, W, 4);
        w.at(2, 0).option = 1;
        w.set(3, 0, Op::Beat, N, 16);
        w.at(3, 0).span = 5;
        World back;
        std::string err;
        const std::string json = world_to_json(w);
        CHECK(world_from_json(json, back, err) && world_to_json(back) == json);
        EQ(back.at(3, 0).span, 5);
        CHECK(back.at(0, 0).emit.color == Color::Pink && back.at(2, 0).option == 1);
        CHECK(!world_from_json(with_version(json, 13), back, err));
        World paint;
        paint.set(0, 0, Op::Paint, E, 4);
        for (int trig : {0, 1}) {
            std::string old = with_version(world_to_json(paint), 13);
            old.replace(old.find("\"fill\": 0"), 9, "\"color\": 4, \"trig\": " + std::to_string(trig));
            CHECK(world_from_json(old, back, err));
            EQ(back.at(0, 0).fill, trig ? MakePlay : MakeSilent);
            EQ(back.at(0, 0).param, 4);
        }
    }
}

// Settings that listen to colors (ADR 0010).
void test_settings() {
    const auto first_note = [](World w) {
        Sim sim(std::move(w));
        const auto notes = run(sim, 4);
        CHECK(notes.size() == 1);
        return notes.empty() ? Note{} : notes[0].note;
    };
    // A new NOTE: one color per sound setting.
    {
        const auto with = [&](Color c) { return first_note(note_cross({{W, Signal(0)}, {N, Signal(20, c)}})); };
        EQ(with(Color::Purple).timbre, 20);
        EQ(with(Color::Blue).morph, 20);
        EQ(with(Color::Yellow).harmo, 20);
        EQ(with(Color::Red).decay, 20);
        EQ(with(Color::Pink).filter, 20);
        EQ(with(Color::Pink).timbre, kUnset);
    }
    // One color can drive several settings, and lists go round.
    {
        World w = note_cross({{W, Signal(0)}, {N, Signal(9, Color::Red)}});
        Cell& note = w.at(2, 2);
        note.pitch = 3;
        note.timbre = 7;
        for (Field f : {Field::Octave, Field::Track, Field::Length, Field::Harmo}) note.color(f) = static_cast<int8_t>(Color::Red);
        const Note n = first_note(w);
        EQ(n.pitch, pitch(0, w.root, w.scale, 4)); // 9 -> octave 4, of 2-6
        CHECK(n.part == static_cast<Part>(9 % kPartCount));
        EQ(n.length, kNoteLengths[9 % kNoteLengths.size()]);
        EQ(n.harmo, 9);
        EQ(n.decay, 9);
        EQ(n.timbre, 7); // written on the NOTE
        // Pulses change the live copy only; Stop brings the written one back.
        Sim sim(w);
        run(sim, 4);
        EQ(sim.runtime(2, 2).octave, 4);
        EQ(sim.runtime(2, 2).decay, 9);
        EQ(sim.world().at(2, 2).decay, kUnset);
        sim.reset();
        EQ(sim.runtime(2, 2).decay, kUnset);
        EQ(sim.runtime(2, 2).pitch, 3);
    }
    // With PITCH off, every filled pulse plays the written pitch.
    {
        World w = note_cross({{W, Signal(8)}});
        w.at(2, 2).color(Field::Pitch) = kUnset;
        w.at(2, 2).pitch = 2;
        EQ(first_note(w).pitch, pitch(2, w.root, w.scale, 4));
    }
    // An ADD whose VALUE listens to purple: purple is used up from behind or
    // the side, green goes through and is worked on.
    for (int side : {W, N, S, E}) {
        World w = note_cross({{side, Signal(12, Color::Purple, true)}});
        w.set(2, 2, Op::Add, E, 1);
        w.at(2, 2).color(Field::Value) = static_cast<int8_t>(Color::Purple);
        Sim sim(w);
        run(sim, 4);
        EQ(sim.runtime(2, 2).param, 12);
        CHECK(pulses_from(sim, 2, 2).empty() && sim.pulses().empty());
    }
    for (bool nudge : {false, true}) {
        World w(8, 1);
        w.set(0, 0, Op::Source, E, 1);
        w.set(1, 0, Op::Paint, E, 0);
        w.set(2, 0, Op::Add, E, 1);
        w.at(0, 0).emit = Signal(5, Color::Purple);
        w.at(1, 0).color(Field::Trig) = static_cast<int8_t>(Color::Blue);
        w.at(2, 0).color(Field::Value) = static_cast<int8_t>(Color::Green);
        w.at(2, 0).nudge = nudge;
        Sim sim(w);
        for (int i = 0; i < 4; ++i) sim.step();
        EQ(sim.runtime(2, 0).param, nudge ? 11 : 5); // painted green: 1 + 5 + 5, or 5
    }
    // SOURCE: its own value from one color, its period from any other.
    {
        World w = note_cross({{N, Signal(6, Color::Purple)}, {S, Signal(3, Color::Blue)}});
        w.set(2, 2, Op::Source, E, 9);
        w.at(2, 2).color(Field::Emit) = static_cast<int8_t>(Color::Purple);
        Sim sim(w);
        run(sim, 4);
        EQ(sim.runtime(2, 2).emit.value, 6);
        EQ(sim.runtime(2, 2).param, 3);
        EQ(sim.world().at(2, 2).emit.value, 0);
    }
    // CONTROL: a color per knob; every pulse from behind goes on.
    for (int c = 0; c < kColorCount; ++c) {
        World w(4, 1);
        w.set(0, 0, Op::Source, E, 35);
        w.at(0, 0).emit = Signal(kTop, static_cast<Color>(c));
        w.set(1, 0, Op::Control, E, 0);
        Sim sim(w);
        sim.step();
        const TickResult r = sim.step();
        for (int target = 0; target < kControlCount; ++target)
            EQ(r.controls[static_cast<size_t>(target)], target == c && c < kDelayTargets ? 100 : -1);
        EQ(pulses_from(sim, 1, 0).size(), 1);
    }
    // Every setting of every block: edits and pulses stay in range.
    for (int op = 1; op < kOpCount; ++op) {
        World w(1, 1);
        w.set(0, 0, static_cast<Op>(op));
        for (int group = 0; group < (w.at(0, 0).op == Op::Control ? kControlGroupCount : 1); ++group) {
            if (w.at(0, 0).op == Op::Control) w.set(0, 0, Op::Control, E, group);
            for (const Setting& s : settings(w.at(0, 0))) {
                CHECK(std::string(s.name).size() <= 9);
                Sim sim(w);
                CHECK(sim.apply_now(listen(s.field, 0, 0, 7)) == s.listens);
                EQ(sim.world().at(0, 0).color(s.field), w.at(0, 0).color(s.field)); // seven steps: all the way round
                if (is_knob(s.field)) continue;
                for (int steps : {-100, 100, -1, 1, 5, -7}) {
                    CHECK(sim.apply_now(change(s.field, 0, 0, steps)));
                    const int v = get(sim.world().at(0, 0), s.field);
                    CHECK(v >= s.min && v <= s.max && v == get(sim.runtime(0, 0), s.field));
                    CHECK(!setting_text(sim.world().at(0, 0), s.field, v).empty());
                }
                for (int v = 0; v < kDigits && s.listens; ++v) {
                    World hit = note_cross({{W, Signal(v, Color::Pink)}});
                    hit.at(2, 2) = w.at(0, 0);
                    hit.at(2, 2).color(s.field) = static_cast<int8_t>(Color::Pink);
                    Sim live(hit);
                    live.step();
                    live.step();
                    live.step();
                    const int got = get(live.runtime(2, 2), s.field);
                    CHECK(got >= s.min && got <= s.max && (v < s.min || v > s.max || got == v));
                }
            }
        }
    }
    // Editing: another CONTROL group brings its own colors.
    {
        World w(1, 1);
        w.set(0, 0, Op::Control, E, 3);
        EQ(w.at(0, 0).color(knob_field(TimbreKnob)), static_cast<int>(Color::Purple));
        w.set(0, 0, Op::Control);
        Sim sim(w);
        CHECK(sim.apply_now(listen(Field::Knob, 0, 0, -1)));
        EQ(sim.world().at(0, 0).color(Field::Knob), kUnset);
        CHECK(sim.apply_now(change(Field::Value, 0, 0, 2)));
        CHECK(sim.world().at(0, 0).listen == default_colors(sim.world().at(0, 0)));
        EQ(sim.world().at(0, 0).color(knob_field(Cutoff)), static_cast<int>(Color::Pink));
    }
    // Saves keep values and colors, and refuse a setting the block lacks.
    {
        World w;
        w.set(0, 0, Op::Note);
        Cell& note = w.at(0, 0);
        note.pitch = 5, note.timbre = 0, note.decay = 35, note.filter = 9;
        note.color(Field::Octave) = static_cast<int8_t>(Color::Pink);
        note.color(Field::Timbre) = kUnset;
        w.set(1, 0, Op::Drunk);
        w.at(1, 0).color(Field::Span) = static_cast<int8_t>(Color::Red);
        World back;
        std::string err;
        const std::string json = world_to_json(w);
        CHECK(world_from_json(json, back, err));
        CHECK(world_to_json(back) == json && back.at(0, 0).listen == note.listen && back.at(1, 0).listen == w.at(1, 0).listen);
        EQ(back.at(0, 0).timbre, 0);
        EQ(back.at(0, 0).morph, kUnset);
        EQ(back.at(0, 0).filter, 9);
        for (const char* other : {"knob0", "nothing"}) {
            std::string bad = json;
            bad.replace(bad.find("\"span\": 4"), 9, std::string("\"") + other + "\": 4");
            CHECK(!world_from_json(bad, back, err));
        }
    }
    // A note's own FILTER and DECAY replace the track's.
    const auto tail = [](int8_t decay, int8_t filter, uint8_t track) {
        AudioEngine audio;
        audio.prepare(48000);
        SoundSettings sound;
        sound.parts[Track2].delay = sound.parts[Track2].reverb = 0;
        sound.parts[Track2].timbre = 90;
        sound.parts[Track2].cutoff = track;
        TickResult hit;
        hit.notes.push_back({0, 60, Track2, 32, kUnset, kUnset, kUnset, decay, filter});
        CHECK(audio.submit(sound, 120, 50, &hit));
        std::vector<float> out(48000);
        audio.render(out.data(), out.size() / 2);
        double early = 0, late = 0;
        for (size_t i = 0; i < out.size(); ++i) (i < 8000 ? early : i > 40000 ? late : early) += i < 8000 || i > 40000 ? out[i] * out[i] : 0;
        return std::pair<double, double>{early, late};
    };
    CHECK(tail(0, kUnset, 100).second < tail(kTop, kUnset, 100).second * 0.1);
    CHECK(tail(kUnset, 0, 100).first < tail(kUnset, kTop, 100).first * 0.5);
    CHECK(std::abs(tail(kUnset, kTop, 0).first / tail(kUnset, kUnset, 100).first - 1) < 0.01);
}

void test_fx_migration() {
    // Before format 9: two shared targets (0 feedback, 1 return), then the parts.
    World w;
    w.control(1, 1, E, ReverbLevel);
    w.control(3, 1, E, part_control(Track4, ReverbSend));
    std::string json = legacy_json(world_to_json(w), 8);
    const std::string feedback = "\"delay_feedback\": 38";
    json.replace(json.find(feedback), feedback.size(), "\"delay_feedback\": 100");
    const std::string b = "\"param\": 5"; // the REVERB one is already 1, as format 8 wrote its target
    json.replace(json.find(b), b.size(), "\"param\": " + std::to_string(2 + 3 * 5 + 4));
    World back;
    std::string err;
    CHECK(world_from_json(json, back, err));
    expect_control(back, 1, 1, ReverbLevel);
    expect_control(back, 3, 1, part_control(Track4, ReverbSend));
    EQ(back.sound.fx[DelayFeedback], 85);
    EQ(back.sound.fx[ReverbLevel], 45);
    EQ(back.sound.fx[DelayTime], SoundSettings{}.fx[DelayTime]);
    // Format 9 round-trips every FX setting and the delay mode.
    w.sound.delay_mode = DelayMode::Tape;
    for (int i = 0; i < kFxTargetCount; ++i) w.sound.fx[i] = static_cast<uint8_t>(10 + i);
    w.sound.solo = Track3;
    CHECK(world_from_json(world_to_json(w), back, err));
    CHECK(back.sound == w.sound);
    EQ(back.sound.solo, -1);
    std::string bad = world_to_json(w);
    bad.replace(bad.find("\"delay_mode\": 2"), 15, "\"delay_mode\": 3");
    CHECK(!world_from_json(bad, back, err));
}

// Every macro must be plain to hear on every sound (ADR 0009).
void test_note_shaping() {
    AudioEngine audio;
    audio.prepare(48000);
    const auto play = [&](int engine, int key, int timbre, int morph, int harmo) {
        SoundSettings dry;
        for (PartSettings& p : dry.parts) p.delay = p.reverb = 0, p.engine = static_cast<uint8_t>(engine), default_macros(p);
        dry.fx[ReverbLevel] = 0;
        audio.silence(true);
        TickResult hit;
        hit.notes = {{0, static_cast<uint8_t>(key), Track1, 4, static_cast<int8_t>(timbre),
                      static_cast<int8_t>(morph), static_cast<int8_t>(harmo)}};
        CHECK(audio.submit(dry, 120, 50, &hit));
        std::vector<float> stereo(2 * 24000), mono(24000);
        audio.render(stereo.data(), mono.size());
        for (size_t i = 0; i < mono.size(); ++i) mono[i] = stereo[2 * i];
        return mono;
    };
    const auto energy = [](const std::vector<float>& x) {
        double e = 1e-12;
        for (float v : x) e += v * v;
        return e;
    };
    const auto sharpness = [&](const std::vector<float>& x) { // grows with the frequencies in it
        double d = 0;
        for (size_t i = 1; i < x.size(); ++i) d += (x[i] - x[i - 1]) * (x[i] - x[i - 1]);
        return std::sqrt(d / energy(x));
    };
    for (int engine = 0; engine < kEngineCount; ++engine) {
        const auto plain = play(engine, 57, kUnset, kUnset, kUnset);
        const double sharper = sharpness(play(engine, 57, kTop, kUnset, kUnset)) / sharpness(play(engine, 57, 0, kUnset, kUnset));
        if (engine != Noise) CHECK(sharper > (engine == Chord ? 2 : 4)); // NOISE's TIMBRE is its density
        for (int macro = 0; macro < 3; ++macro) {
            const auto with = [&](int v) {
                return play(engine, 57, macro == 0 ? v : kUnset, macro == 1 ? v : kUnset, macro == 2 ? v : kUnset);
            };
            for (int v = 0; v <= kTop; v += 7) {
                const auto sound = with(v);
                const double db = 10 * std::log10(energy(sound) / energy(plain));
                if (std::abs(db) >= 6) std::printf("%s macro %d at %d: %.1f dB\n", engine_name(engine), macro, v, db);
                CHECK(std::abs(db) < (engine == Noise ? 9 : 6));
                CHECK(std::all_of(sound.begin(), sound.end(), [](float x) { return std::isfinite(x) && std::abs(x) < 0.9f; }));
            }
            CHECK(with(0) != with(kTop));
        }
        std::printf("engine %-7s %.1f dB, timbre x%.1f\n", engine_name(engine), 10 * std::log10(energy(plain) / 24000), sharper);
    }
    // No STRING or MODAL setting falls silent, high and stiff strings included.
    for (int engine : {String, Modal})
        for (int key : {36, 60, 84, 96})
            for (int harmo : {0, 10, 20, 28, kTop})
                for (int timbre : {0, 18, kTop})
                    for (int morph : {0, 18, kTop})
                        CHECK(energy(play(engine, key, timbre, morph, harmo)) > energy(play(engine, 60, 18, 14, 0)) * 0.01);
    // With every voice held, a new note takes the oldest one's place.
    {
        SoundSettings dry;
        for (PartSettings& p : dry.parts) p.delay = p.reverb = 0, p.decay = 100;
        dry.fx[ReverbLevel] = 0;
        audio.silence(true);
        std::vector<float> stereo(2 * 4800);
        for (int key : {50, 57, 63, 70, 76, 81}) {
            TickResult hit;
            hit.notes = {{0, static_cast<uint8_t>(key), Track2, 32, 0}};
            CHECK(audio.submit(dry, 120, 50, &hit));
            audio.render(stereo.data(), 4800);
        }
        stereo.resize(2 * 24000);
        audio.render(stereo.data(), 24000);
        const auto level = [&](int key) {
            const double w = 2 * 3.14159265358979 * 440 * std::exp2((key - 69) / 12.0) / 48000;
            double re = 0, im = 0;
            for (int i = 0; i < 24000; ++i) re += stereo[2 * i] * std::cos(w * i), im += stereo[2 * i] * std::sin(w * i);
            return std::hypot(re, im);
        };
        for (int held : {63, 70, 76, 81})
            for (int gone : {50, 57}) CHECK(level(held) > 10 * level(gone));
    }
    // A held NOISE glides to new macros instead of clicking.
    {
        SoundSettings dry;
        for (PartSettings& p : dry.parts) p.delay = p.reverb = 0, p.decay = 60, p.engine = Noise;
        dry.fx[ReverbLevel] = 0;
        audio.silence(true);
        std::vector<float> stereo(2 * 48000);
        float jump = 0, usual = 0, last = 0; // where a note changes, and elsewhere
        for (int k = 0; k < 6; ++k) {
            TickResult hit;
            const auto v = static_cast<int8_t>(k % 2 ? 0 : kTop);
            hit.notes = {{0, 45, Track3, 32, kTop, v, 18}};
            CHECK(audio.submit(dry, 120, 50, &hit));
            audio.render(stereo.data(), 48000);
            for (size_t i = 0; i < stereo.size(); i += 2) {
                float& most = i < 400 ? jump : usual;
                most = std::max(most, std::abs(stereo[i] - last)), last = stereo[i];
            }
        }
        CHECK(jump < usual);
    }
    // STRING and MODAL are in tune all over the range: one period repeats.
    for (int engine : {String, Modal})
        for (int key : {36, 48, 60, 72, 84})
            for (int harmo : {0, 6, 12}) {
                const auto x = play(engine, key, 18, 14, harmo);
                const double hz = 440 * std::exp2((key - 69) / 12.0);
                const auto match = [&](double cents) {
                    const double span = 8 * 48000 / (hz * std::exp2(cents / 1200));
                    const size_t whole = static_cast<size_t>(span);
                    const float part = static_cast<float>(span - static_cast<double>(whole));
                    double sum = 0;
                    for (size_t i = 2000; i < 12000; ++i) sum += x[i] * (x[i + whole] * (1 - part) + x[i + whole + 1] * part);
                    return sum;
                };
                CHECK(match(0) > match(-12) && match(0) > match(12));
            }
}

void test_effects() {
    // 120 BPM: a sixteenth is 125 ms; a block is 512 frames, about 10.7 ms.
    for (int d = 0; d < kDelayDivisionCount; ++d) EQ(delay_division(delay_division_value(d)), d);
    EQ(delay_division(0), 0);
    EQ(delay_division(100), kDelayDivisionCount - 1);
    CHECK(std::abs(reverb_decay_seconds(0) - 0.5f) < 0.01f);
    CHECK(std::abs(reverb_decay_seconds(99) - 20.0f) < 0.1f);
    for (int g = 0; g < kControlGroupCount; ++g)
        for (int i = 0; i < control_group_size(g); ++i) EQ(control_group(control_group_first(g) + i), g);
    EQ(control_group_first(kControlGroupCount - 1) + control_group_size(kControlGroupCount - 1), kControlCount);

    AudioEngine audio;
    audio.prepare(48000);
    SoundSettings base;
    for (PartSettings& p : base.parts) p.delay = p.reverb = 0;
    base.parts[Track1].pan = 50;
    base.fx[ReverbLevel] = 0; // echoes also feed the reverb
    TickResult hit;
    hit.notes = {{0, 69, Track1, 0}};

    // A long DECAY rings for seconds; a short one is gone.
    auto tail = [&](int decay) {
        SoundSettings room = base;
        room.parts[Track1].reverb = 100;
        room.fx[ReverbLevel] = 100;
        room.fx[ReverbDecay] = static_cast<uint8_t>(decay);
        audio.silence(true);
        CHECK(audio.submit(room, 120, 10, &hit));
        render_peak(audio, 280); // 3 s
        return render_peak(audio, 20);
    };
    const float long_tail = tail(80), short_tail = tail(10);
    CHECK(long_tail > 0.001f); // about 10 s: still ringing after 3 s
    CHECK(long_tail > short_tail * 1000);

    // DECAY 100 freezes: the tail holds, and nothing new gets in.
    const float before = tail(kReverbFreeze);
    render_peak(audio, 470); // 5 s more
    const float after = render_peak(audio, 20);
    CHECK(before > 0.003f && after > before * 0.6f);
    {
        SoundSettings frozen = base;
        frozen.parts[Track1].reverb = 100;
        frozen.fx[ReverbLevel] = 100;
        frozen.fx[ReverbDecay] = kReverbFreeze;
        audio.silence(true);
        CHECK(audio.submit(frozen, 120, 10, nullptr));
        render_peak(audio, 10);
        CHECK(audio.submit(frozen, 120, 10, &hit));
        render_peak(audio, 280);
        CHECK(render_peak(audio, 20) < 0.0005f);
    }

    // PING-PONG: a centred note echoes left first, then right.
    SoundSettings echo = base;
    echo.parts[Track1].delay = 100;
    echo.parts[Track1].timbre = echo.parts[Track1].decay = 0;
    echo.fx[DelayTime] = static_cast<uint8_t>(delay_division_value(7)); // 1/2: 1 s
    echo.fx[DelayFeedback] = 70;
    echo.fx[DelayLevel] = 100;
    audio.silence(true);
    CHECK(audio.submit(echo, 120, 10, &hit));
    render_peak(audio, 89);
    const auto first = render_sides(audio, 10);
    render_peak(audio, 84);
    const auto second = render_sides(audio, 10);
    CHECK(first[0] > 0.003f && first[0] > first[1] * 3);
    CHECK(second[1] > 0.003f && second[1] > second[0] * 3);

    // STEREO: a hard-left note echoes on the left only.
    echo.delay_mode = DelayMode::Stereo;
    echo.parts[Track1].pan = 0;
    audio.silence(true);
    CHECK(audio.submit(echo, 120, 10, &hit));
    render_peak(audio, 89);
    const auto left = render_sides(audio, 10);
    CHECK(left[0] > 0.003f && left[1] < 0.00001f);

    // TAPE at full feedback runs away but stays bounded and finite.
    echo.delay_mode = DelayMode::Tape;
    echo.fx[DelayFeedback] = 100;
    echo.fx[DelayTime] = static_cast<uint8_t>(delay_division_value(0));
    echo.parts[Track1].pan = 50;
    audio.silence(true);
    for (int i = 0; i < 8; ++i) CHECK(audio.submit(echo, 120, 50, &hit));
    render_peak(audio, 900); // render_peak checks every sample is finite and below 1
    CHECK(render_peak(audio, 20) > 0.05f); // still sustaining after 9 s

    // The output stage is linear at normal levels: half the master is half the peak.
    SoundSettings dry = base;
    auto peak_at = [&](int master) {
        dry.master = static_cast<uint8_t>(master);
        audio.silence(true);
        CHECK(audio.submit(dry, 120, 50, &hit));
        render_peak(audio, 2);
        return render_peak(audio, 8);
    };
    const float full = peak_at(100), half = peak_at(50);
    CHECK(full > 0.02f && full < 0.7f);
    CHECK(std::abs(full - 2 * half) < full * 0.02f);

    // Solo silences the other parts; solo is live only and never compared.
    dry.master = 100;
    dry.solo = Track2;
    CHECK(dry == base);
    audio.silence(true);
    CHECK(audio.submit(dry, 120, 50, &hit));
    CHECK(render_peak(audio, 10) == 0);
}

void test_audio_player() {
    World w(4, 2);
    const int pan = part_control(Track2, Pan);
    w.set(0, 0, Op::Source, E, 35);
    w.set(1, 0, Op::Add, E, 35);
    w.control(2, 0, E, ReverbLevel);
    w.set(3, 0, Op::Note, E, 1, 4, 1);
    w.set(0, 1, Op::Source, E, 35);
    w.control(2, 1, E, pan);
    AudioEngine audio;
    audio.prepare(48000);
    Sim sim(w);
    Player player(sim, nullptr, &audio);
    const int64_t tick = player.tick_ns();
    player.play(0);
    for (int i = 0; i < 4; ++i) player.update(i * tick);
    EQ(player.control_value(ReverbLevel), 100);
    EQ(player.control_value(pan), 0);
    EQ(sim.world().sound.control(pan), kPartPanDefaults[Track2]);
    player.pause();
    EQ(player.control_value(ReverbLevel), 100);
    CHECK(render_peak(audio, 10) == 0); // unconsumed trigger discarded
    player.edit_control(ReverbLevel, -5);
    EQ(player.control_value(ReverbLevel), 95);
    EQ(sim.world().sound.fx[ReverbLevel], 95);
    EQ(player.control_overrides()[ReverbLevel], -1);
    EQ(player.control_value(pan), 0);

    player.reset();
    player.play(0);
    for (int i = 0; i < 4; ++i) player.update(i * tick);
    CHECK(render_peak(audio, 15) > 0.003f);
    player.panic();
    EQ(player.control_value(ReverbLevel), 95);
    EQ(player.control_value(pan), kPartPanDefaults[Track2]);
    CHECK(render_peak(audio, 40) == 0);
}

void test_mixer_audio() {
    AudioEngine audio;
    audio.prepare(48000);
    SoundSettings sound;
    PartSettings& tone = sound.parts[Track1];
    tone.delay = tone.reverb = 0;
    tone.pan = 0;
    TickResult hit;
    hit.notes = {{0, 84, Track1, 32}};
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
    dry.parts[Track1].delay = dry.parts[Track1].reverb = dry.parts[Track1].timbre = 0;
    TickResult old;
    for (uint8_t key = 30; key < 34; ++key) old.notes.push_back({0, key, Track1, 32});
    CHECK(audio.submit(dry, 120, 50, &old));
    constexpr int frames = 8192;
    std::array<float, frames * 2> samples{};
    audio.render(samples.data(), frames);
    TickResult chord;
    constexpr std::array<uint8_t, 3> keys{72, 76, 79};
    for (uint8_t key : keys) chord.notes.push_back({0, key, Track1, 4});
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
        w.set(0, 0, Op::Source, E, 35);
        w.set(1, 0, Op::Note, E, 2);
        w.at(1, 0).length = 4;
        Sim sim(w);
        MockTransport transport;
        MidiOut midi(transport);
        Player player(sim, midi);
        player.play(0);
        player.update(0);
        transport.bytes.clear();
        const int64_t tick = player.tick_ns();
        player.update(tick);
        CHECK((transport.bytes == std::vector<uint8_t>{0x91, 60, 100}));
        transport.bytes.clear();
        player.update(5 * tick - 1);
        CHECK(transport.bytes.empty());
        player.update(5 * tick);
        const auto offs = msgs(transport);
        EQ(offs.size(), 1);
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
    for (const Machine& m : fixtures()) {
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
        std::string old = legacy_json(world_to_json(machine("melody").world), 6);
        const size_t at = old.find("\"param\": 35");
        CHECK(at != std::string::npos);
        if (at != std::string::npos) old.replace(at, 11, "\"param\": 0");
        World migrated;
        std::string err;
        CHECK(world_from_json(old, migrated, err));
        EQ(migrated.at(3, 3).param, kTop);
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
        w.control(3, 0, W, ReverbLevel);
        w.sound.parts[Track2] = {1, 72, 81, 32, true, 92, 0};
        w.sound.parts[Track2].pan = 28;
        w.sound.parts[Track2].cutoff = 64;
        w.sound.master = 73;
        w.sound.fx[ReverbLevel] = 62;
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
        CHECK(back.at(2, 0).part == Track2);
        EQ(back.at(2, 0).length, 16);
        expect_control(back, 3, 0, ReverbLevel);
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
        CHECK(old.at(1, 0).part == Track3);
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
        CHECK(old.at(1, 0).op == Op::Note && old.at(1, 0).part == Track4);
        CHECK(old.sound.parts[Track4].engine == Noise); // a drum
        EQ(old.at(1, 0).param, 10);
        EQ(old.at(1, 0).option, 1);
        EQ(old.at(1, 0).octave, 2);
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
            expect_control(old, 49, 36, ReverbLevel);
            EQ(old.at(49, 36).mount, S);
        }
        CHECK(old.sound == SoundSettings{});
    }
    // Before format 15 CHORD was an operator. It becomes a NOTE on a free track.
    {
        const auto v14 = [](const std::string& cells) {
            const std::string part = R"({"engine":1,"harmo":8,"timbre":45,"morph":40,"decay":50,"level":61,"mute":0,"delay":25,"reverb":35,"pan":50,"cutoff":100})";
            std::string json = with_version(world_to_json(World{}), 14);
            const size_t parts = json.find("\"parts\"");
            json = json.substr(0, parts) + "\"parts\": [" + part + "," + part + "," + part + "," + part + "]}, \"cells\": [" + cells + "]}";
            World out;
            std::string err;
            CHECK(world_from_json(json, out, err));
            if (!err.empty()) std::printf("%s\n", err.c_str());
            return out;
        };
        const std::string chord = R"({"x":1,"y":1,"op":"CHORD","mount":"E","param":1,"octave":3,"option":1,"part":0,"length":4,"pitch":0,"voicing":1,"listen":{"pitch":0,"voicing":2}})";
        const std::string drum = R"(,{"x":1,"y":3,"op":"NOTE","mount":"E","param":10,"octave":3,"option":0,"part":3,"length":0,"pitch":0})";
        const std::string drone = R"(,{"x":1,"y":5,"op":"NOTE","mount":"E","param":2,"octave":3,"option":0,"part":2,"length":0,"pitch":0})";
        const World a = v14(chord);
        CHECK(a.at(1, 1).op == Op::Note && a.at(1, 1).part == Track1 && a.at(1, 1).octave == 3 && a.at(1, 1).morph == 26);
        CHECK(a.at(1, 1).color(Field::Pitch) == 0);
        CHECK(a.sound.parts[Track1].engine == Chord && a.sound.parts[Track1].level == 61);
        CHECK(a.sound.parts[Track4].engine == Chord && a.sound.parts[Track2].engine == Modal && a.sound.parts[Track3].engine == Noise);
        const std::string fm = R"(,{"x":3,"y":7,"op":"NOTE","mount":"E","param":1,"octave":3,"option":0,"part":0,"length":0,"pitch":0})";
        const World b = v14(chord + drum + fm);
        CHECK(b.at(1, 1).part == Track3 && b.sound.parts[Track3].engine == Chord && b.sound.parts[Track4].engine == Noise);
        const World c = v14(chord + drum + drone + fm);
        CHECK(c.at(1, 1).part == Track2 && c.sound.parts[Track2].engine == Chord);
        World again;
        std::string err;
        CHECK(world_from_json(world_to_json(c), again, err) && world_to_json(again) == world_to_json(c));
    }
    // Rejections leave the destination untouched.
    const std::string good = world_to_json(fixtures()[1].world);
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
    CHECK(rejects(swap("\"format_version\": 15", "\"format_version\": 16")));
    CHECK(rejects(swap("\"pan\": 45", "\"pan\": 101")));
    CHECK(rejects(swap("\"part\": 0", "\"part\": 4")));
    CHECK(rejects(swap("\"length\": 0", "\"length\": 3")));
    CHECK(rejects(swap("\"engine\": \"FM\"", "\"engine\": \"SPLAT\"")));
    CHECK(rejects(swap("\"width\": 16", "\"width\": 20")));
    CHECK(rejects(swap("\"width\": 16", "\"width\": 64")));
    CHECK(rejects(swap("\"bpm\": 120", "\"bpm\": 999")));
    CHECK(rejects(swap("\"scale\": \"MINOR\"", "\"scale\": \"LYDIAN\"")));
    CHECK(rejects(swap("\"op\": \"SOURCE\"", "\"op\": \"SPLAT\"")));
    CHECK(rejects(swap("\"option\": 0", "\"option\": 2")));
    CHECK(rejects(swap(", \"option\": 0", "")));
    CHECK(rejects(swap("\"mount\": \"E\"", "\"mount\": \"Q\"")));
    CHECK(rejects(swap("\"param\": 4", "\"param\": 36")));     // SOURCE period max Z
    CHECK(rejects(swap("\"octave\": 4", "\"octave\": 9")));
    CHECK(rejects(swap("\"x\": 5", "\"x\": 1")));               // duplicate of the SOURCE cell
    CHECK(rejects(swap("\"seed\"", "\"sead\"")));
    CHECK(rejects(good + "x"));

    {
        World w;
        w.set(1, 1, Op::Meet, S, MeetDiff, 4, 1);
        w.set(2, 1, Op::Switch, W, 1, 4, 1);
        World back;
        std::string err;
        const std::string json = world_to_json(w);
        CHECK(world_from_json(json, back, err));
        CHECK(back.at(1, 1).op == Op::Meet);
        EQ(back.at(1, 1).param, MeetDiff);
        EQ(back.at(1, 1).option, 1);
        EQ(back.at(1, 1).mount, S);
        CHECK(back.at(2, 1).op == Op::Switch);
        EQ(back.at(2, 1).param, 1);
        EQ(back.at(2, 1).option, 1);
        std::string old = json;
        old = legacy_json(old, 5);
        CHECK(!world_from_json(old, back, err)); // MEET and SWITCH need version 6
        std::string bad = json;
        bad.replace(bad.find("\"param\": 3"), 11, "\"param\": 4");
        CHECK(!world_from_json(bad, back, err)); // MEET mode 0-3
    }

    // Atomic save and load through a file; a missing file is not an error.
    const std::string path = "build/test-world.json";
    std::string err;
    CHECK(save_world(path, fixtures()[2].world, err));
    World back;
    CHECK(load_world(path, back, err));
    CHECK(world_to_json(back) == world_to_json(fixtures()[2].world));
    std::remove(path.c_str());
    CHECK(!load_world(path, back, err));
    CHECK(err.empty());

    // Save slots are separate files next to the autosave.
    CHECK(slot_path("world.json", 0) == "world.slot1.json");
    CHECK(slot_path("/a.json/patch", 7) == "/a.json/patch.slot8.json");
    const std::string one = slot_path(path, 0), two = slot_path(path, 1);
    CHECK(save_world(one, fixtures()[1].world, err) && save_world(two, fixtures()[2].world, err));
    CHECK(load_world(one, back, err));
    CHECK(world_to_json(back) == world_to_json(fixtures()[1].world));
    std::remove(one.c_str());
    CHECK(load_world(two, back, err));
    std::remove(two.c_str());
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
    test_meet();
    test_switch();
    test_nudge_and_emit();
    test_drunk();
    test_chance();
    test_delay();
    test_arithmetic_bounds();
    test_signals();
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
    test_note_shaping();
    test_effects();
    test_painters();
    test_settings();
    test_fx_migration();
    test_audio_player();
    test_mixer_audio();
    test_chord_voice_stealing();
    test_midi_out();
    test_player();
    test_world_io();
    test_new_machines();
    std::printf("%d/%d checks passed\n", checks - failures, checks);
    return failures ? 1 : 0;
}
