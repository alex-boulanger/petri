#pragma once

// World persistence (PRD §6): one versioned JSON file with the authored world
// only (cells, BPM, gate, root, scale, seed). No pulses, counters, PRNG
// position or runtime values. Saves are atomic (temp file + rename) and loads
// validate every field before touching the caller's world.

#include "sim.hpp"

#include <string>

namespace spore {

constexpr int kWorldFormatVersion = 5; // 2: pulse options, 3: NOTE parts and sound, 4: mixer, 5: CHORD

std::string world_to_json(const World& w);
// On failure returns false, sets err and leaves `out` untouched.
bool world_from_json(const std::string& json, World& out, std::string& err);

bool save_world(const std::string& path, const World& w, std::string& err);
// Returns false with err empty if the file does not exist.
bool load_world(const std::string& path, World& out, std::string& err);

} // namespace spore
