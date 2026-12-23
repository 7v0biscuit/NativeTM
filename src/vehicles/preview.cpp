#include "preview.h"

#include <algorithm>
#include <cmath>

namespace nativetm::vehicles {
namespace {

constexpr int kSamples = 2;  // each way, for smooth edges

struct Corner {
    float x = 0, y = 0, z = 0;  // z: nearness, for the depth test
    float u = 0, v = 0;
    std::array<float, 3> c{};
};

struct Target {
    int w, h;
    std::vector<float> depth;
    std::vector<uint32_t> colour;
};

uint32_t pack(float r, float g, float b, uint32_t a = 0xFF000000u) {
    const auto q = [](float v) { return uint32_t(std::clamp(v, 0.f, 255.f)); };
    return a | q(r) | q(g) << 8 | q(b) << 16;
}

void triangle(Target& t, const Corner& a, const Corner& b, const Corner& c, const Texture* tex, Blend blend) {
    const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (!std::isfinite(area) || std::fabs(area) < 1e-4f) return;
    const int x0 = std::max(0, int(std::floor(std::min({a.x, b.x, c.x})))),
              x1 = std::min(t.w - 1, int(std::ceil(std::max({a.x, b.x, c.x}))));
    const int y0 = std::max(0, int(std::floor(std::min({a.y, b.y, c.y})))),
              y1 = std::min(t.h - 1, int(std::ceil(std::max({a.y, b.y, c.y}))));
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            const float px = float(x) + 0.5f, py = float(y) + 0.5f;
            const float wa = ((b.x - px) * (c.y - py) - (b.y - py) * (c.x - px)) / area;
            const float wb = ((c.x - px) * (a.y - py) - (c.y - py) * (a.x - px)) / area;
            const float wc = 1 - wa - wb;
            if (wa < 0 || wb < 0 || wc < 0) continue;
            const float z = wa * a.z + wb * b.z + wc * c.z;
            const size_t at = size_t(y) * size_t(t.w) + size_t(x);
            if (z <= t.depth[at]) continue;
            float r = wa * a.c[0] + wb * b.c[0] + wc * c.c[0], g = wa * a.c[1] + wb * b.c[1] + wc * c.c[1],
                  l = wa * a.c[2] + wb * b.c[2] + wc * c.c[2];
            if (tex) {
                const int u = std::clamp(int(wa * a.u + wb * b.u + wc * c.u), 0, tex->width - 1),
                          v = std::clamp(int(wa * a.v + wb * b.v + wc * c.v), 0, tex->height - 1);
                const uint32_t s = tex->pixels[size_t(v) * size_t(tex->width) + size_t(u)];
                if (!(s >> 24)) continue;
                r *= float(s & 255) / 128.f, g *= float(s >> 8 & 255) / 128.f, l *= float(s >> 16 & 255) / 128.f;
            }
            if (blend == Blend::solid) {
                t.depth[at] = z;
                t.colour[at] = pack(r, g, l);
                continue;
            }
            const uint32_t under = t.colour[at];
            const float ur = float(under & 255), ug = float(under >> 8 & 255), ub = float(under >> 16 & 255);
            const float k = blend == Blend::half ? 0.5f : blend == Blend::quarter ? 0.25f : blend == Blend::add ? 1.f : -1.f;
            const float keep = blend == Blend::half ? 0.5f : 1.f;
            if (!(under >> 24) && blend == Blend::subtract) continue;
            t.colour[at] = pack(ur * keep + r * k, ug * keep + g * k, ub * keep + l * k);
        }
}

}  // namespace

void draw_preview(const Vehicle& car, const PreviewView& view, int width, int height, Image& out) {
    out.width = std::max(1, width);
    out.height = std::max(1, height);
    Target t{out.width * kSamples, out.height * kSamples, {}, {}};
    t.depth.assign(size_t(t.w) * size_t(t.h), -1e30f);
    t.colour.assign(t.depth.size(), 0);

    // Turned round its middle, the car stays inside a cylinder.
    const Vec3 mid{(car.low.x + car.high.x) / 2, (car.low.y + car.high.y) / 2, (car.low.z + car.high.z) / 2};
    const float round = std::hypot(car.high.x - car.low.x, car.high.y - car.low.y) / 2;
    const float tall = (car.high.z - car.low.z) / 2;
    const float ct = std::cos(view.turn), st = std::sin(view.turn), cp = std::cos(view.tilt), sp = std::sin(view.tilt);
    const float need_y = tall * std::fabs(cp) + round * std::fabs(sp);
    const float scale = 0.94f / std::max({round / (float(t.w) / 2), need_y / (float(t.h) / 2), 1e-6f});

    out.ground = 0.5f + tall * cp * scale / float(t.h);

    struct Shown {
        const Face* face;
        std::array<Corner, 4> c;
    };
    std::vector<Shown> glass;
    std::vector<Vec3> world, eye;
    for (const Part& part : car.parts) {
        if (part.light) continue;
        world.clear();
        eye.clear();
        // Forward is along +y; a wheel turned to face the other way rolls the other way round.
        const float roll = part.place.m[0] < 0 ? view.wheels : -view.wheels;
        const float cw = std::cos(roll), sw = std::sin(roll);
        for (Vec3 v : part.vertices) {
            if (part.wheel) v = {v.x, v.y * cw - v.z * sw, v.y * sw + v.z * cw};  // on its axle
            const Vec3 p = part.place.apply(v);
            world.push_back(p);
            const float x = p.x - mid.x, y = p.y - mid.y, z = p.z - mid.z;
            const float rx = x * ct - y * st, ry = x * st + y * ct;
            eye.push_back({float(t.w) / 2 + rx * scale, float(t.h) / 2 - (z * cp + ry * sp) * scale, z * sp - ry * cp});
        }
        for (const Face& f : part.faces) {
            Shown s{&f, {}};
            // Light from above and a little to one side, the same on both faces.
            const Vec3 &a = world[f.vertex[0]], &b = world[f.vertex[1]], &c = world[f.vertex[2]];
            const Vec3 e{b.x - a.x, b.y - a.y, b.z - a.z}, g{c.x - a.x, c.y - a.y, c.z - a.z};
            Vec3 n{e.y * g.z - e.z * g.y, e.z * g.x - e.x * g.z, e.x * g.y - e.y * g.x};
            const float len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
            float light = 1;
            if (f.lit && !f.facing && len > 0) {
                const float rx = (n.x * ct - n.y * st) / len;
                light = 0.62f + 0.38f * std::fabs(n.z / len) + 0.12f * std::fabs(rx);
            }
            for (size_t k = 0; k < size_t(f.corners); ++k) {
                const Vec3& p = eye[f.vertex[k]];
                s.c[k] = {p.x, p.y, p.z, f.uv[k][0], f.uv[k][1], {}};
                for (size_t q = 0; q < 3; ++q) s.c[k].c[q] = float(f.colour[k][q]) * light;
            }
            if (f.facing) {
                Vec3 m;
                for (uint16_t k : f.vertex) m = {m.x + eye[k].x / 4, m.y + eye[k].y / 4, m.z + eye[k].z / 4};
                const Vec3 &p = world[f.vertex[0]], &q = world[f.vertex[1]], &r = world[f.vertex[2]];
                const float w = std::hypot(q.x - p.x, q.y - p.y) / 2 * scale, h = std::fabs(r.z - p.z) / 2 * scale;
                for (size_t k = 0; k < 4; ++k) s.c[k].x = m.x + (k & 1 ? w : -w), s.c[k].y = m.y + (k & 2 ? h : -h), s.c[k].z = m.z;
            }
            if (f.one_sided && (s.c[1].x - s.c[0].x) * (s.c[2].y - s.c[0].y) - (s.c[1].y - s.c[0].y) * (s.c[2].x - s.c[0].x) <= 0)
                continue;
            if (f.blend != Blend::solid) {
                glass.push_back(s);
                continue;
            }
            const Texture* tex = f.texture >= 0 ? &car.textures[size_t(f.texture)] : nullptr;
            triangle(t, s.c[0], s.c[1], s.c[2], tex, f.blend);
            if (f.corners == 4) triangle(t, s.c[2], s.c[1], s.c[3], tex, f.blend);
        }
    }
    // See-through faces go on last, far ones first.
    const auto far = [](const Shown& s) { return s.c[0].z + s.c[1].z + s.c[2].z; };
    std::stable_sort(glass.begin(), glass.end(), [&](const Shown& a, const Shown& b) { return far(a) < far(b); });
    for (const Shown& s : glass) {
        const Texture* tex = s.face->texture >= 0 ? &car.textures[size_t(s.face->texture)] : nullptr;
        triangle(t, s.c[0], s.c[1], s.c[2], tex, s.face->blend);
        if (s.face->corners == 4) triangle(t, s.c[2], s.c[1], s.c[3], tex, s.face->blend);
    }

    out.pixels.assign(size_t(out.width) * size_t(out.height), 0);
    for (int y = 0; y < out.height; ++y)
        for (int x = 0; x < out.width; ++x) {
            uint32_t r = 0, g = 0, b = 0, n = 0;
            for (int j = 0; j < kSamples; ++j)
                for (int i = 0; i < kSamples; ++i) {
                    const uint32_t c = t.colour[size_t(y * kSamples + j) * size_t(t.w) + size_t(x * kSamples + i)];
                    if (!(c >> 24)) continue;
                    r += c & 255, g += c >> 8 & 255, b += c >> 16 & 255, ++n;
                }
            if (n)
                out.pixels[size_t(y) * size_t(out.width) + size_t(x)] =
                    (n * 255 / (kSamples * kSamples)) << 24 | r / n | g / n << 8 | b / n << 16;
        }
}

}  // namespace nativetm::vehicles
