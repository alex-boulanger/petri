#pragma once

#include "machines.hpp"
#include "midi_out.hpp"

#include <string>
#include <vector>

namespace petri {
// An empty name restores the autosave or opens the ambient factory patch.
int run_gui(const std::vector<Machine>& all, const std::string& name, Transport* midi, bool silent = false);
}
