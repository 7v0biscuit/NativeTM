// Twisted Metal III and 4 draw a car without sorting its faces by depth: it is
// split into parts, and the file says in which order to paint them for each of
// 16 places it can be seen from. This turns any vehicle into that.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "vehicle.h"

namespace nativetm::vehicles {

struct PaintedFace {
    int corners = 4;
    std::array<uint8_t, 4> vertex{};              // in its part
    std::array<std::array<uint8_t, 2>, 4> uv{};
    uint16_t clut = 0, page = 0;
    bool one_sided = false;
};

struct PaintedPart {
    int wheel = -1;                   // 0 to 3: front left, front right, back left, back right
    std::array<int, 3> middle{};      // in the games' axes: right, down, forward
    std::vector<std::array<int, 3>> vertices;  // a wheel's are about its middle
    std::vector<PaintedFace> faces;
};

struct PaintedModel {
    std::vector<PaintedPart> parts;
    std::array<std::vector<uint8_t>, 16> order;  // farthest first
    float wrong = 0;  // how much of the car's pixels something behind them covers, on average
    size_t faces() const;
    size_t vertices() const;
};

struct PaintedCar {
    PaintedModel near, far, box;  // box: for so far away that it's a few pixels
    int x = 0, y = 0, width = 0, height = 0;  // the picture's place in video memory, in words
    std::vector<uint16_t> picture;            // palettes included
    std::array<std::array<int, 3>, 3> guns{};  // where its shots leave from: left, right and middle
    float scale = 1;
    // Its shadow, when it was asked for: where in the picture (corners
    // included), and the palette and page it is drawn with.
    struct Shadow {
        uint8_t u0 = 0, v0 = 0, u1 = 0, v1 = 0;
        uint16_t clut = 0, page = 0;
    } shadow;
};

// `length`: how long the car should be. The picture gets the place given,
// which must start on a texture page (a multiple of 64 words). `most_palettes`:
// 0 for as many as the picture has room for.
bool paint_car(const Vehicle& car, float length, int x, int y, int width, int height, PaintedCar& out, std::string& err, bool with_shadow = false,
               int most_palettes = 0);

// Numbers of a Twisted Metal III car, as its stats call them; below 0: the host's.
struct CarNumbers {
    long long armor = -1, engine_power = -1, ram_damage_given = -1, ram_damage_taken = -1;
};

// The car as a Twisted Metal III car file. How it handles and sounds comes
// from `host`, a car file of that game.
bool write_car(const PaintedCar& car, const CarNumbers& numbers, const std::vector<uint8_t>& host, std::vector<uint8_t>& out, std::string& err);

// The car as a Twisted Metal 4 car file. Its special, sounds, exhausts and
// how the computer drives it come from `host`, a car file of that game.
// `numbers`: where each is in the file, such as "physics/maxAxleTorque".
bool write_mr_car(const PaintedCar& car, const std::vector<std::pair<std::string, long long>>& numbers, const std::vector<uint8_t>& host,
                  std::vector<uint8_t>& out, std::string& err);

}  // namespace nativetm::vehicles
