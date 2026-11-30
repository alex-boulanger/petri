#include "machines.hpp"

namespace spore {
namespace {

// Rectangular feedback loop: each TURN receives from behind its mounting and
// redirects the pulse around the next corner.
void loop(World& w, int x0, int y0, int x1, int y1) {
    w.set(x0, y0, Op::Turn, N, E);
    w.set(x1, y0, Op::Turn, E, S);
    w.set(x1, y1, Op::Turn, S, W);
    w.set(x0, y1, Op::Turn, W, N);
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
              "A branch drives TURN's side value inputs; a second SOURCE supplies its data. TURN chooses a note route.",
              World{}};
    World& w = m.world;
    w.set(1, 6, Op::Source, E, 2);
    w.set(3, 6, Op::Fork, E, 1);   // branch L: north
    w.set(3, 5, Op::Every, N, 4);
    w.set(3, 4, Op::Random, N, 4);
    w.set(3, 3, Op::Turn, N, E);
    w.set(6, 3, Op::Fork, E, 0);   // branch R: south, into TURN's side input
    w.set(4, 6, Op::Source, E, 2); // independent data stream
    w.set(6, 6, Op::Turn, E, E);
    w.set(8, 6, Op::Output, E, 1); // E route
    w.set(6, 8, Op::Add, S, 2);
    w.set(6, 9, Op::Output, S, 1);
    m.cx = 6, m.cy = 6;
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

std::vector<Machine> machines() { return {starter(), pulse(), melody(), selfmod(), feedback()}; }

const Machine* find_machine(const std::vector<Machine>& all, const std::string& name) {
    for (const Machine& m : all)
        if (m.name == name) return &m;
    return nullptr;
}

} // namespace spore
