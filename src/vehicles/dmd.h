// Reads Twisted Metal's and Twisted Metal 2's models (DMD) and their textures
// (TMS). Both come from the player's disc, so nothing in them is trusted.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "vehicle.h"

namespace nativetm::vehicles {

// How many models the file lists: Twisted Metal keeps all its cars in one.
int dmd_model_count(const std::vector<uint8_t>& dmd);

// Model `index`, in full detail. False, with a reason, when it isn't one.
bool read_dmd(const std::vector<uint8_t>& dmd, const std::vector<uint8_t>& tms, int index, Vehicle& out,
              std::string& err);

}  // namespace nativetm::vehicles
