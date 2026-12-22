// Twisted Metal III's CARS/*.CAR: a car's shapes, textures and own sounds.
#pragma once
#include "vehicle.h"

namespace nativetm::vehicles {

bool read_car(const std::vector<uint8_t>& file, Vehicle& out, std::string& err);

}  // namespace nativetm::vehicles
