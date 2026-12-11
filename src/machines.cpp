#include "machines.hpp"

namespace spore {
namespace {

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
    m.world.set(3, 3, Op::Count);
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
    w.set(5, 7, Op::Chance, S, 70);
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
    w.set(2, 1, Op::Count);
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
    w.sound.parts[Tone] = {0, 30, 55, 55, false, 21, 33, kPartPanDefaults[Tone]};
    w.sound.parts[Pluck] = {0, 46, 63, 66, false, 54, 60, kPartPanDefaults[Pluck]};
    w.sound.parts[Drone] = {1, 35, 75, 38, false, 12, 38, kPartPanDefaults[Drone]};
    w.sound.parts[Percussion] = {0, 33, 38, 35, false, 25, 16, kPartPanDefaults[Percussion]};

    w.set(1, 2, Op::Source, E, 13);
    w.set(3, 2, Op::Count, E, 5);
    w.set(5, 2, Op::Chance, E, 76);
    w.set(8, 2, Op::Note, E, 1, 3, 1);
    w.at(8, 2).length = 4;

    w.set(1, 5, Op::Source, E, 7);
    w.set(4, 5, Op::Random, E, 5);
    w.set(6, 5, Op::Fork, E);
    w.set(9, 5, Op::Note, E, 3, 4, 1);
    w.at(9, 5).length = 2;
    w.set(6, 7, Op::Mult, S, 16);
    w.set(6, 8, Op::Add, S, 20);
    w.set(6, 9, Op::Control, S, DelayFeedback);

    w.set(1, 10, Op::Source, E, 29);
    w.set(4, 10, Op::Note, E, 2, 3, 1);
    w.at(4, 10).length = 32;

    w.set(9, 8, Op::Source, E, 11);
    w.set(11, 8, Op::Count, E, 3);
    w.set(13, 8, Op::Chance, E, 64);
    w.set(15, 8, Op::Note, E, 10, 2, 1);
    m.cx = 8;
    m.cy = 2;
    return m;
}

Machine stress() {
    Machine m{"stress", "Audio benchmark with twelve voices, both effects, and long pulse routes.",
              World(kMapWidth, kMapHeight)};
    World& w = m.world;
    w.bpm = 200;
    w.sound.fx = {100, 100};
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

Machine crossing() {
    Machine m{"crossing", "Follow pulses across the map as they pan a distant tone and change the delay.",
              World(kMapWidth, kMapHeight)};
    World& w = m.world;
    w.bpm = 84;
    w.root = 2;
    w.scale = Scale::MinorPenta;
    w.sound.parts[Pluck].delay = 60;
    w.sound.parts[Drone].preset = 1;
    w.sound.parts[Drone].level = 40;

    w.set(2, 4, Op::Source, E, 19);
    w.set(4, 4, Op::Count, E, 5);
    w.set(8, 4, Op::Note, E, 3, 4);
    w.at(8, 4).length = 2;
    w.set(27, 4, Op::Turn, S);
    w.set(27, 15, Op::Fork, S, 1);
    w.set(37, 15, Op::Mult, E, 16);
    w.set(41, 15, Op::Add, E, 20);
    w.set(46, 15, Op::Control, E, DelayFeedback);
    w.set(52, 15, Op::Control, E, part_control(Tone, Pan));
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
    w.sound.parts[Tone].reverb = 55;
    w.set(1, 4, Op::Source, E, 12);
    w.set(4, 4, Op::Count, E, 7);
    w.set(8, 4, Op::Chord, E, 1, 3, 1);
    w.at(8, 4).voicing = ChordVoicing::Open;
    w.at(8, 4).length = 8;
    w.set(2, 8, Op::Source, E, 19);
    w.set(4, 8, Op::Random, E, 7);
    w.set(8, 8, Op::Note, E, 3, 4, 1);
    m.cx = 8;
    m.cy = 4;
    return m;
}

} // namespace

std::vector<Machine> machines() {
    return {starter(), pulse(), melody(), selfmod(), echo(), feedback(), ambient(), stress(), crossing(), chords()};
}

const Machine* find_machine(const std::vector<Machine>& all, const std::string& name) {
    for (const Machine& m : all)
        if (m.name == name) return &m;
    return nullptr;
}

} // namespace spore
