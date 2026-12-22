// A vehicle as files other programs open: a model, its textures, its sounds.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "garage.h"
#include "sounds.h"

namespace nativetm::vehicles {

std::vector<uint8_t> png_file(int width, int height, const std::vector<uint32_t>& pixels);  // 0xAABBGGRR
// File names and contents: vehicle.obj, vehicle.mtl, texture-1.png and so on,
// sound-1.wav, bio-1.png. The vehicle stands on the ground, 4.5 units long.
std::map<std::string, std::vector<uint8_t>> share_files(const Vehicle& car, const std::vector<Sound>& sounds,
                                                        const std::vector<Page>& bios);

}  // namespace nativetm::vehicles
