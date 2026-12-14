#include "machines.hpp"

namespace spore {
namespace {

Machine first() {
    Machine m{"first", "SOURCE -> NOTE. Period 4, distance 4: a note every 4 ticks from tick 4.", World{}};
    m.world.set(1, 1, Op::Source, E, 4);
    m.world.set(5, 1, Op::Note, E, 1);
    m.cx = 1, m.cy = 1;
    return m;
}

// Two clocks of periods 3 and 4 line up every 12 ticks. The top MEET adds
// them into a melody; the bottom one (NEED 2) plays only on the coincidence.
Machine meet() {
    Machine m{"meet",
              "Periods 3 and 4 into MEET: SUM turns them into one melody, NEED 2 hits only when they arrive together.",
              World{}};
    World& w = m.world;
    w.root = 2;
    w.scale = Scale::MinorPenta;
    w.set(1, 4, Op::Source, E, 3);
    w.set(3, 4, Op::Count, E, 5);
    w.set(8, 1, Op::Source, S, 4);
    w.set(8, 2, Op::Random, S, 4);
    w.set(8, 4, Op::Meet, E, MeetSum);
    w.set(11, 4, Op::Note, E, 1, 4, 1);

    w.set(1, 8, Op::Source, E, 3);
    w.set(8, 11, Op::Source, N, 4);
    w.set(8, 8, Op::Meet, E, MeetMax, 4, 1); // NEED 2
    w.set(10, 8, Op::Count, E, 3);
    w.set(12, 8, Op::Note, E, 10, 2, 1);
    m.cx = 8, m.cy = 4;
    return m;
}

// A slow SOURCE flips the first SWITCH every bar, moving a scale between a
// high and a low route. Each high note also flips a second SWITCH, so the
// first route restructures the second one while it plays: drone or
// percussion.
Machine switches() {
    Machine m{"switch",
              "A bar-long flip moves a scale between a high and a low route; each high note flips a second SWITCH "
              "between drone and percussion.",
              World{}};
    World& w = m.world;
    w.set(1, 5, Op::Source, E, 2);
    w.set(3, 5, Op::Count, E, 7);
    w.set(6, 1, Op::Source, S, 16);
    w.set(6, 5, Op::Switch, E, 0); // branch R: south; value input from the north
    w.set(10, 5, Op::Note, E, 1, 5);
    w.set(13, 5, Op::Turn, S);
    w.set(6, 7, Op::Add, S, 2);
    w.set(6, 9, Op::Note, S, 3, 3, 1);

    w.set(9, 8, Op::Source, E, 3);
    w.set(10, 8, Op::Random, E, 5);
    w.set(13, 8, Op::Switch, E, 0); // flipped from the north by the high route
    w.set(15, 8, Op::Note, E, 2, 3, 1);
    w.set(13, 10, Op::Note, S, 10, 2, 1);
    m.cx = 6, m.cy = 5;
    return m;
}

// Two random walks over a minor pentatonic: a pluck that steps up to N
// degrees at a time, and a slow drone that moves one degree at most. A
// SOURCE emitting 1 NUDGEs the pluck's step from 1 to 8 and round again, so
// the line goes calm, then wild, every 16 bars.
Machine drunk() {
    Machine m{"drunk", "Random walks: a pluck whose step size NUDGE keeps raising and wrapping, over a slow drone.", World{}};
    World& w = m.world;
    w.bpm = 96;
    w.root = 9;
    w.scale = Scale::MinorPenta;
    w.set(1, 4, Op::Source, E, 2);
    w.set(4, 4, Op::Drunk, E, 1);
    w.at(4, 4).nudge = 1;
    w.set(4, 1, Op::Source, S, 32); // reaches the DRUNK's north value input
    w.at(4, 1).emit = 1;
    w.set(7, 4, Op::Note, E, 3, 4, 1);

    w.set(1, 8, Op::Source, E, 8);
    w.set(4, 8, Op::Drunk, E, 1);
    w.at(4, 8).span = 5;
    w.set(7, 8, Op::Note, E, 2, 3, 1);
    w.at(7, 8).length = 8;
    m.cx = 4, m.cy = 4;
    return m;
}

} // namespace

// For profiling audio on the device (docs/DEVELOPING.md).
Machine stress() {
    Machine m{"stress", "Audio benchmark: twelve voices, both effects at full, long pulse routes.",
              World(kMapWidth, kMapHeight)};
    World& w = m.world;
    w.bpm = 200;
    // The costliest effects: TAPE, the longest delay, full levels, longest decay.
    w.sound.delay_mode = DelayMode::Tape;
    w.sound.fx = {100, 80, 50, 100, 99, 100, 100};
    for (PartSettings& part : w.sound.parts) {
        part.preset = 1;
        part.decay = part.delay = part.reverb = 100;
    }
    for (int y = 0; y < 12; ++y) {
        const int channel = y < 4 ? 1 : y < 8 ? 3 : y < 10 ? 2 : 10;
        const int x = y >= 4 && y < 8 ? 8 : 4;
        w.set(0, y, Op::Source, E, channel == 10 ? 1 : 16);
        w.set(1, y, Op::Add, E, y % 4);
        w.set(x, y, Op::Note, E, channel, channel == 2 ? 3 : 4, 1);
        w.at(x, y).length = 32;
    }
    for (int y = 15; y < kMapHeight; y += 6) w.set(0, y, Op::Source, E, 2);
    m.cx = 4;
    return m;
}

std::vector<Machine> machines() { return {first(), meet(), switches(), drunk(), stress()}; }

const Machine* find_machine(const std::vector<Machine>& all, const std::string& name) {
    for (const Machine& m : all)
        if (m.name == name) return &m;
    return nullptr;
}

} // namespace spore
