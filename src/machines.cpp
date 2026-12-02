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
    Machine m{"pulse", "SOURCE -> OUTPUT. Period 4, distance 4: a note every 4 ticks from tick 4.", World{}};
    m.world.set(1, 1, Op::Source, E, 4);
    m.world.set(5, 1, Op::Output, E, 1);
    m.cx = 1, m.cy = 1;
    return m;
}

Machine melody() {
    Machine m{"melody", "SOURCE -> COUNT -> MOD 7 -> OUTPUT: ascending scale, repeating.", World{}};
    m.world.set(1, 3, Op::Source, E, 2);
    m.world.set(3, 3, Op::Count);
    m.world.set(5, 3, Op::Mod, E, 7);
    m.world.set(7, 3, Op::Output, E, 1);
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
    w.set(8, 6, Op::Output, E, 1); // high route
    w.set(5, 8, Op::Add, S, 2);
    w.set(5, 10, Op::Output, S, 1); // low route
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
    w.set(8, 4, Op::Output, E, 1); // dry
    w.set(5, 6, Op::Delay, S, 3);
    w.set(5, 7, Op::Chance, S, 70);
    w.set(5, 8, Op::Add, S, 4);
    w.set(5, 10, Op::Output, S, 1, 4, 1); // wet, keeps the pulse
    m.cx = 5, m.cy = 6;
    return m;
}

Machine feedback() {
    Machine m{"feedback", "Closed 18-cell loop with ADD +1, MOD 7, OUTPUT. Inject one pulse heading E at the cursor.",
              World{}};
    World& w = m.world;
    loop(w, 2, 2, 8, 5);
    w.set(4, 2, Op::Add, E, 1);
    w.set(5, 2, Op::Mod, E, 7);
    w.set(6, 2, Op::Output, E, 1);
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
    w.set(6, 1, Op::Output, E, 1);

    w.set(0, 9, Op::Source, E, 2);
    w.set(2, 9, Op::Random, E, 3);
    w.set(4, 9, Op::Output, E, 10, 2); // C minor degrees 0-2 at octave 2: 36/38/39

    loop(w, 8, 4, 13, 7);
    w.set(10, 4, Op::Add, E, 2);
    w.set(11, 4, Op::Mod, E, 7);
    w.set(12, 4, Op::Output, E, 2, 3);
    m.cx = 9, m.cy = 4;
    return m;
}

} // namespace

std::vector<Machine> machines() { return {starter(), pulse(), melody(), selfmod(), echo(), feedback()}; }

const Machine* find_machine(const std::vector<Machine>& all, const std::string& name) {
    for (const Machine& m : all)
        if (m.name == name) return &m;
    return nullptr;
}

} // namespace spore
