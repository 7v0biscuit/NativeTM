#include "shown.h"

#include <algorithm>
#include <cmath>

#include "painted.h"

namespace nativetm::vehicles {
namespace {

// Video memory that nothing on the game's car select uses, in words.
struct Place {
    int x, y, width, height;
};
Place free_place(const std::string& game) {
    if (game == "tm1") return {704, 288, 192, 64};
    if (game == "tm2") return {896, 352, 64, 160};
    if (game == "tm3") return {256, 448, 192, 64};
    if (game == "tm4") return {704, 64, 192, 64};
    return {704, 256, 192, 64};
}

}  // namespace

bool shown_file(const Vehicle& car, const std::string& game, float length, std::vector<uint8_t>& out, std::string& err) {
    const Place at = free_place(game);
    PaintedCar painted;
    if (!paint_car(car, length, at.x, at.y, at.width, at.height, painted, err)) return false;
    std::vector<std::array<int, 3>> points;
    std::vector<uint8_t> faces;
    const auto num = [](std::vector<uint8_t>& to, uint32_t v, int n) {
        for (int i = 0; i < n; ++i) to.push_back(uint8_t(v >> (8 * i)));
    };
    size_t count = 0;
    for (const PaintedPart& p : painted.near.parts) {
        const size_t first = points.size();
        const bool turned = p.wheel >= 0 && p.wheel & 1;  // see PaintedPart: the right wheels face the other way
        const std::array<int, 3> about = p.wheel >= 0 ? p.middle : std::array<int, 3>{};
        for (const auto& v : p.vertices)
            points.push_back({about[0] + (turned ? -v[0] : v[0]), about[1] + v[1], about[2] + (turned ? -v[2] : v[2])});
        for (const PaintedFace& f : p.faces) {
            for (size_t c = 0; c < 4; ++c) num(faces, c < size_t(f.corners) ? uint32_t(first + f.vertex[c]) : 0xFFFFu, 2);
            for (size_t c = 0; c < 4; ++c) faces.push_back(f.uv[c][0]), faces.push_back(f.uv[c][1]);
            num(faces, f.clut, 2), num(faces, f.page, 2);
            num(faces, f.one_sided ? 1 : 0, 4);
            ++count;
        }
    }
    if (points.empty() || points.size() > 0xFFFE) {
        err = "the vehicle has no shapes";
        return false;
    }
    int ground = -(1 << 30);  // down is the second axis
    for (const auto& p : points) ground = std::max(ground, p[1]);
    out.clear();
    num(out, 0x534D544E, 4);  // "NTMS"
    for (int v : {painted.x, painted.y, painted.width, painted.height}) num(out, uint32_t(v), 2);
    num(out, uint32_t(points.size()), 4), num(out, uint32_t(count), 4);
    for (const auto& p : points)
        for (const int v : {p[0], ground - p[1], p[2], 0}) num(out, uint16_t(int16_t(std::clamp(v, -32767, 32767))), 2);  // right, up, forward
    out.insert(out.end(), faces.begin(), faces.end());
    for (const uint16_t v : painted.picture) num(out, v, 2);
    return true;
}

}  // namespace nativetm::vehicles
