#pragma once

// World persistence (PRD §6): one versioned JSON file with the authored world
// only (cells, BPM, gate, root, scale, seed). No pulses, counters, PRNG
// position or runtime values. Saves are atomic (temp file + rename) and loads
// validate every field before touching the caller's world.

#include "sim.hpp"

#include <string>

namespace spore {

constexpr int kWorldFormatVersion = 15; // 2: pulse options, 3: NOTE parts and sound, 4: mixer, 5: CHORD, 6: MEET, SWITCH,
                                        // 7: SOURCE emit, NUDGE, 8: DRUNK,
                                        // 9: effects rework (ADR 0005), 10: 0-Z values, four per pulse, PATCH (ADR 0007),
                                        // 11: one value, color and trig per pulse, PAINT (ADR 0008),
                                        // 12: engines, HARMO and MORPH (ADR 0009),
                                        // 13: six colors, settings that listen to them (ADR 0010),
                                        // 14: CYCLE, SPLASH, SORT, BEAT, and PAINT can keep a trig,
                                        // 15: any engine on any track, by name; CHORD is one (ADR 0011)

std::string world_to_json(const World& w);
// On failure returns false, sets err and leaves `out` untouched.
bool world_from_json(const std::string& json, World& out, std::string& err, int* version = nullptr);

bool save_world(const std::string& path, const World& w, std::string& err);
// Returns false with err empty if the file does not exist. `version` gets the
// file's format; older patches are converted to the current one.
bool load_world(const std::string& path, World& out, std::string& err, int* version = nullptr);

// Save slots (ADR 0006) sit next to the autosave: world.json -> world.slot1.json.
constexpr int kSlotCount = 8;
std::string slot_path(const std::string& autosave, int slot); // slot 0..7

} // namespace spore
