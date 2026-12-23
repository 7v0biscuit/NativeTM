// A vehicle as every game's reader produces it and every game's writer takes
// it: parts with their place on the car, textures already turned into plain
// colours, and nothing left of the format it came from.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace nativetm::vehicles {

struct Vec3 {
    float x = 0, y = 0, z = 0;
};

// A turn and a move: p -> m * p + t.
struct Transform {
    std::array<float, 9> m{1, 0, 0, 0, 1, 0, 0, 0, 1};
    Vec3 t;
    Vec3 apply(Vec3 p) const;
    Transform then_inside(const Transform& child) const;  // this * child
};

struct Texture {
    int width = 0, height = 0;
    std::vector<uint32_t> pixels;  // 0xAABBGGRR; alpha 0: a hole
};

enum class Blend : uint8_t { solid, half, add, subtract, quarter };

struct Face {
    int corners = 3;                     // 3 or 4; four go 0-1-2 and 2-1-3
    std::array<uint16_t, 4> vertex{};    // in the part's list
    std::array<std::array<uint8_t, 3>, 4> colour{};  // 128 leaves a texture as it is
    int texture = -1;                    // -1: plain colour
    std::array<std::array<float, 2>, 4> uv{};        // in texels
    Blend blend = Blend::solid;
    bool lit = false;
    bool one_sided = false;  // not drawn from behind
    bool facing = false;     // a flat picture that always turns to the viewer
};

struct Part {
    Transform place;  // on the car
    bool wheel = false;  // rolls about its own x axis
    bool light = false;  // only see-through faces: headlight beams, glows, shadows
    std::vector<Vec3> vertices;
    std::vector<Face> faces;
};

struct Vehicle {
    std::vector<Part> parts;
    std::vector<Texture> textures;
    // The box around every part that isn't light.
    Vec3 low, high;
    void measure();
    // The same without what sticks out, like an aerial: the box that holds all
    // but a hundredth of the surface on every side.
    void body(Vec3& from, Vec3& to) const;
    void find_wheels();
    void sink_backings();
    void seat_aerial();
    size_t face_count() const;
};

}  // namespace nativetm::vehicles
