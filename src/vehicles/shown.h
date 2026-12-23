// An imported vehicle as a game's car select shows it: a file with its shape
// and picture that NativeTM draws in place of the car the game would show.
#pragma once
#include <string>

#include "vehicle.h"

namespace nativetm::vehicles {

// How long a shown car of the game's usual length is, in the file's units.
constexpr float kShownLength = 4096;

// `length`: how long this one is, in those units. False when it has no shapes.
bool shown_file(const Vehicle& car, const std::string& game, float length, std::vector<uint8_t>& out, std::string& err);

}  // namespace nativetm::vehicles
