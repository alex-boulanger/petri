#pragma once

// Machines in the MENU load list (ADR 0002 §5). Test fixtures live in tests/fixtures.hpp.

#include "sim.hpp"

#include <string>
#include <vector>

namespace spore {

struct Machine {
    std::string name, about;
    World world;
    int cx = 0, cy = 0;          // suggested cursor
    bool inject = false;         // feedback: inject at (cx, cy) heading inject_dir to start
    int inject_dir = E;
};

std::vector<Machine> machines();
const Machine* find_machine(const std::vector<Machine>& all, const std::string& name);

} // namespace spore
