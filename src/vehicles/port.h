// Turns a vehicle from any of the games into Twisted Metal 2's own files.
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

}  // namespace nativetm::vehicles
