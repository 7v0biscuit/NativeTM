// Small Brawl's CAR/*.PSX: a car's textures, then its shapes as they lie in
// the console's memory.
#pragma once
#include "vehicle.h"

namespace nativetm::vehicles {

bool read_psx_car(const std::vector<uint8_t>& file, Vehicle& out, std::string& err);

// The car as a car file of that game, built from `host`, one of its own: the
// special, glows and collision box are the host's. `length`: how long it
// should be, in the game's units.
bool write_psx_car(const Vehicle& car, float length, const std::vector<uint8_t>& host, std::vector<uint8_t>& out, std::string& err);

}  // namespace nativetm::vehicles
