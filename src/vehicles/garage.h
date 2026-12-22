// The launcher's Vehicles page: which vehicles a game has, and one of them
// with its model and numbers as the player's mods leave them.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "vehicle.h"

namespace nativetm::vehicles {

struct GarageVehicle {
    std::string id;     // its group in the stats file
    std::string name;
    std::string model, textures;  // files on the disc; no textures when the model holds them
    int index = 0;                // in the model file
    std::vector<std::string> bios;  // pages about its driver: pictures on the disc
};
// Empty for a game whose models can't be read yet.
std::vector<GarageVehicle> garage_vehicles(const std::string& game);

struct NamedNumber {
    std::string name;  // "axel.armor"
    long long value = 0;
};

struct GarageStat {
    std::string name, label;
    long long original = 0, value = 0;
    float share = 0;  // of the highest in the game, 0 to 1
    bool changed() const { return value != original; }
};

// The vehicle's own stats, in the order the game's settings list them, with
// the changes a stats mod makes. Lines the game would refuse are left out.
std::vector<GarageStat> garage_stats(const std::string& vehicle, const std::vector<NamedNumber>& originals,
                                     const std::string& stats_file);
// How many of the game's numbers a stats mod changes.
int changed_numbers(const std::vector<NamedNumber>& originals, const std::string& stats_file);
// A fresh stats file: every number, none changed.
std::string stats_template(const std::vector<NamedNumber>& originals);

// A TIM picture, as the bios are.
struct Page {
    int width = 0, height = 0;
    std::vector<uint32_t> pixels;  // 0xAABBGGRR
};
bool read_page(const std::vector<uint8_t>& tim, Page& out);

// read gives a file's bytes: the player's replacement when there is one, the
// disc's otherwise.
bool load_garage_car(const GarageVehicle& which, const std::function<bool(const std::string&, std::vector<uint8_t>&)>& read,
                     Vehicle& out, std::string& err);

}  // namespace nativetm::vehicles
