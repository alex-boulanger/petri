#pragma once

// Test fixtures: the former reference machines (PRD §7), kept as worlds the
// engine tests replay. ADR 0002 §5 replaced them in the app's load list.

#include "machines.hpp"

namespace spore {
namespace fixtures_detail {

// Rectangular feedback loop: each TURN sends whatever reaches it around the
// next corner.
void loop(World& w, int x0, int y0, int x1, int y1) {
    w.set(x0, y0, Op::Turn, E);
    w.set(x1, y0, Op::Turn, S);
    w.set(x1, y1, Op::Turn, W);
    w.set(x0, y1, Op::Turn, N);
}

Machine pulse() {
    Machine m{"pulse", "SOURCE -> NOTE. Period 4, distance 4: a note every 4 ticks from tick 4.", World{}};
    m.world.set(1, 1, Op::Source, E, 4);
    m.world.set(5, 1, Op::Note, E, 1);
    m.cx = 1, m.cy = 1;
    return m;
}

Machine melody() {
    Machine m{"melody", "SOURCE -> COUNT -> MOD 7 -> NOTE: ascending scale, repeating.", World{}};
    m.world.set(1, 3, Op::Source, E, 2);
    m.world.set(3, 3, Op::Count, E, 35);
    m.world.set(5, 3, Op::Mod, E, 7);
    m.world.set(7, 3, Op::Note, E, 1);
    m.cx = 5, m.cy = 3;
    return m;
}

Machine selfmod() {
    Machine m{"selfmod",
              "COUNT 8 into a GATE; a slow RANDOM moves the GATE threshold through its side value input. "
              "High counts play E, low counts branch S through ADD 2.",
              World{}};
    World& w = m.world;
    w.set(1, 6, Op::Source, E, 2);
    w.set(3, 6, Op::Count, E, 8);
    w.set(5, 6, Op::Gate, E, 4);   // branch R: south; value input from the north
    w.set(8, 6, Op::Note, E, 1); // high route
    w.set(5, 8, Op::Add, S, 2);
    w.set(5, 10, Op::Note, S, 1); // low route
    w.set(5, 1, Op::Source, S, 8);
    w.set(5, 3, Op::Random, S, 8); // new threshold 1-8 every 8 ticks
    m.cx = 5, m.cy = 6;
    return m;
}

Machine echo() {
    Machine m{"echo",
              "RANDOM notes forked into a DELAY 3 echo, a fifth higher, which plays 70% of the time.", World{}};
    World& w = m.world;
    w.set(1, 4, Op::Source, E, 4);
    w.set(3, 4, Op::Random, E, 7);
    w.set(5, 4, Op::Fork, E, 0);   // branch R: south
    w.set(8, 4, Op::Note, E, 1); // dry
    w.set(5, 6, Op::Delay, S, 3);
    w.set(5, 7, Op::Chance, S, 25);
    w.set(5, 8, Op::Add, S, 4);
    w.set(5, 10, Op::Note, S, 1, 4, 1); // wet, keeps the pulse
    m.cx = 5, m.cy = 6;
    return m;
}

Machine feedback() {
    Machine m{"feedback", "Closed 18-cell loop with ADD +1, MOD 7, NOTE. Inject one pulse heading E at the cursor.",
              World{}};
    World& w = m.world;
    loop(w, 2, 2, 8, 5);
    w.set(4, 2, Op::Add, E, 1);
    w.set(5, 2, Op::Mod, E, 7);
    w.set(6, 2, Op::Note, E, 1);
    m.cx = 3, m.cy = 2;
    m.inject = true;
    return m;
}

Machine starter() {
    Machine m{"starter",
              "Melody (ch 1), drums (ch 10: kick/snare/clap), bass loop (ch 2, inject at cursor heading E).",
              World{}};
    World& w = m.world;
    w.set(0, 1, Op::Source, E, 2);
    w.set(2, 1, Op::Count, E, 35);
    w.set(4, 1, Op::Mod, E, 7);
    w.set(6, 1, Op::Note, E, 1);

    w.set(0, 9, Op::Source, E, 2);
    w.set(2, 9, Op::Random, E, 3);
    w.set(4, 9, Op::Note, E, 10, 2); // C minor degrees 0-2 at octave 2: 36/38/39

    loop(w, 8, 4, 13, 7);
    w.set(10, 4, Op::Add, E, 2);
    w.set(11, 4, Op::Mod, E, 7);
    w.set(12, 4, Op::Note, E, 2, 3);
    m.cx = 9, m.cy = 4;
    return m;
}

Machine ambient() {
    Machine m{"ambient", "Unequal paths, soft bells, a held drone and pulse-controlled delay.", World{}};
    World& w = m.world;
    w.bpm = 66;
    w.root = 2;
    w.scale = Scale::MinorPenta;
    w.sound.parts[Track1] = {0, 50, 30, 50, 55, 55, false, 21, 33, kPartPanDefaults[Track1]};
    w.sound.parts[Track2] = {String, 50, 46, 50, 63, 66, false, 54, 60, kPartPanDefaults[Track2]};
    w.sound.parts[Track3] = {Noise, 50, 35, 50, 75, 38, false, 12, 38, kPartPanDefaults[Track3]};
    w.sound.parts[Track4] = {Noise, 50, 33, 50, 38, 35, false, 25, 16, kPartPanDefaults[Track4]};

    w.set(1, 2, Op::Source, E, 13);
    w.set(3, 2, Op::Count, E, 5);
    w.set(5, 2, Op::Chance, E, 27);
    w.set(8, 2, Op::Note, E, 1, 3, 1);
    w.at(8, 2).length = 4;

    w.set(1, 5, Op::Source, E, 7);
    w.set(4, 5, Op::Random, E, 5);
    w.set(6, 5, Op::Fork, E);
    w.set(9, 5, Op::Note, E, 3, 4, 1);
    w.at(9, 5).length = 2;
    w.set(6, 7, Op::Mult, S, 6);
    w.set(6, 8, Op::Add, S, 7);
    w.control(6, 9, S, DelayFeedback);

    w.set(1, 10, Op::Source, E, 29);
    w.set(4, 10, Op::Note, E, 2, 3, 1);
    w.at(4, 10).length = 32;

    w.set(9, 8, Op::Source, E, 11);
    w.set(11, 8, Op::Count, E, 3);
    w.set(13, 8, Op::Chance, E, 22);
    w.set(15, 8, Op::Note, E, 10, 2, 1);
    m.cx = 8;
    m.cy = 2;
    return m;
}

// The app's audio benchmark (README, ADR 0005 §6).
Machine stress() { return *find_machine(machines(), "stress"); }

Machine crossing() {
    Machine m{"crossing", "Follow pulses across the map as they pan a distant tone and change the delay.",
              World(kMapWidth, kMapHeight)};
    World& w = m.world;
    w.bpm = 84;
    w.root = 2;
    w.scale = Scale::MinorPenta;
    w.sound.parts[Track2].delay = 60;
    w.sound.parts[Track3].engine = Noise;
    w.sound.parts[Track3].level = 40;

    w.set(2, 4, Op::Source, E, 19);
    w.set(4, 4, Op::Count, E, 5);
    w.set(8, 4, Op::Note, E, 3, 4);
    w.at(8, 4).length = 2;
    w.set(27, 4, Op::Turn, S);
    w.set(27, 15, Op::Fork, S, 1);
    w.set(37, 15, Op::Mult, E, 6);
    w.set(41, 15, Op::Add, E, 7);
    w.control(46, 15, E, DelayFeedback);
    w.control(52, 15, E, part_control(Track1, Pan));
    w.set(55, 15, Op::Note, E, 1, 4, 1);
    w.set(27, 29, Op::Note, S, 2, 3, 1);
    w.at(27, 29).length = 32;
    m.cx = 8;
    m.cy = 4;
    return m;
}

Machine chords() {
    Machine m{"chords", "Slow open chords in D minor with a pluck on a separate route.", World{}};
    World& w = m.world;
    w.bpm = 72;
    w.root = 2;
    w.sound.parts[Track1].reverb = 55;
    w.set(1, 4, Op::Source, E, 12);
    w.set(4, 4, Op::Count, E, 7);
    w.set(8, 4, Op::Note, E, 10, 3, 1);
    w.at(8, 4).morph = 26; // opened out
    w.at(8, 4).length = 8;
    w.set(2, 8, Op::Source, E, 19);
    w.set(4, 8, Op::Random, E, 7);
    w.set(8, 8, Op::Note, E, 3, 4, 1);
    m.cx = 8;
    m.cy = 4;
    return m;
}

} // namespace fixtures_detail

inline std::vector<Machine> fixtures() {
    using namespace fixtures_detail;
    return {starter(), pulse(), melody(), selfmod(), echo(), feedback(), ambient(), stress(), crossing(), chords()};
}

} // namespace spore
