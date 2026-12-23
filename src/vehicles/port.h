// Turns a vehicle from any of the games into one for the first two games.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "vehicle.h"

namespace nativetm::vehicles {

// `host_dmd` and `host_tms` are a vehicle of Twisted Metal 2. The result keeps
// their lights-out wreck, shield and shared images, and has the new car's
// shapes and skin. `scale` turns the car's units into Twisted Metal 2's;
// `skin` numbers its image, and must differ from every other vehicle's.
bool port_to_tm2(const Vehicle& car, float scale, uint32_t skin, const std::vector<uint8_t>& host_dmd,
                 const std::vector<uint8_t>& host_tms, std::vector<uint8_t>& dmd, std::vector<uint8_t>& tms,
                 std::string& err);

// The first game keeps its cars in every level's own file, so there this makes
// a body that NativeTM puts over a car's once the level is loaded. It stands
// on 0. The file, all little-endian: "NTM1", how many corners and faces it has
// and how many bytes the faces take; 256 colours; a picture of 128 by 128; the
// corners, whole and dented; the faces, whole and dented.
bool port_to_tm1(const Vehicle& car, float scale, std::vector<uint8_t>& out, std::string& err);

}  // namespace nativetm::vehicles
