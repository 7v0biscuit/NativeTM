// The sound of a vehicle's engine, taken along to another game. Twisted Metal
// 4 has one for each car, Twisted Metal III three and Small Brawl a toy's
// motor for all; the first two games play no engines at all.
#pragma once
#include <functional>

#include "garage.h"

namespace nativetm::vehicles {

struct Engine {
    std::vector<int16_t> samples;
    size_t loop = 0;    // where it goes round to
    double rate = 0;    // samples a second while the car stands still
};

using ReadFile = std::function<bool(const std::string& path, std::vector<uint8_t>& out)>;

// False when the vehicle has none, or its game doesn't play engines.
bool read_engine(const std::string& game, const std::string& vehicle, const ReadFile& read, Engine& out);

// A file with the engine, tuned and as loud as `host`, the game's own that it
// plays instead of. `tag`, 12 characters or none: what the game's own begins
// with instead, for it to be told by (see tag_engine).
std::vector<uint8_t> engine_file(const Engine& own, const Engine& host, const std::string& tag);

// Puts the tag in the engine sound of one of Twisted Metal 4's car files.
bool tag_engine(std::vector<uint8_t>& car_file, const std::string& tag);

}  // namespace nativetm::vehicles
