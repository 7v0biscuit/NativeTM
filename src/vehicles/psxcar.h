// Small Brawl's CAR/*.PSX: a car's textures, then its shapes as they lie in
// the console's memory.
#pragma once
#include "vehicle.h"

namespace nativetm::vehicles {

bool read_psx_car(const std::vector<uint8_t>& file, Vehicle& out, std::string& err);

}  // namespace nativetm::vehicles
