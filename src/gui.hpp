#pragma once

#include "machines.hpp"
#include "midi_out.hpp"

#include <string>
#include <vector>

namespace spore {
// Empty name: restore the autosaved patch (PRD §6), else start from "pulse".
int run_gui(const std::vector<Machine>& all, const std::string& name, Transport& t);
}
