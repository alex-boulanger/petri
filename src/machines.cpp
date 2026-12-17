#include "machines.hpp"

namespace spore {
namespace {

// A SOURCE sending `value` in a color, filled or not as that color's default.
void source(World& w, int x, int y, int mount, int period, Color color, int value = 0) {
    w.set(x, y, Op::Source, mount, period);
    w.at(x, y).emit = Signal(value, color);
}

// The tutorial in docs/GUIDE.md starts here: keep it this simple.
Machine first() {
    Machine m{"first", "SOURCE -> NOTE. Period 4, distance 4: a note every 4 ticks from tick 4.", World{}};
    m.world.set(1, 1, Op::Source, E, 4);
    m.world.set(5, 1, Op::Note, E, 1);
    m.cx = 1, m.cy = 1;
    return m;
}

// Pitch and rhythm apart. Pitch pulses are outlines, so they only choose the
// next note; filled purple pulses play it, and their values are the accents.
// A GATE drops the 0s: those are the rests. Below, the same on a tick of noise.
Machine rhythm() {
    Machine m{"rhythm", "Pitch and rhythm apart: outline pitches choose the note, filled purple pulses play it with accents.",
              World{}};
    World& w = m.world;
    w.bpm = 116;
    w.root = 9;
    w.scale = Scale::MinorPenta;
    w.set(10, 0, Op::Source, S, 3);
    w.at(10, 0).emit = Signal(0, Color::Green, false);
    w.set(10, 2, Op::Random, S, 8);
    w.set(1, 4, Op::Source, E, 1);
    w.at(1, 4).emit = Signal(0, Color::Purple, true);
    w.set(3, 4, Op::Count, E, 4);
    w.set(5, 4, Op::Mult, E, 8); // 0 8 G O
    w.set(7, 4, Op::Gate, E, 1, 4, 1);
    w.set(10, 4, Op::Note, E, 3, 4, 1);

    w.set(1, 8, Op::Source, E, 2);
    w.at(1, 8).emit = Signal(0, Color::Purple, true);
    w.set(3, 8, Op::Count, E, 3);
    w.set(5, 8, Op::Mult, E, 14); // 0 E S
    w.set(7, 8, Op::Gate, E, 1);
    w.set(10, 8, Op::Note, E, 10, 6, 1);
    w.sound.parts[Track4].engine = Noise;
    default_macros(w.sound.parts[Track4]);
    w.sound.parts[Track4].decay = 14;
    m.cx = 10, m.cy = 4;
    return m;
}

// STRING. Blue outlines walk the place where the string is plucked, from its
// middle to the bridge and back.
Machine morph() {
    Machine m{"morph", "A plucked string. Blue outline pulses move the place it is plucked: hollow in the middle, thin at the end.",
              World{}};
    World& w = m.world;
    w.bpm = 104;
    w.root = 4;
    w.scale = Scale::MinorPenta;
    w.set(1, 5, Op::Source, E, 2);
    w.set(4, 5, Op::Count, E, 5);
    w.set(10, 5, Op::Note, E, 3, 3, 1);
    source(w, 10, 10, N, 2, Color::Blue);
    w.set(10, 8, Op::Drunk, N, 7);
    w.at(10, 8).span = kTop;
    m.cx = 10, m.cy = 5;
    return m;
}

// MODAL. A slow yellow outline changes what is being struck.
Machine harmo() {
    Machine m{"harmo", "Yellow outline pulses change what is struck: string, tube, wood, bell, glass, metal.", World{}};
    World& w = m.world;
    w.bpm = 100;
    w.root = 7;
    w.scale = Scale::MajorPenta;
    w.sound.parts[Track2].engine = Modal;
    w.set(1, 5, Op::Source, E, 2);
    w.set(4, 5, Op::Drunk, E, 2);
    w.set(10, 5, Op::Note, E, 3, 4, 1);
    source(w, 10, 0, S, 12, Color::Yellow);
    w.set(10, 1, Op::Count, S, 6);
    w.set(10, 3, Op::Mult, S, 7); // 0 7 E L S Z, one per material
    m.cx = 10, m.cy = 5;
    return m;
}

// PAINT. A FORK copies each pitch; the copy is painted purple and multiplied,
// so higher notes are sharper. On this NOTE purple drives DECAY as well as
// TIMBRE, so they also ring longer. Both ways round are the same length: the
// timbre lands together with its own note.
Machine paint() {
    Machine m{"paint", "A copy of the melody is PAINTed purple, and purple drives TIMBRE and DECAY: higher notes are sharper and longer.", World{}};
    World& w = m.world;
    w.bpm = 100;
    w.set(1, 3, Op::Source, E, 2);
    w.set(3, 3, Op::Count, E, 8);
    w.set(5, 3, Op::Fork, E, 0); // the copy goes south
    w.set(11, 3, Op::Turn, S);
    w.set(5, 5, Op::Paint, S);
    w.at(5, 5).fill = MakeSilent; // the copy changes the note, the melody plays it
    w.set(5, 8, Op::Turn, E);
    w.set(8, 8, Op::Mult, E, 5); // 0-7 becomes 0-Z
    w.set(11, 8, Op::Note, E, 3, 4, 1);
    w.at(11, 8).color(Field::Decay) = static_cast<int8_t>(Color::Purple);
    m.cx = 5, m.cy = 5;
    return m;
}

// PAINT from the side. One stream of random numbers; a count turns the
// PAINT's color on every tick, so each new pitch is followed by four changes
// of its sound. Pink is left out: FILTER would only darken it. CHANCE leaves some gaps to breathe.
Machine warp() {
    Machine m{"warp", "One random stream through a PAINT whose color keeps turning: pitch, timbre, morph, harmo, decay.", World{}};
    World& w = m.world;
    w.bpm = 112;
    w.root = 2;
    w.scale = Scale::MinorPenta;
    w.sound.parts[Track2].engine = Modal;
    w.set(1, 6, Op::Source, E, 1);
    w.set(3, 6, Op::Random, E, 18);
    w.set(6, 6, Op::Paint, E, static_cast<int>(Color::Green));
    w.set(6, 1, Op::Source, S, 1);
    w.set(6, 3, Op::Count, S, 5);
    w.set(9, 6, Op::Chance, E, 24);
    w.set(12, 6, Op::Note, E, 3, 3, 1);
    m.cx = 6, m.cy = 6;
    return m;
}

// CYCLE. One count of seven, given three colors in turn: pitch, timbre, morph.
// Seven against three, so the phrase takes 21 notes to come round.
Machine cycle() {
    Machine m{"cycle", "One count of seven, CYCLEd through three colors: the phrase comes round after 21 notes.", World{}};
    World& w = m.world;
    w.bpm = 108;
    w.root = 9;
    w.scale = Scale::MinorPenta;
    w.sound.parts[Track2].harmo = 30; // a detuned pair of strings
    w.set(1, 5, Op::Source, E, 1);
    w.set(3, 5, Op::Count, E, 7);
    w.set(5, 5, Op::Mult, E, 2); // 0 2 4 ... C
    w.set(8, 5, Op::Cycle, E, 3);
    w.set(12, 5, Op::Note, E, 3, 3, 1);
    m.cx = 8, m.cy = 5;
    return m;
}

// SPLASH. Under a wandering tune, random values in random colors: each note
// differs from the last in one way, and nobody knows which. Green is left out,
// so the tune itself stays.
Machine splash() {
    Machine m{"splash", "A wandering tune. SPLASH gives random values random colors, so one part of the sound moves at a time.", World{}};
    World& w = m.world;
    w.bpm = 96;
    w.root = 4;
    w.scale = Scale::MajorPenta;
    w.sound.parts[Track2].engine = Modal;
    w.set(1, 5, Op::Source, E, 2);
    w.set(4, 5, Op::Drunk, E, 2);
    w.set(10, 5, Op::Note, E, 3, 4, 1);
    source(w, 10, 0, S, 4, Color::Purple);
    w.set(10, 1, Op::Random, S, kTop);
    w.set(10, 3, Op::Splash, S, 4);
    w.at(10, 3).emit.color = Color::Purple; // purple, blue, yellow, red
    m.cx = 10, m.cy = 3;
    return m;
}

// SORT. Two voices share one path. Purple goes aside to the bass, whose PITCH
// listens to purple; green goes on to the string.
Machine sort() {
    Machine m{"sort", "Two voices on one path: SORT sends purple down to a bass whose PITCH listens to purple.", World{}};
    World& w = m.world;
    w.bpm = 116;
    w.root = 2;
    w.scale = Scale::MinorPenta;
    w.set(1, 4, Op::Source, E, 1);
    w.set(2, 4, Op::Drunk, E, 2);
    w.at(2, 4).span = 10;
    w.set(5, 4, Op::Splash, E, 2); // green or purple
    w.set(8, 4, Op::Sort, E, static_cast<int>(Color::Purple));
    w.set(12, 4, Op::Note, E, 3, 4, 1);
    w.set(8, 8, Op::Note, S, 1, 2, 1);
    w.at(8, 8).color(Field::Pitch) = static_cast<int8_t>(Color::Purple);
    w.at(8, 8).color(Field::Timbre) = kUnset;
    m.cx = 8, m.cy = 4;
    return m;
}

// BEAT. Both voices get a pulse on every tick. BEAT fills 3 and 5 of every 8,
// spread evenly; the outlines between still change the pitch, unheard.
Machine beat() {
    Machine m{"beat", "A pulse on every tick, but BEAT lets only 3, and 5, of every 8 play.", World{}};
    World& w = m.world;
    w.bpm = 112;
    w.root = 7;
    w.scale = Scale::MinorPenta;
    w.sound.parts[Track2].harmo = 35; // an octave string
    w.set(1, 4, Op::Source, E, 1);
    w.set(3, 4, Op::Drunk, E, 2);
    w.set(6, 4, Op::Beat, E, 8);
    w.at(6, 4).span = 5;
    w.set(10, 4, Op::Note, E, 3, 4, 1);

    w.set(1, 8, Op::Source, E, 1);
    w.set(6, 8, Op::Beat, E, 8);
    w.at(6, 8).span = 3;
    w.set(10, 8, Op::Note, E, 1, 2, 1);
    m.cx = 6, m.cy = 4;
    return m;
}

// Two clocks, every 3 and every 4 ticks, line up every 12. The top MEET adds
// them into one melody; the bottom one (NEED 2) lets a pulse through only when
// both arrive, and that plays a slow chord.
Machine meet() {
    Machine m{"meet", "Every 3 and every 4 ticks: MEET adds them into one melody, and a chord plays only when they line up.", World{}};
    World& w = m.world;
    w.bpm = 112;
    w.root = 2;
    w.scale = Scale::MinorPenta;
    w.sound.parts[Track2].harmo = 35; // an octave string
    w.set(1, 4, Op::Source, E, 3);
    w.set(3, 4, Op::Count, E, 5);
    w.set(8, 1, Op::Source, S, 4);
    w.set(8, 2, Op::Random, S, 4);
    w.set(8, 4, Op::Meet, E, MeetSum);
    w.set(11, 4, Op::Note, E, 3, 4, 1);

    w.set(1, 8, Op::Source, E, 3);
    w.set(8, 11, Op::Source, N, 4);
    w.set(8, 8, Op::Meet, E, MeetMax, 4, 1); // NEED 2
    w.set(10, 8, Op::Count, E, 4);
    w.set(12, 8, Op::Note, E, 10, 3, 1); // track 4: CHORD
    w.at(12, 8).length = 8;
    m.cx = 8, m.cy = 4;
    return m;
}

// One melody, two instruments. A slow SOURCE flips the SWITCH every bar, so
// the same walk goes to the bells, then down to the bass.
Machine switches() {
    Machine m{"switch", "One melody, two instruments: every bar a pulse flips the SWITCH between bells and bass.", World{}};
    World& w = m.world;
    w.bpm = 108;
    w.root = 5;
    w.sound.parts[Track2].engine = Modal;
    w.sound.parts[Track2].harmo = 60; // bell
    w.set(1, 5, Op::Source, E, 2);
    w.set(3, 5, Op::Drunk, E, 2);
    w.set(7, 1, Op::Source, S, 16);
    w.set(7, 5, Op::Switch, E, 0); // the other way is south
    w.set(11, 5, Op::Note, E, 3, 4, 1);
    w.set(7, 9, Op::Note, S, 1, 2, 1);
    m.cx = 7, m.cy = 5;
    return m;
}

// CHORD. One NOTE plays the whole progression. Yellow outlines change the
// chord's shape, from a triad to a ninth; blue ones open it out.
Machine chord() {
    Machine m{"chord", "One NOTE plays whole chords. Yellow changes their shape, blue opens them out, always in the scale.", World{}};
    World& w = m.world;
    w.bpm = 92;
    w.root = 2;
    w.set(1, 5, Op::Source, E, 8);
    w.set(3, 5, Op::Count, E, 4);
    w.set(5, 5, Op::Mult, E, 3); // 0 3 6 9: each root a fourth above the last
    w.set(11, 5, Op::Note, E, 10, 3, 1);
    w.at(11, 5).length = 8;
    source(w, 11, 0, S, 12, Color::Yellow);
    w.set(11, 1, Op::Count, S, 4);
    w.set(11, 2, Op::Mult, S, 5);
    w.set(11, 3, Op::Add, S, 15); // triad, sixth, seventh, ninth
    source(w, 11, 10, N, 8, Color::Blue);
    w.set(11, 8, Op::Drunk, N, 9);
    w.at(11, 8).span = kTop;
    m.cx = 11, m.cy = 5;
    return m;
}

// NOISE. Purple goes from single drops to a dense hiss, blue from a wide wind
// to a whistle that plays the tune.
Machine noise() {
    Machine m{"noise", "Wind and rain. Purple sets how dense the noise is, blue how clearly it sings the note.", World{}};
    World& w = m.world;
    w.bpm = 84;
    w.root = 9;
    w.scale = Scale::MinorPenta;
    w.sound.parts[Track3].reverb = 60;
    w.set(1, 5, Op::Source, E, 4);
    w.set(4, 5, Op::Drunk, E, 2);
    w.set(10, 5, Op::Note, E, 2, 4, 1);
    w.at(10, 5).length = 4;
    source(w, 10, 0, S, 3, Color::Purple);
    w.set(10, 2, Op::Drunk, S, 8);
    w.at(10, 2).span = kTop;
    source(w, 10, 10, N, 5, Color::Blue);
    w.set(10, 8, Op::Drunk, N, 8);
    w.at(10, 8).span = kTop;
    m.cx = 10, m.cy = 5;
    return m;
}

} // namespace

// For profiling audio on the device (docs/DEVELOPING.md).
Machine stress() {
    Machine m{"stress", "Audio benchmark: sixteen voices, both effects at full, long pulse routes.",
              World(kMapWidth, kMapHeight)};
    World& w = m.world;
    w.bpm = 200;
    // The costliest effects: TAPE, the longest delay, full levels, longest decay.
    w.sound.delay_mode = DelayMode::Tape;
    w.sound.fx = {100, 80, 50, 100, 99, 100, 100};
    for (PartSettings& part : w.sound.parts) {
        part.engine = String; // the costliest, with a second string
        part.harmo = 50;
        part.decay = part.delay = part.reverb = 100;
    }
    for (int y = 0; y < 16; ++y) {
        constexpr int channels[] = {1, 3, 2, 10}; // tracks 1 to 4
        const int x = 4 + y / 4 * 2;
        w.set(0, y, Op::Source, E, 16);
        w.set(1, y, Op::Add, E, y % 4);
        w.set(x, y, Op::Note, E, channels[y / 4], 4, 1);
        w.at(x, y).length = 32;
    }
    for (int y = 18; y < kMapHeight; y += 6) w.set(0, y, Op::Source, E, 2);
    m.cx = 4;
    return m;
}

std::vector<Machine> machines() { return {first(), rhythm(), morph(), harmo(), chord(), noise(), paint(), warp(), cycle(), splash(), sort(), beat(), meet(), switches(), stress()}; }

const Machine* find_machine(const std::vector<Machine>& all, const std::string& name) {
    for (const Machine& m : all)
        if (m.name == name) return &m;
    return nullptr;
}

} // namespace spore
