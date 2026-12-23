// Draws a vehicle into an image: the launcher's turning preview.
#pragma once
#include <cstdint>
#include <vector>

#include "vehicle.h"

namespace nativetm::vehicles {

struct PreviewView {
    float turn = 0;   // radians round the car
    float tilt = 0.35f;  // radians down onto it
    float wheels = 0;    // radians the wheels have rolled forward
};

struct Image {
    int width = 0, height = 0;
    std::vector<uint32_t> pixels;  // 0xAABBGGRR, clear where the car isn't
    float ground = 0.5f;  // how far down it the ground is, under the car's middle
};

// The whole car fits the image at every turn, and stands still in its middle.
void draw_preview(const Vehicle& v, const PreviewView& view, int width, int height, Image& out);

}  // namespace nativetm::vehicles
