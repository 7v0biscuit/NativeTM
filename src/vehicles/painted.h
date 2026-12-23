// Twisted Metal III and 4 draw a car without sorting its faces by depth: it is
// split into parts, and the file says in which order to paint them for each of
// 16 places it can be seen from. This turns any vehicle into that.
#pragma once
#include <array>
#include <cstdint>
#include <string>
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
    size_t faces() const;
    size_t vertices() const;
};

struct PaintedCar {
    PaintedModel near, far, box;  // box: for so far away that it's a few pixels
    int x = 0, y = 0, width = 0, height = 0;  // the picture's place in video memory, in words
    std::vector<uint16_t> picture;            // palettes included
    float scale = 1;
};

// `length`: how long the car should be. The picture gets the place given,
// which must start on a texture page (a multiple of 64 words).
bool paint_car(const Vehicle& car, float length, int x, int y, int width, int height, PaintedCar& out, std::string& err);

}  // namespace nativetm::vehicles
