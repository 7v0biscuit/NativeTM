#include "scene.h"



#include <cmath>
#include <cstdint>
#include <cstring>

namespace nativetm::launcher {

namespace {

constexpr float kPi = 3.14159265358979f;

// The palette: smoke, steel and fire.
const Color kInk = rgb(246, 242, 240);       // main text
const Color kWarm = rgb(214, 204, 202);      // details
const Color kMuted = rgb(158, 146, 146);     // hints
const Color kAccent = rgb(196, 20, 30);      // selection, focus: blood red
const Color kEmber = rgb(214, 48, 52);
const Color kHot = rgb(255, 190, 188);
const Color kBlood = rgb(92, 4, 8);

uint32_t hash(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}
float hash01(uint32_t x) { return float(hash(x) & 0xFFFFFF) / float(0xFFFFFF); }

// Value noise that repeats every `period` cells across, so smoke can tile.
float value_noise(float x, float y, int period, uint32_t seed) {
    const int xi = int(std::floor(x)), yi = int(std::floor(y));
    const float fx = x - float(xi), fy = y - float(yi);
    auto at = [&](int ix, int iy) {
        ix = ((ix % period) + period) % period;
        return hash01(uint32_t(ix) * 73856093u ^ uint32_t(iy) * 19349663u ^ seed);
    };
    const float sx = fx * fx * (3 - 2 * fx), sy = fy * fy * (3 - 2 * fy);
    const float a = at(xi, yi), b = at(xi + 1, yi), c = at(xi, yi + 1), d = at(xi + 1, yi + 1);
    return (a + (b - a) * sx) + ((c + (d - c) * sx) - (a + (b - a) * sx)) * sy;
}

float fbm(float x, float y, int period, uint32_t seed) {
    float sum = 0, amp = 0.5f, norm = 0;
    for (int o = 0; o < 5; ++o) {
        sum += value_noise(x, y, period, seed + uint32_t(o) * 1013u) * amp;
        norm += amp;
        x *= 2;
        y *= 2;
        period *= 2;
        amp *= 0.5f;
    }
    return sum / norm;
}

float ease(float t) {
    t = clamp01(t);
    return 1 - (1 - t) * (1 - t) * (1 - t);
}

// A damped spring: 0 at rest, swinging either side for a moment after age 0.
float punch(float age) {
    if (age < 0 || age > 0.9f) return 0;
    return std::exp(-age * 7.f) * std::sin(age * 26.f);
}

// Fire colour for a heat from 0 (dark red) to 1 (white-hot).
Color fire(float heat) {
    heat = clamp01(heat);
    if (heat < 0.45f) return mix(kBlood, rgb(170, 12, 20), heat / 0.45f);
    if (heat < 0.8f) return mix(rgb(170, 12, 20), rgb(220, 40, 46), (heat - 0.45f) / 0.35f);
    return mix(rgb(220, 40, 46), kHot, (heat - 0.8f) / 0.2f);
}

// exp(-1.4 d^2) from a table: the fire ribbons ask for it a million times a frame.
float gauss(float d2) {
    static constexpr int kSize = 1024;
    static constexpr float kMax = 16.f;
    static const std::vector<float> table = [] {
        std::vector<float> t(kSize + 1);
        for (int i = 0; i <= kSize; ++i) t[size_t(i)] = std::exp(-1.4f * kMax * float(i) / kSize);
        return t;
    }();
    const float f = d2 * (kSize / kMax);
    if (f >= float(kSize)) return 0.f;
    const int i = int(f);
    const float k = f - float(i);
    return table[size_t(i)] + (table[size_t(i) + 1] - table[size_t(i)]) * k;
}

// Set while the band that records hit areas is being drawn.
thread_local bool t_record_hits = false;

}  // namespace

// ---------------------------------------------------------------------------
// Text helpers

std::string ellipsize(const Font& f, const std::string& text, float px, float max_width) {
    if (f.width(text, px) <= max_width) return text;
    const std::string dots = "\xE2\x80\xA6";
    std::vector<int> cps = utf8_codepoints(text);
    std::string out;
    // Shorten by whole code points until it fits with the ellipsis.
    for (size_t n = cps.size(); n > 0; --n) {
        out.clear();
        for (size_t i = 0; i < n; ++i) {
            const int cp = cps[i];
            if (cp < 0x80) out += char(cp);
            else if (cp < 0x800) {
                out += char(0xC0 | (cp >> 6));
                out += char(0x80 | (cp & 0x3F));
            } else if (cp < 0x10000) {
                out += char(0xE0 | (cp >> 12));
                out += char(0x80 | ((cp >> 6) & 0x3F));
                out += char(0x80 | (cp & 0x3F));
            } else {
                out += char(0xF0 | (cp >> 18));
                out += char(0x80 | ((cp >> 12) & 0x3F));
                out += char(0x80 | ((cp >> 6) & 0x3F));
                out += char(0x80 | (cp & 0x3F));
            }
        }
        while (!out.empty() && out.back() == ' ') out.pop_back();
        if (f.width(out + dots, px) <= max_width) return out + dots;
    }
    return dots;
}

std::vector<std::string> wrap(const Font& f, const std::string& text, float px, float max_width) {
    std::vector<std::string> lines;
    std::string current, word;
    auto flush_word = [&]() {
        if (word.empty()) return;
        const std::string candidate = current.empty() ? word : current + " " + word;
        if (!current.empty() && f.width(candidate, px) > max_width) {
            lines.push_back(current);
            current = word;
        } else {
            current = candidate;
        }
        word.clear();
    };
    for (char ch : text) {
        if (ch == ' ') flush_word();
        else word += ch;
    }
    flush_word();
    if (!current.empty()) lines.push_back(current);
    for (std::string& l : lines) l = ellipsize(f, l, px, max_width);
    return lines;
}

// ---------------------------------------------------------------------------
// Icons: clean line art, like the XMB's, drawn from distance fields.

namespace {

template <class Sdf>
void stroke_sdf(Canvas& c, Rect box, float width, Sdf&& sdf, Color col, float alpha) {
    const float half = width * 0.5f;
    c.shade(
        {box.x - width, box.y - width, box.w + 2 * width, box.h + 2 * width},
        [&](float x, float y) { return std::fabs(sdf(x, y)) - half; },
        [&](float, float, float& a) {
            a *= alpha;
            return col;
        });
}

template <class Sdf>
void fill_sdf(Canvas& c, Rect box, Sdf&& sdf, Color col, float alpha) {
    c.shade(box, sdf, [&](float, float, float& a) {
        a *= alpha;
        return col;
    });
}

}  // namespace

void draw_icon(Canvas& c, Icon icon, float cx, float cy, float s, Color col, float alpha) {
    if (alpha <= 0.01f) return;
    const float w = std::max(1.2f, s * 0.075f);  // line weight
    const Rect box{cx - s * 0.5f, cy - s * 0.5f, s, s};
    switch (icon) {
    case Icon::wheel: {
        stroke_circle(c, cx, cy, s * 0.40f, w, col, alpha);
        stroke_circle(c, cx, cy, s * 0.13f, w, col, alpha);
        const float angles[3] = {kPi * 0.5f, kPi * 1.18f, kPi * 1.82f};
        for (float a : angles)
            line(c, cx + std::cos(a) * s * 0.13f, cy + std::sin(a) * s * 0.13f, cx + std::cos(a) * s * 0.40f,
                 cy + std::sin(a) * s * 0.40f, w, col, alpha);
        stroke_arc(c, cx, cy, s * 0.31f, w * 0.6f, kPi * 1.22f, kPi * 1.78f, col, alpha * 0.55f);
        break;
    }
    case Icon::sliders: {
        const float ys[3] = {-0.26f, 0.f, 0.26f}, ks[3] = {-0.14f, 0.18f, -0.02f};
        for (int i = 0; i < 3; ++i) {
            const float y = cy + ys[i] * s, k = cx + ks[i] * s;
            line(c, cx - s * 0.40f, y, k - s * 0.11f, y, w, col, alpha);
            line(c, k + s * 0.11f, y, cx + s * 0.40f, y, w, col, alpha);
            stroke_circle(c, k, y, s * 0.075f, w, col, alpha);
        }
        break;
    }
    case Icon::gamepad: {
        const Rect body{cx - s * 0.36f, cy - s * 0.20f, s * 0.72f, s * 0.30f};
        auto sdf = [&](float x, float y) {
            float d = sd_round_rect(x, y, body, s * 0.14f);
            d = std::min(d, sd_segment(x, y, cx - s * 0.27f, cy, cx - s * 0.33f, cy + s * 0.20f) - s * 0.10f);
            d = std::min(d, sd_segment(x, y, cx + s * 0.27f, cy, cx + s * 0.33f, cy + s * 0.20f) - s * 0.10f);
            return d;
        };
        stroke_sdf(c, box, w, sdf, col, alpha);
        const float dx = cx - s * 0.20f, dy = cy - s * 0.06f, arm = s * 0.075f;
        line(c, dx - arm, dy, dx + arm, dy, w * 0.9f, col, alpha);
        line(c, dx, dy - arm, dx, dy + arm, w * 0.9f, col, alpha);
        fill_circle(c, cx + s * 0.17f, cy - s * 0.09f, s * 0.035f, col, alpha);
        fill_circle(c, cx + s * 0.24f, cy - s * 0.02f, s * 0.035f, col, alpha);
        break;
    }
    case Icon::memcard: {
        const float l = cx - s * 0.27f, r = cx + s * 0.27f, t = cy - s * 0.38f, b = cy + s * 0.38f;
        const float pts[10] = {l, t, r - s * 0.14f, t, r, t + s * 0.14f, r, b, l, b};
        stroke_sdf(c, box, w, [&](float x, float y) { return sd_convex(x, y, pts, 5) + s * 0.02f; }, col, alpha);
        for (int i = 0; i < 4; ++i) {
            const float x = l + s * (0.13f + 0.093f * float(i));
            line(c, x, b - s * 0.22f, x, b - s * 0.10f, w * 0.75f, col, alpha * 0.9f);
        }
        break;
    }
    case Icon::gear: {
        float teeth[8][8];
        for (int i = 0; i < 8; ++i) {
            const float a = float(i) * kPi / 4.f, ca = std::cos(a), sa = std::sin(a);
            const float hw = s * 0.07f, r0 = s * 0.18f, r1 = s * 0.41f;
            const float pts[8] = {cx + ca * r0 - sa * hw, cy + sa * r0 + ca * hw, cx + ca * r1 - sa * hw * 0.8f,
                                  cy + sa * r1 + ca * hw * 0.8f, cx + ca * r1 + sa * hw * 0.8f,
                                  cy + sa * r1 - ca * hw * 0.8f, cx + ca * r0 + sa * hw, cy + sa * r0 - ca * hw};
            std::copy(pts, pts + 8, teeth[i]);
        }
        auto sdf = [&](float x, float y) {
            float d = sd_circle(x, y, cx, cy, s * 0.29f);
            // Only the teeth near this point can be the nearest edge.
            const float ang = std::atan2(y - cy, x - cx);
            const int near = int(std::lround(ang / (kPi / 4.f)));
            for (int k = near - 1; k <= near + 1; ++k) d = std::min(d, sd_convex(x, y, teeth[(k + 8) % 8], 4));
            return d;
        };
        stroke_sdf(c, box, w, sdf, col, alpha);
        stroke_circle(c, cx, cy, s * 0.11f, w, col, alpha);
        break;
    }
    case Icon::play: {
        const float pts[6] = {cx - s * 0.20f, cy - s * 0.27f, cx + s * 0.28f, cy, cx - s * 0.20f, cy + s * 0.27f};
        fill_sdf(c, box, [&](float x, float y) { return sd_convex(x, y, pts, 3) - s * 0.035f; }, col, alpha);
        break;
    }
    case Icon::disc: {
        stroke_circle(c, cx, cy, s * 0.38f, w, col, alpha);
        stroke_circle(c, cx, cy, s * 0.10f, w, col, alpha);
        stroke_arc(c, cx, cy, s * 0.26f, w * 0.7f, -kPi * 0.95f, -kPi * 0.6f, col, alpha * 0.7f);
        break;
    }
    case Icon::option: {
        stroke_circle(c, cx, cy, s * 0.33f, w, col, alpha);
        line(c, cx, cy, cx + s * 0.16f, cy - s * 0.16f, w, col, alpha);
        fill_circle(c, cx, cy, s * 0.06f, col, alpha);
        break;
    }
    case Icon::keyboard: {
        const Rect k{cx - s * 0.42f, cy - s * 0.25f, s * 0.84f, s * 0.50f};
        stroke_round_rect(c, k, s * 0.08f, w, col, alpha);
        for (int row = 0; row < 2; ++row)
            for (int i = 0; i < 5; ++i)
                fill_circle(c, k.x + s * (0.15f + 0.135f * float(i)) + (row ? s * 0.06f : 0.f),
                            k.y + s * (0.14f + 0.12f * float(row)), s * 0.03f, col, alpha);
        line(c, cx - s * 0.18f, k.y + k.h - s * 0.13f, cx + s * 0.18f, k.y + k.h - s * 0.13f, w * 0.8f, col, alpha);
        break;
    }
    case Icon::folder: {
        const float l = cx - s * 0.40f, r = cx + s * 0.40f, t = cy - s * 0.28f, b = cy + s * 0.30f;
        const float pts[12] = {l, t, cx - s * 0.10f, t, cx, t + s * 0.10f, r, t + s * 0.10f, r, b, l, b};
        stroke_sdf(c, box, w, [&](float x, float y) { return sd_convex(x, y, pts, 6) + s * 0.01f; }, col, alpha);
        line(c, l + w, t + s * 0.20f, r - w, t + s * 0.20f, w * 0.7f, col, alpha * 0.7f);
        break;
    }
    case Icon::info: {
        stroke_circle(c, cx, cy, s * 0.38f, w, col, alpha);
        fill_circle(c, cx, cy - s * 0.17f, s * 0.05f, col, alpha);
        line(c, cx, cy - s * 0.04f, cx, cy + s * 0.20f, w * 1.1f, col, alpha);
        break;
    }
    case Icon::wrench: {  // drawn as "rebuild": a circling arrow
        stroke_arc(c, cx, cy, s * 0.30f, w, -kPi * 0.35f, kPi * 1.35f, col, alpha);
        const float a = -kPi * 0.35f, ex = cx + std::cos(a) * s * 0.30f, ey = cy + std::sin(a) * s * 0.30f;
        const float pts[6] = {ex - s * 0.13f, ey - s * 0.05f, ex + s * 0.07f, ey - s * 0.13f, ex + s * 0.06f,
                              ey + s * 0.10f};
        fill_convex(c, pts, 3, col, alpha);
        break;
    }
    case Icon::power: {
        stroke_arc(c, cx, cy + s * 0.03f, s * 0.31f, w, -kPi * 0.28f, kPi * 1.28f, col, alpha);
        line(c, cx, cy - s * 0.38f, cx, cy - s * 0.02f, w, col, alpha);
        break;
    }
    case Icon::monitor: {
        stroke_round_rect(c, {cx - s * 0.40f, cy - s * 0.30f, s * 0.80f, s * 0.48f}, s * 0.05f, w, col, alpha);
        line(c, cx, cy + s * 0.18f, cx, cy + s * 0.31f, w, col, alpha);
        line(c, cx - s * 0.17f, cy + s * 0.32f, cx + s * 0.17f, cy + s * 0.32f, w, col, alpha);
        break;
    }
    case Icon::chip: {
        stroke_round_rect(c, {cx - s * 0.24f, cy - s * 0.24f, s * 0.48f, s * 0.48f}, s * 0.06f, w, col, alpha);
        stroke_round_rect(c, {cx - s * 0.09f, cy - s * 0.09f, s * 0.18f, s * 0.18f}, s * 0.02f, w * 0.8f, col, alpha);
        for (int i = -1; i <= 1; ++i) {
            const float o = float(i) * s * 0.12f;
            line(c, cx + o, cy - s * 0.40f, cx + o, cy - s * 0.27f, w * 0.8f, col, alpha);
            line(c, cx + o, cy + s * 0.27f, cx + o, cy + s * 0.40f, w * 0.8f, col, alpha);
            line(c, cx - s * 0.40f, cy + o, cx - s * 0.27f, cy + o, w * 0.8f, col, alpha);
            line(c, cx + s * 0.27f, cy + o, cx + s * 0.40f, cy + o, w * 0.8f, col, alpha);
        }
        break;
    }
    case Icon::motion: {
        for (int k = 0; k < 3; ++k) {
            const float y0 = cy + (float(k) - 1.f) * s * 0.22f;
            float px = cx - s * 0.40f, py = y0;
            for (int i = 1; i <= 16; ++i) {
                const float x = cx - s * 0.40f + s * 0.80f * float(i) / 16.f;
                const float y = y0 + std::sin(float(i) / 16.f * 2.f * kPi + float(k)) * s * 0.06f;
                line(c, px, py, x, y, w * 0.9f, col, alpha * (k == 1 ? 1.f : 0.65f));
                px = x;
                py = y;
            }
        }
        break;
    }
    }
}

// ---------------------------------------------------------------------------
// The sky: built once per window size.

namespace {
// Where the drips hang along the top. The wall below each one carries old,
// dried streaks from the drips before it, so both use the same places.
float mix_f(float a, float b, float t) { return a + (b - a) * t; }
// The room's light, like a failing tube: steady most of the time, with a
// quick stutter now and then.
float room_light(double t, bool still) {
    if (still) return 1.f;
    const float cyc = float(std::fmod(t, 9.5));
    float k = 1.f;
    if (cyc > 6.2f && cyc < 6.75f) {
        const float q = (cyc - 6.2f) / 0.55f;
        const float stutter = std::sin(q * 31.f) * std::sin(q * 13.f);
        k = 0.72f + 0.28f * std::fabs(stutter) + 0.28f * q * q;
    }
    return std::min(1.f, k) * (0.97f + 0.03f * std::sin(float(t) * 1.7f));
}
constexpr int kDrips = 17;
float drip_x(int i, float W) {
    const uint32_t h = uint32_t(i) * 2654435761u + 4099u;
    const float slot = W / float(kDrips);
    return slot * (float(i) + 0.18f + 0.64f * hash01(h + 1u));
}
// The thin runners that creep down the wall now and then. Each one follows
// the stain that earlier runners left, so the wall and the blood agree.
struct RunnerPath {
    float x, top, len, phase, period, offset;
};
constexpr int kRunners = 3;
RunnerPath runner_path(int k, float W, float H, float u) {
    const float xs[kRunners] = {0.23f, 0.71f, 0.88f};
    const uint32_t h = uint32_t(k) * 362437u + 911u;
    return {W * xs[k], 8.f * u, 6.f * u + H * (0.2f + 0.14f * hash01(h + 2u)), hash01(h + 3u) * 6.28f,
            15.f + 7.f * hash01(h), hash01(h + 1u)};
}
float runner_wobble(const RunnerPath& r, float y, float u) {
    const float q = clamp01((y - r.top) / r.len);
    return (1.4f * u * std::sin(y / (21.f * u) + r.phase) + 0.6f * u * std::sin(y / (7.f * u) + r.phase * 2.f)) * q;
}
// Dusty light falling from a high window at the top left: how much of it
// reaches a point, before the dust in the air is counted.
float light_shaft(float fx, float fy, float W, float H) {
    const float dx = fx - W * 0.12f, dy = fy + H * 0.12f;
    const float along = dx * 0.4f + dy * 0.92f;
    const float across = (dx * 0.92f - dy * 0.4f) / std::max(1.f, along);
    const float fan = smoothstep(0.5f, 0.2f, std::fabs(across - 0.1f));
    const float bars = 0.55f + 0.45f * std::sin(across * 38.f + 1.3f);
    return fan * bars * std::exp(-along / (H * 0.75f)) * smoothstep(0.f, H * 0.2f, along);
}
}  // namespace

void Scene::build_backdrop(int w, int h) {
    bw_ = w;
    bh_ = h;
    backdrop_.resize(w, h);
    const float W = float(w), H = float(h);
    // Smoke, computed at a quarter of the size and smoothly enlarged.
    const int sw = std::max(2, w / 4 + 2), sh = std::max(2, h / 4 + 2);
    std::vector<float> smoke(size_t(sw) * size_t(sh)), haze(smoke.size());
    const float cell = std::max(8.f, 300.f / 4.f * u_);
    for (int y = 0; y < sh; ++y)
        for (int x = 0; x < sw; ++x) {
            const float nx = float(x) / cell, ny = float(y) / cell;
            const float warp = fbm(nx * 0.7f + 3.1f, ny * 0.7f, 1 << 12, 91u);
            smoke[size_t(y) * size_t(sw) + size_t(x)] = fbm(nx + warp * 1.6f, ny * 1.6f + warp, 1 << 12, 7u);
            haze[size_t(y) * size_t(sw) + size_t(x)] = fbm(nx * 2.3f, ny * 0.6f, 1 << 12, 23u);
        }
    auto sample = [&](const std::vector<float>& m, float x, float y) {
        const float fx = std::clamp(x / 4.f, 0.f, float(sw - 2)), fy = std::clamp(y / 4.f, 0.f, float(sh - 2));
        const int ix = int(fx), iy = int(fy);
        const float tx = fx - float(ix), ty = fy - float(iy);
        const float a = m[size_t(iy) * size_t(sw) + size_t(ix)], b = m[size_t(iy) * size_t(sw) + size_t(ix + 1)];
        const float c = m[size_t(iy + 1) * size_t(sw) + size_t(ix)], d = m[size_t(iy + 1) * size_t(sw) + size_t(ix + 1)];
        return (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * ty;
    };
    const Color top = rgb(7, 7, 8), upper = rgb(13, 12, 13), low = rgb(24, 13, 14), floor_ = rgb(44, 7, 10);
    for (int y = 0; y < h; ++y) {
        float* p = backdrop_.row(y);
        const float v = float(y) / H;
        Color base = v < 0.42f   ? mix(top, upper, v / 0.42f)
                     : v < 0.8f ? mix(upper, low, smoothstep(0.42f, 0.8f, v))
                                : mix(low, floor_, (v - 0.8f) / 0.2f);
        for (int x = 0; x < w; ++x, p += 3) {
            const float fx = float(x) + 0.5f, fy = float(y) + 0.5f;
            Color col = base;
            // A dull red light from below, strongest a little right of centre.
            const float ex = (fx - W * 0.62f) / (W * 0.75f), ey = (fy - H * 1.1f) / (H * 0.55f);
            const float heat = std::exp(-(ex * ex + ey * ey));
            col.r += 0.20f * heat;
            col.g += 0.01f * heat;
            col.b += 0.025f * heat;
            // Smoke: lighter billows lit from below, dark gaps above.
            const float s = sample(smoke, fx, fy);
            const float billow = smoothstep(0.48f, 0.82f, s);
            const Color lit = mix(rgb(52, 52, 56), rgb(74, 40, 44), clamp01(v * 1.2f));
            col = mix(col, lit, billow * (0.10f + 0.16f * v));
            col = scale(col, 1.f - 0.30f * smoothstep(0.55f, 0.15f, s) * (1.f - v));
            // Thin streaks of haze.
            const float hz = sample(haze, fx, fy);
            col = mix(col, rgb(110, 36, 42), smoothstep(0.62f, 0.9f, hz) * 0.06f * v);
            // Brushed-metal grain, very faint.
            const float grain = hash01(uint32_t(x / 3) * 2654435761u ^ uint32_t(y) * 40503u) - 0.5f;
            col = scale(col, 1.f + grain * 0.035f);
            // Vignette.
            const float vx = (fx / W - 0.5f) * 1.9f, vy = (fy / H - 0.45f) * 1.7f;
            const float vig = clamp01(1.f - 0.42f * std::pow(vx * vx + vy * vy, 1.3f));
            col = scale(col, vig);
            // Faint dusty light falling from a high window at the top left.
            {
                const float dust = 0.6f + 0.4f * sample(haze, fx * 0.8f, fy * 1.3f);
                col = mix(col, rgb(150, 116, 118), 0.16f * light_shaft(fx, fy, W, H) * dust);
            }
            // The top of the wall is soaked where the blood has run for years.
            const float soak = smoothstep(H * 0.16f, 0.f, fy) * (0.55f + 0.45f * sample(haze, fx * 1.7f, fy));
            col = mix(col, rgb(30, 4, 6), 0.45f * soak);
            p[0] = col.r;
            p[1] = col.g;
            p[2] = col.b;
        }
    }
    add_dried_blood(W, H);
}

// Old blood dried on the wall: streaks left under each drip, more from drips
// long gone, and flecks flung across the upper wall. Drawn once, so it costs
// nothing per frame, and the pool reflects it too.
void Scene::add_dried_blood(float W, float H) {
    const float u = u_;
    auto over_header = [&](float x) {
        return std::max(smoothstep(330.f * u, 290.f * u, x), smoothstep(W - 220.f * u, W - 180.f * u, x));
    };
    auto stain = [&](int x, int y, Color col, float a) {
        if (x < 0 || y < 0 || x >= bw_ || y >= bh_ || a <= 0.f) return;
        float* p = backdrop_.row(y) + size_t(x) * 3;
        const float k = std::min(1.f, a);
        p[0] += (col.r - p[0]) * k;
        p[1] += (col.g - p[1]) * k;
        p[2] += (col.b - p[2]) * k;
    };
    const Color dried = rgb(54, 6, 10), fresh = rgb(92, 10, 16);
    // A streak: a thin run that wanders, thins and fades, ending in a dried bead.
    auto streak = [&](float cx, float w, float top, float len, float strength, uint32_t seed,
                      const RunnerPath* path = nullptr) {
        const float bead_r = w * 1.25f;
        const int x0 = int(cx - w * 3.f - 3.f * u) - 1, x1 = int(cx + w * 3.f + 3.f * u) + 2;
        const int y0 = int(top), y1 = int(top + len + bead_r * 2.f) + 2;
        const float ph = hash01(seed) * 6.28f;
        for (int y = std::max(0, y0); y < std::min(bh_, y1); ++y) {
            const float fy = float(y) + 0.5f;
            const float q = clamp01((fy - top) / len);
            const float xc = path ? cx + runner_wobble(*path, fy, u)
                                  : cx + 1.4f * u * std::sin(fy / (21.f * u) + ph) * q + 0.6f * u * std::sin(fy / (7.f * u) + ph * 2.f) * q;
            const float r = w * (1.f - 0.55f * q);
            // Patchy, the way blood dries: some lengths darker, some nearly gone.
            const float patch = 0.55f + 0.45f * value_noise(fy / (11.f * u), ph, 1 << 12, seed + 3u);
            for (int x = std::max(0, x0); x < std::min(bw_, x1); ++x) {
                const float fx = float(x) + 0.5f;
                float d = std::fabs(fx - xc) - r;
                if (fy > top + len) d = 1e3f;
                // The bead where the streak stopped.
                const float by = top + len + bead_r * 0.4f;
                const float db = std::hypot(fx - xc, (fy - by) * 0.8f) - bead_r;
                d = std::min(d, db);
                const float cov = clamp01(0.5f - d);
                if (cov <= 0.f) continue;
                // A darker rim where the edge dried first.
                const float rim = clamp01(1.f + d / std::max(0.6f, r * 0.35f));
                const float a = cov * strength * patch * (0.85f - 0.45f * q) * (0.75f + 0.25f * rim);
                stain(x, y, mix(fresh, dried, 0.35f + 0.65f * q), a);
            }
        }
    };
    for (int i = 0; i < kDrips; ++i) {
        const uint32_t h = uint32_t(i) * 2654435761u + 4099u;
        const float cx = drip_x(i, W);
        const float head = over_header(cx);
        const float w = (1.1f + 1.6f * hash01(h + 2u)) * u;
        const float len = mix_f(H * (0.12f + 0.3f * hash01(h + 7u)), 14.f * u, head);
        streak(cx, w, 4.f * u, len, 0.8f, h + 11u);
        // A fainter, older one beside it.
        if (hash01(h + 8u) > 0.35f && head < 0.5f) {
            const float ox = (hash01(h + 9u) - 0.5f) * 18.f * u;
            streak(cx + ox, w * 0.6f, 4.f * u, len * (0.4f + 0.5f * hash01(h + 10u)), 0.45f, h + 21u);
        }
    }
    // The paths the runners take, dried in by the ones before.
    for (int k = 0; k < kRunners; ++k) {
        const RunnerPath r = runner_path(k, W, H, u);
        streak(r.x, 0.9f * u, r.top, r.len, 0.35f, uint32_t(k) * 977u + 5u, &r);
    }
    // Streaks from drips that are long gone.
    for (int i = 0; i < 12; ++i) {
        const uint32_t h = uint32_t(i) * 2246822519u + 991u;
        const float cx = W * hash01(h + 1u);
        const float head = over_header(cx);
        if (head > 0.3f) continue;
        streak(cx, (0.6f + 1.f * hash01(h + 2u)) * u, 4.f * u, H * (0.05f + 0.2f * hash01(h + 3u)), 0.4f, h + 5u);
    }
    // Flecks flung across the upper wall, some with a short tail where they ran.
    for (int i = 0; i < 150; ++i) {
        const uint32_t h = uint32_t(i) * 3266489917u + 17u;
        const float x = W * hash01(h + 1u);
        const float y = H * 0.36f * std::pow(hash01(h + 2u), 1.6f) + 10.f * u;
        const float head = over_header(x);
        if (head > 0.2f && y < 130.f * u) continue;
        const float r = (0.35f + 1.3f * std::pow(hash01(h + 3u), 2.5f)) * u;
        const float tail = hash01(h + 4u) > 0.7f ? r * (3.f + 8.f * hash01(h + 5u)) : 0.f;
        const float a = 0.35f + 0.45f * hash01(h + 6u);
        for (int yy = int(y - r) - 1; yy <= int(y + r + tail) + 1; ++yy)
            for (int xx = int(x - r) - 1; xx <= int(x + r) + 1; ++xx) {
                const float fx = float(xx) + 0.5f, fy = float(yy) + 0.5f;
                float d = std::hypot(fx - x, fy - y) - r;
                if (tail > 0.f && fy > y) d = std::min(d, std::fabs(fx - x) - r * 0.55f * (1.f - (fy - y) / tail) + (fy > y + tail ? 1e3f : 0.f));
                stain(xx, yy, dried, clamp01(0.5f - d) * a);
            }
    }
}

// ---------------------------------------------------------------------------
// Moving parts of the background.

void Scene::draw_fire(Canvas& c, double t, bool still) {
    const float W = float(c.width()), H = float(c.height());
    const float tt = still ? 0.f : float(t);
    struct Ribbon {
        float base, amp1, len1, speed1, amp2, len2, speed2, thick, heat, strength;
    };
    const Ribbon ribbons[] = {
        {0.66f, 0.060f, 1.35f, 0.21f, 0.020f, 0.52f, -0.37f, 0.020f, 0.55f, 0.42f},
        {0.70f, 0.050f, 1.05f, -0.17f, 0.026f, 0.61f, 0.31f, 0.014f, 0.75f, 0.50f},
        {0.73f, 0.070f, 1.70f, 0.13f, 0.018f, 0.44f, -0.26f, 0.028f, 0.40f, 0.30f},
        {0.68f, 0.045f, 0.92f, 0.26f, 0.015f, 0.38f, 0.42f, 0.006f, 1.00f, 0.70f},
    };
    auto centre = [&](const Ribbon& r, int i, float x) {
        const float k1 = 2 * kPi / (W * r.len1), k2 = 2 * kPi / (W * r.len2);
        return H * r.base + H * r.amp1 * std::sin(k1 * x + tt * r.speed1 + float(i) * 1.7f) +
               H * r.amp2 * std::sin(k2 * x + tt * r.speed2 + float(i) * 0.9f) - H * 0.04f * (x / W);
    };
    const int cx0 = c.clip_x0(), cx1 = c.clip_x1();
    const float lit = room_light(t, still);
    // A faint sheet of light between the first two ribbons.
    for (int x = cx0; x < cx1; ++x) {
        const float fx = float(x) + 0.5f;
        const float a = centre(ribbons[0], 0, fx), b = centre(ribbons[1], 1, fx);
        const float y0 = std::min(a, b), y1 = std::max(a, b);
        const float edge = smoothstep(0.f, 0.18f, fx / W) * smoothstep(1.f, 0.82f, fx / W);
        for (int y = std::max(c.clip_y0(), int(y0)); y < std::min(c.clip_y1(), int(y1) + 1); ++y) {
            const float fy = float(y) + 0.5f;
            const float inside = clamp01(fy - y0) * clamp01(y1 - fy);
            const float mid = 1.f - std::fabs((fy - (y0 + y1) * 0.5f) / std::max(1.f, (y1 - y0) * 0.5f));
            c.put(x, y, rgb(200, 24, 36), inside * (0.03f + 0.04f * mid) * edge * lit, Blend::screen);
        }
    }
    for (int i = 0; i < 4; ++i) {
        const Ribbon& r = ribbons[i];
        for (int x = cx0; x < cx1; ++x) {
            const float fx = float(x) + 0.5f;
            const float cy = centre(r, i, fx);
            const float k3 = 2 * kPi / (W * 0.33f);
            const float th = std::max(0.6f * u_, 0.6f * H * r.thick * (0.75f + 0.25f * std::sin(k3 * fx + tt * 0.5f + float(i))));
            const float edge = smoothstep(0.f, 0.22f, fx / W) * smoothstep(1.f, 0.78f, fx / W);
            const float pulse = 0.85f + 0.15f * std::sin(fx / W * 9.f - tt * 1.3f + float(i) * 2.f);
            const float reach = th * 3.2f + 1.5f;
            const int y0 = std::max(c.clip_y0(), int(cy - reach)), y1 = std::min(c.clip_y1() - 1, int(cy + reach));
            if (y0 > y1) continue;
            for (int y = y0; y <= y1; ++y) {
                const float d = (float(y) + 0.5f - cy) / th;
                const float v = gauss(d * d);
                if (v < 0.004f) continue;
                c.put(x, y, fire(r.heat * (0.55f + 0.45f * v) + 0.25f * v * v), v * r.strength * 0.7f * edge * pulse * lit,
                      Blend::screen);
            }
        }
    }
}

void Scene::draw_embers(Canvas& c, double t, bool still) {
    // Ash drifting down through the dark, a few flecks of it red.
    const float W = float(c.width()), H = float(c.height());
    const int count = still ? 26 : 60;
    for (int i = 0; i < count; ++i) {
        const float period = 11.f + 12.f * hash01(uint32_t(i) * 31u + 3u);
        const float phase = hash01(uint32_t(i) * 17u + 11u);
        const float p = still ? phase : std::fmod(float(t) / period + phase, 1.f);
        const float x0 = hash01(uint32_t(i) * 7u + 1u) * W;
        const float sway = std::sin(float(t) * (0.4f + hash01(uint32_t(i)) * 0.6f) + float(i)) * 26.f * u_;
        const float x = x0 + (still ? 0.f : sway) + p * 80.f * u_ * (hash01(uint32_t(i) * 5u) - 0.5f);
        const float y = H * (-0.03f + p * (0.7f + 0.3f * hash01(uint32_t(i) * 13u)));
        const float size = (0.7f + 1.4f * hash01(uint32_t(i) * 19u + 5u)) * u_;
        float a = std::sin(p * kPi);
        // Ash fades as it drifts past the brand and the clock, so it never sits on the text.
        const float over_text = std::max(smoothstep(140.f * u_, 120.f * u_, y) * smoothstep(460.f * u_, 420.f * u_, x),
                                         smoothstep(130.f * u_, 110.f * u_, y) * smoothstep(W - 280.f * u_, W - 240.f * u_, x));
        a *= 1.f - over_text;
        if (a < 0.02f) continue;
        const bool red = hash01(uint32_t(i) * 23u) > 0.78f;
        const Color col = red ? rgb(200, 30, 38) : rgb(150, 144, 146);
        if (red) glow(c, x, y, size * 5.f, col, 0.18f * a);
        fill_circle(c, x, y, size, col, (red ? 0.8f : 0.45f) * a);
    }
    // Fine dust hanging in the air, seen only where the light from the top
    // left catches it, glinting as it turns.
    const float lit = room_light(t, still);
    const int motes = still ? 40 : 90;
    for (int i = 0; i < motes; ++i) {
        const uint32_t h = uint32_t(i) * 2654435761u + 1213u;
        const float tt = still ? 0.f : float(t);
        // Placed along the beams, so the dust gathers where the light is.
        const float along = H * (0.22f + 0.75f * hash01(h + 1u));
        const float across = -0.3f + 0.75f * hash01(h + 4u);
        const float x = W * 0.12f + along * (0.4f + 0.92f * across) +
                        40.f * u_ * std::sin(tt * (0.05f + 0.08f * hash01(h + 2u)) + 6.28f * hash01(h + 3u));
        const float y = -H * 0.12f + along * (0.92f - 0.4f * across) +
                        30.f * u_ * std::sin(tt * (0.04f + 0.07f * hash01(h + 5u)) + 6.28f * hash01(h + 6u));
        const float shaft = light_shaft(x, y, W, H);
        if (shaft < 0.04f) continue;
        const float over_text = smoothstep(150.f * u_, 125.f * u_, y) * smoothstep(470.f * u_, 430.f * u_, x);
        const float twinkle = still ? 0.7f : 0.5f + 0.5f * std::sin(tt * (1.1f + 2.2f * hash01(h + 7u)) + 6.28f * hash01(h + 8u));
        const float a = std::min(1.f, shaft * 2.4f) * (0.25f + 0.75f * twinkle * twinkle) * (1.f - over_text) * lit;
        if (a < 0.03f) continue;
        const float size = (0.55f + 0.75f * hash01(h + 9u)) * u_;
        if (size > 0.95f * u_ && twinkle > 0.85f) glow(c, x, y, size * 4.f, rgb(255, 220, 210), 0.12f * a);
        fill_circle(c, x, y, size, rgb(255, 236, 228), 0.75f * a);
    }
}

// ---------------------------------------------------------------------------
// Low fog over the floor and the pool, in two layers that drift apart, lit
// red from below like the rest of the room.

namespace {
constexpr int kFogW = 256, kFogH = 64;
}

void Scene::draw_fog(Canvas& c, double t, bool still) {
    if (fog_.empty()) {
        fog_.resize(size_t(kFogW) * kFogH);
        for (int j = 0; j < kFogH; ++j)
            for (int i = 0; i < kFogW; ++i)
                fog_[size_t(j) * kFogW + size_t(i)] =
                    fbm(float(i) / kFogW * 5.f, float(j) / kFogH * 1.6f, 5, 4421u);
    }
    const float W = float(c.width()), H = float(c.height());
    const float top = H * 0.66f;
    const int y0 = std::max(c.clip_y0(), int(top + (H - top) * 0.06f)), y1 = c.clip_y1();
    if (y0 >= y1) return;
    auto sample = [&](float u, float v) {
        u -= std::floor(u);
        const float fx = u * kFogW, fy = std::clamp(v, 0.f, 1.f) * float(kFogH - 1);
        const int ix = int(fx) % kFogW, iy = std::min(int(fy), kFogH - 2);
        const int jx = (ix + 1) % kFogW;
        const float tx = fx - std::floor(fx), ty = fy - float(iy);
        const float* r0 = &fog_[size_t(iy) * kFogW];
        const float* r1 = r0 + kFogW;
        const float a = r0[ix] + (r0[jx] - r0[ix]) * tx, b = r1[ix] + (r1[jx] - r1[ix]) * tx;
        return a + (b - a) * ty;
    };
    const float tt = still ? 0.f : float(t);
    const float lit = room_light(t, still);
    const float slide0 = tt * 0.006f, slide1 = -tt * 0.011f;
    const Color cool = rgb(96, 80, 86), warm = rgb(150, 44, 52);
    // The fog is soft, so it is worked out every few pixels along a row and
    // blended between; the red tint depends on the column alone.
    const int cx0 = c.clip_x0(), cx1 = c.clip_x1();
    constexpr int kStep = 8;
    static thread_local std::vector<float> tint, dens;
    tint.resize(size_t(std::max(0, cx1 - cx0)));
    for (int x = cx0; x < cx1; ++x) {
        const float ex = ((float(x) + 0.5f) / W - 0.62f) / 0.75f;
        tint[size_t(x - cx0)] = std::exp(-ex * ex * 2.f);
    }
    const int nd = (cx1 - cx0) / kStep + 2;
    dens.resize(size_t(std::max(0, nd)));
    for (int y = y0; y < y1; ++y) {
        const float fy = float(y) + 0.5f;
        const float v = (fy - top) / (H - top);
        // Thin at the top of the band, thickest just above the floor.
        const float rise = smoothstep(0.f, 0.75f, v) * (1.f - 0.35f * smoothstep(0.9f, 1.f, v));
        if (rise <= 0.01f) continue;
        const float v0 = v * 0.8f + 0.05f, v1 = v * 0.9f + 0.1f + 0.02f * std::sin(tt * 0.3f);
        for (int k = 0; k < nd; ++k) {
            const float u = (float(cx0 + k * kStep) + 0.5f) / W;
            const float n0 = sample(u * 1.0f + slide0, v0);
            const float n1 = sample(u * 1.7f + slide1 + 0.37f, v1);
            dens[size_t(k)] = smoothstep(0.42f, 0.78f, n0) * 0.6f + smoothstep(0.46f, 0.8f, n1) * 0.55f;
        }
        const float alpha = 0.5f * rise * lit, warmth = 0.4f + 0.6f * v;
        // Screen blend, p + c (1 - p), with the density eased between samples.
        float* p = c.row(y) + size_t(cx0) * 3;
        const int n = cx1 - cx0;
        for (int k = 0; k * kStep < n; ++k) {
            const float d0 = dens[size_t(k)] * alpha, dd = (dens[size_t(k + 1)] * alpha - d0) / float(kStep);
            if (d0 <= 0.004f && dens[size_t(k + 1)] * alpha <= 0.004f) continue;
            const int end = std::min(n, (k + 1) * kStep);
            for (int i = k * kStep; i < end; ++i) {
                const float a = d0 + dd * float(i - k * kStep);
                const float m = std::min(1.f, tint[size_t(i)] * warmth);
                float* q = p + size_t(i) * 3;
                q[0] += (cool.r + (warm.r - cool.r) * m) * a * (1.f - q[0]);
                q[1] += (cool.g + (warm.g - cool.g) * m) * a * (1.f - q[1]);
                q[2] += (cool.b + (warm.b - cool.b) * m) * a * (1.f - q[2]);
            }
        }
    }
}

// ---------------------------------------------------------------------------
// The XMB selection: a rounded pane of warm glass that fades to the right,
// with a thin rim, a sheen along its top, a marker on its left edge and a
// slow drifting gleam across it.

void Scene::draw_selection(Canvas& c, Rect r, float strength, double t, bool still) {
    if (strength <= 0.01f || r.w <= 2 || r.h <= 2) return;
    const float radius = std::min(r.h * 0.5f, 10.f * u_);
    // How much glass there is across the row: strong at the left, gone by the right.
    auto fade = [&](float x) {
        const float f = clamp01((x - r.x) / r.w);
        return f < 0.55f ? 1.f - f * 0.6f : (1.f - 0.33f) * (1.f - (f - 0.55f) / 0.45f);
    };
    // Bloom just outside the pane.
    const float spill = 10.f * u_;
    c.shade(
        {r.x - spill, r.y - spill, r.w + 2 * spill, r.h + 2 * spill},
        [&](float x, float y) { return sd_round_rect(x, y, r, radius) - spill; },
        [&](float x, float y, float& a) {
            const float d = sd_round_rect(x, y, r, radius);
            if (d <= 0) {
                a = 0;
                return kAccent;
            }
            const float k = 1.f - d / spill;
            a *= k * k * 0.16f * fade(x) * strength;
            return kAccent;
        },
        Blend::screen);
    // The glass.
    c.shade(
        r, [&](float x, float y) { return sd_round_rect(x, y, r, radius); },
        [&](float x, float y, float& a) {
            const float v = (y - r.y) / r.h;
            const float f = fade(x);
            // Darker, smoky glass at the bottom; warm light at the top.
            const Color col = mix(rgb(214, 44, 50), rgb(84, 6, 12), v);
            a *= strength * f * (0.34f - 0.10f * v);
            return col;
        },
        Blend::screen);
    // Rim, brighter along the top edge.
    c.shade(
        r, [&](float x, float y) { return std::fabs(sd_round_rect(x, y, r, radius) + 0.5f) - 0.5f; },
        [&](float x, float y, float& a) {
            const float v = clamp01((y - r.y) / r.h);
            a *= strength * fade(x) * (0.62f - 0.40f * v);
            return mix(rgb(255, 214, 214), kAccent, v);
        },
        Blend::screen);
    // Sheen: a hairline of light just inside the top edge.
    const float sheen_y = r.y + 1.5f * u_;
    c.shade(
        {r.x + radius, sheen_y - 1.f, std::max(0.f, r.w - 2 * radius), 2.f + u_},
        [&](float x, float y) {
            return std::max(std::max(r.x + radius - x, x - (r.x + r.w - radius)), std::fabs(y - sheen_y) - 0.5f * u_);
        },
        [&](float x, float, float& a) {
            a *= strength * 0.5f * fade(x) * fade(x);
            return rgb(255, 240, 240);
        },
        Blend::screen);
    // The marker on the left edge.
    const float edge = std::max(2.f, 3.f * u_), inset = std::min(r.h * 0.28f, 10.f * u_);
    const Rect bar{r.x + 6.f * u_, r.y + inset, edge, r.h - 2 * inset};
    if (bar.h > 2) {
        // The marker glows a little brighter and dimmer, slowly.
        const float beat = still ? 0.f : 0.5f + 0.5f * std::sin(float(t) * 1.6f);
        glow(c, bar.x + edge * 0.5f, r.y + r.h * 0.5f, std::max(bar.h * 0.6f, 12.f * u_) * (1.f + 0.25f * beat), kAccent,
             (0.35f + 0.25f * beat) * strength);
        fill_round_rect(c, bar, edge * 0.5f, mix(mix(kHot, kAccent, 0.35f), rgb(255, 170, 170), 0.35f * beat), strength);
    }
    // The drifting gleam.
    if (!still && strength > 0.5f) {
        const float cycle = std::fmod(float(t) * 0.42f, 2.4f);
        if (cycle < 1.4f) {
            const float centre = r.x + r.w * (cycle / 1.4f) * 1.2f - r.w * 0.1f;
            const float half = std::max(46.f * u_, r.w * 0.09f);
            const float peak = 0.22f * strength * (1.f - cycle / 1.4f * 0.6f);
            const float x0 = std::max(r.x, centre - 2.f * half), x1 = std::min(r.x + r.w, centre + 2.f * half);
            if (x1 > x0)
                c.shade(
                    {x0, r.y, x1 - x0, r.h}, [&](float x, float y) { return sd_round_rect(x, y, r, radius); },
                    [&](float x, float y, float& a) {
                        const float d = (x - centre - (y - r.y) * 0.35f) / half;
                        a *= peak * std::exp(-d * d * 2.2f);
                        return rgb(255, 240, 240);
                    },
                    Blend::screen);
        }
    }
}

// A key on the keyboard as a small glass cap, like the rest of the menu.
static void key_cap(Canvas& c, Rect cap, float u, float alpha) {
    const float r = std::min(cap.h * 0.5f, 6.f * u);
    // Drop shadow.
    fill_round_rect(c, {cap.x, cap.y + 1.5f * u, cap.w, cap.h}, r, rgb(0, 0, 0), 0.35f * alpha);
    c.shade(
        cap, [&](float x, float y) { return sd_round_rect(x, y, cap, r); },
        [&](float, float y, float& a) {
            const float v = clamp01((y - cap.y) / cap.h);
            a *= alpha * (0.82f - 0.1f * v);
            return mix(rgb(58, 52, 54), rgb(20, 17, 18), v);
        });
    stroke_round_rect(c, cap, r, std::max(1.f, 0.9f * u), rgb(236, 212, 214), 0.38f * alpha);
    // Hairline of light at the top.
    line(c, cap.x + r, cap.y + 1.2f * u, cap.x + cap.w - r, cap.y + 1.2f * u, std::max(0.8f, 0.8f * u),
         rgb(255, 236, 236), 0.35f * alpha, Blend::screen);
}

// A game's icon, drawn like the XMB's own: a clean white disc with a small
// tag carrying the game's mark, red once its disc image is ready.
void Scene::draw_badge(Canvas& c, const GameSlot& g, float cx, float cy, float size, float alpha, float ignite,
                       float focus) {
    if (alpha <= 0.01f) return;
    const bool ready = g.disc_found;
    const float R = size * 0.42f;
    const float wline = std::max(1.4f * u_, size * 0.05f);
    const Color ink = mix(ready ? kInk : rgb(176, 168, 170), rgb(255, 90, 96), ignite * 0.8f);
    // The picked disc turns slowly, catching the light as it goes.
    const float spin = still_ ? 0.f : float(std::fmod(now_ * 0.7, 2.0 * kPi)) * focus;
    const float breathe = still_ ? 1.f : 0.75f + 0.25f * std::sin(float(now_) * 2.1f);
    if (focus > 0.05f && ready) glow(c, cx, cy, R * 1.7f, kAccent, 0.16f * focus * breathe * alpha);
    // Soft shadow, as under the category icons.
    stroke_circle(c, cx + 1.f * u_, cy + 2.f * u_, R, wline, rgb(0, 0, 0), 0.45f * alpha);
    stroke_circle(c, cx + 1.f * u_, cy + 2.f * u_, R * 0.3f, wline, rgb(0, 0, 0), 0.35f * alpha);
    // A faint fill, so the disc reads as a surface and not just a ring.
    c.shade(
        {cx - R, cy - R, 2 * R, 2 * R}, [&](float x, float y) { return sd_circle(x, y, cx, cy, R); },
        [&](float, float y, float& a) {
            const float v = clamp01((y - (cy - R)) / (2 * R));
            a *= alpha * (0.16f - 0.1f * v);
            return rgb(255, 250, 250);
        });
    stroke_circle(c, cx, cy, R, wline, ink, alpha);
    stroke_circle(c, cx, cy, R * 0.3f, wline, ink, alpha);
    fill_circle(c, cx, cy, R * 0.08f, ink, 0.9f * alpha);
    // Fine grooves on the face, seen once the disc is close.
    if (focus > 0.05f) {
        const float gl = std::max(0.6f, 0.45f * u_);
        for (int k = 0; k < 3; ++k)
            stroke_circle(c, cx, cy, R * (0.46f + 0.13f * float(k)), gl, rgb(255, 255, 255), 0.09f * focus * alpha);
    }
    // The shine across the disc's face, and its fainter twin opposite.
    const float sw = std::max(1.f * u_, wline * 0.7f);
    stroke_arc(c, cx, cy, R * 0.66f, sw, kPi * 1.05f + spin, kPi * 1.42f + spin, rgb(255, 255, 255), 0.55f * alpha);
    if (focus > 0.05f) {
        stroke_arc(c, cx, cy, R * 0.66f, sw, kPi * 0.05f + spin, kPi * 0.3f + spin, rgb(255, 255, 255),
                   0.25f * focus * alpha);
        // A glint running round the rim the other way.
        const float g = -spin * 1.6f + kPi * 1.7f;
        stroke_arc(c, cx, cy, R, wline * 1.1f, g, g + 0.35f, rgb(255, 255, 255), 0.6f * focus * alpha);
        glow(c, cx + R * std::cos(g + 0.17f), cy + R * std::sin(g + 0.17f), 5.f * u_, rgb(255, 210, 210),
             0.3f * focus * alpha);
    }
    // The game's mark on a small tag at the lower right.
    const std::string mark = g.badge;
    const Font& f = fonts_.ui;
    const float px = std::max(8.5f * u_, size * 0.24f);
    const float tw = f.width(mark, px);
    const float th = px * 1.25f, tagw = std::max(th, tw + px * 0.7f);
    const Rect tag{cx + R * 0.82f - tagw * 0.5f, cy + R * 0.62f - th * 0.5f, tagw, th};
    fill_round_rect(c, {tag.x, tag.y + 1.f * u_, tag.w, tag.h}, th * 0.5f, rgb(0, 0, 0), 0.4f * alpha);
    fill_round_rect(c, tag, th * 0.5f, ready ? mix(kAccent, rgb(255, 90, 96), ignite) : rgb(70, 64, 66), alpha);
    f.draw(c, mark, px, tag.x + (tag.w - tw) * 0.5f, tag.y + th * 0.5f + f.ascent(px) * 0.5f, kInk, alpha);
}

// ---------------------------------------------------------------------------
// Header: brand on the left, clock on the right.

void Scene::draw_header(Canvas& c, const SceneState& s, float enter) {
    const float W = float(c.width());
    // The brand lands from above: NATIVE in white, TM in blood red.
    const float age = still_ ? 10.f : float(s.time);
    const float land = clamp01(age / 0.34f);
    const float scale_by = 1.f + 0.55f * (1.f - land) * (1.f - land) * (1.f - land) + 0.04f * punch(age - 0.34f);
    const float px = 40 * u_ * scale_by;
    const Font& d = fonts_.display;
    const float track = 1.2f * u_;
    const float w0 = d.width("NATIVETM", 40 * u_, track);
    const float cx = 46 * u_ + w0 * 0.5f, cy = 44 * u_;
    const float w = d.width("NATIVETM", px, track * scale_by);
    const float base = cy + px * 0.36f;
    const float fade = clamp01(age / 0.12f);
    const float x0 = cx - w * 0.5f;
    const float tw = d.width("NATIVE", px, track * scale_by) + track * scale_by;
    display_text(c, d, "NATIVE", px, x0, base, track * scale_by, 0, fade, kInk, rgb(206, 198, 198));
    display_text(c, d, "TM", px, x0 + tw, base, track * scale_by, 0, fade, rgb(236, 44, 52), rgb(150, 10, 18));
    // Every so often a line of light passes across the brand.
    if (!still_ && land >= 1.f) {
        const float cyc = std::fmod(age - 1.2f, 7.f);
        if (cyc > 0.f && cyc < 1.1f) {
            const float sx = x0 - 30.f * u_ + (w + 60.f * u_) * (cyc / 1.1f);
            auto band = [&](float x, float y) {
                const float dd = (x - sx + (y - base) * 0.45f) / (9.f * u_);
                return scale(rgb(255, 236, 236), 0.9f * std::exp(-dd * dd));
            };
            d.draw(c, "NATIVE", px, x0, base, rgb(255, 255, 255), fade, track * scale_by, Blend::screen, band);
            d.draw(c, "TM", px, x0 + tw, base, rgb(255, 255, 255), fade, track * scale_by, Blend::screen, band);
        }
    }
    if (!still_) draw_sparks(c, x0 + tw + d.width("TM", px) * 0.5f, base - px * 0.3f, age - 0.34f, 91u, 22,
                             -kPi * 0.5f, kPi * 1.7f, 420.f);
    fonts_.ui.draw(c, "TWISTED METAL  \xC2\xB7  RECOMPILED", 9 * u_, 48 * u_, 44 * u_ + 32 * u_ * 0.36f + 19 * u_,
                   kMuted, 0.9f * enter, 2.4f * u_);

    const float right = W - 48 * u_;
    const Font& ui = fonts_.ui;
    const float cpx = 21 * u_;
    const float cw = ui.width(s.clock, cpx);
    // The colon between hours and minutes beats once a second.
    const size_t colon = s.clock.find(':');
    if (colon == std::string::npos || still_) {
        ui.draw(c, s.clock, cpx, right - cw + 1.2f * u_, 54 * u_ + 1.6f * u_, rgb(0, 0, 0), 0.5f * enter);
        ui.draw(c, s.clock, cpx, right - cw, 54 * u_, kInk, 0.95f * enter);
    } else {
        const std::string hh = s.clock.substr(0, colon), rest = s.clock.substr(colon + 1);
        const float hw = ui.width(hh, cpx), kw = ui.width(":", cpx);
        const float ph = float(std::fmod(s.time, 1.0));
        const float blink = 0.35f + 0.65f * (0.5f + 0.5f * std::cos(ph * 2.f * kPi));
        float x = right - cw;
        for (int pass = 0; pass < 2; ++pass) {
            const float ox = pass == 0 ? 1.2f * u_ : 0.f, oy = pass == 0 ? 1.6f * u_ : 0.f;
            const Color col = pass == 0 ? rgb(0, 0, 0) : kInk;
            const float a = (pass == 0 ? 0.5f : 0.95f) * enter;
            ui.draw(c, hh, cpx, x + ox, 54 * u_ + oy, col, a);
            ui.draw(c, ":", cpx, x + hw + ox, 54 * u_ + oy, pass == 0 ? col : mix(kInk, rgb(255, 110, 114), 1.f - blink),
                    a * blink);
            ui.draw(c, rest, cpx, x + hw + kw + ox, 54 * u_ + oy, col, a);
        }
    }
    const float dpx = 14 * u_;
    const float dw = fonts_.body.width(s.date, dpx);
    fonts_.body.draw(c, s.date, dpx, right - dw, 75 * u_, kWarm, 0.8f * enter);
    // Controllers connected, as small pad marks before the date.
    float mx = right - dw - 14 * u_;
    for (int i = 0; i < std::min(2, s.controllers); ++i) {
        draw_icon(c, Icon::gamepad, mx - 9 * u_, 70.5f * u_, 18 * u_, kEmber, 0.9f * enter);
        mx -= 24 * u_;
    }
}

void Scene::display_text(Canvas& c, const Font& f, const std::string& text, float px, float x, float y,
                          float tracking, float heat, float alpha, Color top, Color bottom) {
    if (alpha <= 0.01f || text.empty()) return;
    // A soft drop shadow, then the letters with a gentle top-to-bottom shade.
    // When heat is up (just picked), they flush blood red and settle.
    const float o = std::max(1.f, px * 0.045f);
    f.draw(c, text, px, x + o * 0.5f, y + o * 2.2f, rgb(0, 0, 0), 0.28f * alpha, tracking);
    f.draw(c, text, px, x + o * 0.4f, y + o * 1.1f, rgb(0, 0, 0), 0.55f * alpha, tracking);
    const float t = y - f.ascent(px), b = y;
    f.draw(c, text, px, x, y, top, alpha, tracking, Blend::over, [&](float, float yy) {
        const float v = clamp01((yy - t) / std::max(1.f, b - t));
        return mix(mix(top, bottom, v), mix(rgb(255, 120, 120), kAccent, v), clamp01(heat));
    });
}

void Scene::draw_sparks(Canvas& c, float x, float y, float age, uint32_t seed, int count, float dir, float spread,
                        float speed) {
    if (age < 0 || age > 1.0f) return;
    const float gravity = 1100.f * u_;
    for (int k = 0; k < count; ++k) {
        const uint32_t h = seed * 7919u + uint32_t(k) * 104729u;
        const float life = 0.32f + 0.55f * hash01(h + 1u);
        if (age > life) continue;
        const float a = dir + (hash01(h + 2u) - 0.5f) * spread;
        const float sp = speed * u_ * (0.35f + 0.65f * hash01(h + 3u));
        const float vx = std::cos(a) * sp, vy = std::sin(a) * sp;
        const float px = x + vx * age, py = y + vy * age + 0.5f * gravity * age * age;
        const float tvx = vx, tvy = vy + gravity * age;
        const float tail = 0.022f;
        const float f = age / life;
        const Color col = fire(1.f - f * 0.75f);
        const float alpha = (1.f - f) * (1.f - f);
        line(c, px - tvx * tail, py - tvy * tail, px, py, 1.4f * u_, col, alpha, Blend::screen);
        glow(c, px, py, 6.f * u_, col, 0.45f * alpha);
    }
}

// Blood: a thick run along the top edge with drips creeping down from it,
// spatter, and a deep pool along the bottom. Each part is a smooth field
// (negative inside) turned into a liquid surface: its height gives a normal,
// so the blood is lit with a glossy highlight, and its depth decides how dark
// it is, bright and see-through at the thin edges, near black where it is deep.
namespace {
// Value noise without wrapping, cheap enough to ask for every pixel.
float vnoise(float x, float y, uint32_t seed) {
    const float fx0 = std::floor(x), fy0 = std::floor(y);
    const uint32_t xi = uint32_t(int32_t(fx0)), yi = uint32_t(int32_t(fy0));
    const float fx = x - fx0, fy = y - fy0;
    auto at = [&](uint32_t ix, uint32_t iy) { return hash01(ix * 73856093u ^ iy * 19349663u ^ seed); };
    const float sx = fx * fx * (3 - 2 * fx), sy = fy * fy * (3 - 2 * fy);
    const float a = at(xi, yi), b = at(xi + 1, yi), c = at(xi, yi + 1), d = at(xi + 1, yi + 1);
    const float top = a + (b - a) * sx;
    return top + ((c + (d - c) * sx) - top) * sy;
}
float sq(float v) { return v * v; }
float smin(float a, float b, float k) {
    const float h = clamp01(0.5f + 0.5f * (b - a) / k);
    return b + (a - b) * h - k * h * (1.f - h);
}

struct Liquid {
    float T = 6.f;              // depth at which the liquid looks fully thick
    float shadow_x = 1.5f;      // where its shadow falls, in pixels
    float shadow_y = 2.5f;
    float shadow = 0.45f;
    float detail = 0.f;         // ripple height added inside, in pixels
    float rim = 0.5f;           // red light picked up where the surface curves away
    float stripe = 0.5f;        // a long reflection down the left of each run
    float sheen = 0.1f;         // soft shine around the highlight
    float mirror = 0.f;         // how much of the room it reflects
};

thread_local std::vector<float> t_field, t_height;
thread_local std::vector<int> t_limit;

// Shades the liquid whose field is `field(x, y)` inside the rows and columns
// given (clipped to the canvas). `ripple(x, y)` adds height for a moving
// surface, `mirror` gives what a deep surface reflects, and `limit(x)` gives
// the row below which a column holds no liquid, so empty rows cost nothing.
template <class Field, class Ripple, class Mirror, class Limit>
void shade_liquid(Canvas& c, int bx0, int by0, int bx1, int by1, const Liquid& lq, Field&& field, Ripple&& ripple,
                  Mirror&& mirror, Limit&& limit) {
    const int x0 = std::max(bx0, c.clip_x0()), x1 = std::min(bx1, c.clip_x1());
    const int y0 = std::max(by0, c.clip_y0()), y1 = std::min(by1, c.clip_y1());
    if (x0 >= x1 || y0 >= y1) return;
    const int sx = int(std::ceil(lq.shadow_x)), sy = int(std::ceil(lq.shadow_y));
    const int gx0 = x0 - sx - 1, gy0 = y0 - sy - 1, gx1 = x1 + 1, gy1 = y1 + 1;
    const int gw = gx1 - gx0, gh = gy1 - gy0;
    t_field.resize(size_t(gw) * size_t(gh));
    t_height.resize(t_field.size());
    t_limit.resize(size_t(gw));
    for (int x = gx0; x < gx1; ++x) t_limit[size_t(x - gx0)] = limit(x);
    const float hmax = 1.3f * lq.T;
    for (int y = gy0; y < gy1; ++y) {
        float* f = &t_field[size_t(y - gy0) * size_t(gw)];
        float* h = &t_height[size_t(y - gy0) * size_t(gw)];
        for (int x = gx0; x < gx1; ++x) {
            if (y >= t_limit[size_t(x - gx0)]) {
                f[x - gx0] = 1e3f;
                h[x - gx0] = 0.f;
                continue;
            }
            const float v = field(float(x) + 0.5f, float(y) + 0.5f);
            f[x - gx0] = v;
            // A rounded bead of liquid: steep at the edge, flattening as it deepens.
            const float d = -v;
            if (d <= 0.f) {
                h[x - gx0] = 0.f;
                continue;
            }
            float hv = d > 5.f * lq.T ? hmax : hmax * std::tanh(std::sqrt(d / lq.T));
            if (lq.detail > 0.f) hv += lq.detail * smoothstep(0.f, 3.f, d) * ripple(float(x), float(y));
            h[x - gx0] = hv;
        }
    }
    // Light from the upper left, seen from straight on.
    const float Lx = -0.32f, Ly = -0.5f, Lz = 0.805f;
    const float Hx0 = Lx, Hy0 = Ly, Hz0 = Lz + 1.f;
    const float hl = 1.f / std::sqrt(Hx0 * Hx0 + Hy0 * Hy0 + Hz0 * Hz0);
    const float Hx = Hx0 * hl, Hy = Hy0 * hl, Hz = Hz0 * hl;
    const Color thin = rgb(196, 22, 30), mid = rgb(124, 6, 14), deep = rgb(46, 1, 6);
    const Color gloss = rgb(255, 238, 236), warm = rgb(255, 150, 150), rim = rgb(214, 40, 50);
    const float deep_absorb = 1.f - std::exp(-2.6f);
    for (int y = y0; y < y1; ++y) {
        const size_t row = size_t(y - gy0) * size_t(gw);
        for (int x = x0; x < x1; ++x) {
            const size_t i = row + size_t(x - gx0);
            const float f = t_field[i];
            if (f >= 1e3f) continue;
            const float cover = clamp01(0.5f - f);
            // The liquid's shadow on the wall behind it.
            if (cover < 1.f && lq.shadow > 0.f) {
                const float fs = t_field[size_t(y - sy - gy0) * size_t(gw) + size_t(x - sx - gx0)];
                const float sh = clamp01(0.5f - fs * 0.5f) * lq.shadow * (1.f - cover);
                if (sh > 0.f) c.put(x, y, rgb(0, 0, 0), sh);
            }
            if (cover <= 0.f) continue;
            const float gxv = 0.5f * (t_height[i + 1] - t_height[i - 1]);
            const float gyv = 0.5f * (t_height[i + size_t(gw)] - t_height[i - size_t(gw)]);
            const float g2 = gxv * gxv + gyv * gyv;
            const float nl = 1.f / std::sqrt(g2 + 1.f);
            const float nx = -gxv * nl, ny = -gyv * nl, nz = nl;
            // Deeper liquid swallows more light.
            const float s = clamp01(-f / lq.T);
            const float absorb = s >= 1.f ? deep_absorb : 1.f - std::exp(-2.6f * s);
            Color col = absorb < 0.55f ? mix(thin, mid, absorb / 0.55f) : mix(mid, deep, (absorb - 0.55f) / 0.45f);
            const float ndl = std::max(0.f, nx * Lx + ny * Ly + nz * Lz);
            col = scale(col, 0.45f + 0.75f * ndl);
            // A deep, still surface works like a dark mirror.
            if (lq.mirror > 0.f && s > 0.2f)
                col = mix(col, mirror(float(x), float(y), nx, ny), lq.mirror * smoothstep(0.2f, 0.9f, s));
            // Only curved liquid shows the light; flat, deep blood stays dark.
            const float bend = 1.f - nz;
            if (bend > 0.004f) {
                // Where the surface curves away, it picks up the red room around it.
                col = mix(col, rim, clamp01(bend * bend * lq.rim));
                // The bright window of the room, caught down one side of every run.
                if (bend > 0.015f) {
                    const float st = std::exp(-sq((nx + 0.36f) / 0.12f)) * smoothstep(0.015f, 0.08f, bend) *
                                     smoothstep(0.5f, 0.1f, ny);
                    col = mix(col, rgb(250, 196, 196), clamp01(st * lq.stripe));
                }
                // The wet shine: a sharp highlight and a softer sheen around it.
                const float ndh = std::max(0.f, nx * Hx + ny * Hy + nz * Hz);
                float p8 = ndh * ndh;
                p8 *= p8;
                p8 *= p8;
                float p64 = p8 * p8;
                p64 *= p64;
                p64 *= p64;
                const float curved = smoothstep(0.004f, 0.04f, bend);
                col = mix(col, warm, clamp01(lq.sheen * p8 * (0.4f + 0.6f * s) * curved));
                col = mix(col, gloss, clamp01(0.95f * p64 * curved));
            }
            c.put(x, y, col, cover * (0.78f + 0.22f * smoothstep(0.f, 0.3f, s)));
        }
    }
}

// A noise sampled every fourth column and blended between, for patterns
// that change slowly across the screen but are needed at every pixel.
struct Coarse {
    int x0 = 0, y0 = 0, w = 0, h = 0;
    std::vector<float> v;
    template <class Fn>
    void fill(int px0, int py0, int px1, int py1, Fn&& fn) {
        x0 = px0 - 4;
        y0 = py0;
        w = (px1 - x0) / 4 + 3;
        h = std::max(1, py1 - py0);
        v.resize(size_t(w) * size_t(h));
        for (int y = 0; y < h; ++y)
            for (int i = 0; i < w; ++i) v[size_t(y) * size_t(w) + size_t(i)] = fn(float(x0 + i * 4), float(y0 + y) + 0.5f);
    }
    float at(float x, float y) const {
        const int yi = std::clamp(int(y) - y0, 0, h - 1);
        const float fx = std::clamp((x - float(x0)) * 0.25f, 0.f, float(w - 1) - 0.001f);
        const int i = int(fx);
        const float* r = &v[size_t(yi) * size_t(w)];
        return r[i] + (r[i + 1] - r[i]) * (fx - float(i));
    }
};

struct Drip {
    float cx, w, len, bulb, seed;
};
struct Spot {
    float cx, cy, r;
};
}  // namespace

void Scene::draw_blood(Canvas& c, double t, bool still) {
    const float W = float(c.width()), H = float(c.height());
    const float tt = float(t);
    const float u = u_;
    // Keep clear of the brand (top left) and the clock (top right).
    auto over_header = [&](float x) {
        return std::max(smoothstep(330.f * u, 290.f * u, x), smoothstep(W - 220.f * u, W - 180.f * u, x));
    };

    // ---- The drips. Each creeps down slowly from the run along the top,
    // swells at its tip, lets a drop go, and draws back to start again.
    Drip drips[kDrips];
    struct Fall {
        float cx, y, r, stretch, landed_at, mass;
    };
    Fall falls[kDrips * 2];
    int nfall = 0;
    const float pool_depth = H * 0.045f;
    const float pool_level = H - pool_depth;
    for (int i = 0; i < kDrips; ++i) {
        const uint32_t h = uint32_t(i) * 2654435761u + 4099u;
        const float cx = drip_x(i, W);
        const float w = (1.7f + 2.8f * hash01(h + 2u)) * u;
        const float head = over_header(cx);
        const float reach = mix_f(H * (0.03f + 0.05f * hash01(h + 3u)), (6.f + 4.f * hash01(h + 3u)) * u, head);
        const float period = 10.f + 10.f * hash01(h + 4u);
        const float p = still ? 0.25f + 0.5f * hash01(h + 5u) : std::fmod(tt / period + hash01(h + 5u), 1.f);
        const float rest = reach * 0.45f;
        float len, bulb;
        if (p < 0.8f) {
            // Thick blood moves slowly at first and faster as the tip gets heavy.
            const float q = p / 0.8f;
            len = rest + (reach - rest) * (0.55f * q + 0.45f * q * q);
            bulb = w * (1.f + 0.7f * smoothstep(0.35f, 0.8f, p));
            // Heavy now, the drop trembles before it lets go.
            if (!still) {
                const float tremble = smoothstep(0.5f, 0.8f, p) * std::sin(tt * 15.f + hash01(h + 6u) * 6.28f);
                bulb *= 1.f + 0.07f * tremble;
                len += 0.35f * w * tremble;
            }
        } else {
            // The drop lets go; what is left of the run draws back and thickens again.
            const float q = (p - 0.8f) / 0.2f;
            len = reach + (rest - reach) * smoothstep(0.f, 1.f, q);
            bulb = w * (0.55f + 0.45f * smoothstep(0.15f, 1.f, q));
            // What is left springs back up and wobbles before it settles.
            if (!still) {
                const float spring = std::exp(-q * 5.f) * std::sin(q * 26.f);
                len -= 1.2f * w * spring;
                bulb *= 1.f + 0.2f * spring;
            }
            if (!still && nfall < kDrips * 2 - 1) {
                const float dt = (p - 0.8f) * period;
                const float g = 1900.f * u;
                const float y = reach + w * 1.2f + 0.5f * g * dt * dt;
                const float r = w * 1.45f;
                const float v = g * dt;
                // Where it reaches the pool, it is swallowed and leaves a ripple.
                const float land_t = std::sqrt(2.f * std::max(0.f, pool_level - reach - w * 1.2f) / g);
                const float stretch = 1.f + std::min(1.4f, v / (900.f * u));
                falls[nfall++] = {cx, y, r, stretch, (0.8f * period + land_t) - p * period, 1.f};
                // A small second drop follows a little behind, as the neck breaks.
                const float lag = 0.045f;
                if (dt > lag) {
                    const float ys = reach + w * 1.2f + 0.5f * g * (dt - lag) * (dt - lag);
                    falls[nfall++] = {cx + 0.4f * u, ys, r * 0.36f, 1.f + std::min(1.4f, g * (dt - lag) / (900.f * u)),
                                      (0.8f * period + land_t + lag) - p * period, 0.3f};
                }
            }
        }
        drips[i] = {cx, w, len, bulb, hash01(h + 6u) * 6.28f};
    }

    // ---- The run along the top edge, worked out once per column.
    const int cx0 = c.clip_x0(), cx1 = c.clip_x1();
    const float top_band = H * 0.1f;
    if (c.clip_y0() < int(top_band)) {
        static thread_local std::vector<float> edge;
        static thread_local std::vector<int> close_by;
        edge.assign(size_t(std::max(0, cx1 - cx0 + 2)), 0.f);
        close_by.assign(edge.size() * 2, -1);
        for (int x = cx0 - 1; x < cx1 + 1; ++x) {
            const float fx = float(x) + 0.5f;
            const float n = fbm(fx / (70.f * u), 0.5f, 1 << 12, 811u);
            const float n2 = fbm(fx / (23.f * u), 2.5f, 1 << 12, 337u);
            const float sag = still ? 0.f : 0.9f * u * std::sin(tt * 0.35f + fx / (41.f * u)) * n;
            const float tall = (5.f + 10.f * n * n + 2.f * n2) * u + sag;
            const float low = (3.5f + 3.5f * n + 1.f * n2) * u;
            edge[size_t(x - cx0 + 1)] = mix_f(tall, low, over_header(fx));
        }
        // Spatter flung along the top, smaller and higher over the text.
        std::vector<Spot> spots;
        for (int i = 0; i < 36; ++i) {
            const uint32_t h = uint32_t(i) * 2246822519u + 77u;
            const float x = W * hash01(h + 1u);
            const float head = over_header(x);
            const float yr = mix_f(H * 0.07f, 10.f * u, head);
            const float y = 7.f * u + (yr - 7.f * u) * std::pow(hash01(h + 2u), 1.8f);
            const float r = (0.5f + 1.5f * std::pow(hash01(h + 3u), 2.2f)) * u * (1.f - 0.5f * head);
            spots.push_back({x, y, r});
        }
        float bottom = 0.f;
        for (const Drip& d : drips) bottom = std::max(bottom, d.len + d.bulb * 2.6f);
        for (const Spot& s : spots) bottom = std::max(bottom, s.cy + s.r + 2.f);
        bottom = std::min(bottom + 4.f * u, top_band);
        // Which drips can reach each column.
        for (int x = cx0 - 1; x < cx1 + 1; ++x) {
            int k = 0;
            for (int i = 0; i < kDrips && k < 2; ++i)
                if (std::fabs(float(x) + 0.5f - drips[i].cx) < drips[i].bulb * 1.6f + 8.f * u)
                    close_by[size_t(x - cx0 + 1) * 2 + size_t(k++)] = i;
        }
        auto field = [&](float x, float y) {
            const int xi = std::clamp(int(x) - cx0 + 1, 0, int(edge.size()) - 1);
            float f = y - edge[size_t(xi)];
            for (int k = 0; k < 2; ++k) {
                const int i = close_by[size_t(xi) * 2 + size_t(k)];
                if (i < 0) break;
                const Drip& d = drips[i];
                // A wavering run that thins as it goes, with beads where it slows.
                const float yc = std::clamp(y, 0.f, d.len);
                const float q = yc / std::max(1.f, d.len);
                const float bead = 0.28f * d.w * (std::exp(-sq((yc - d.len * 0.48f) / (d.w * 1.6f))) +
                                                  std::exp(-sq((yc - d.len * 0.74f) / (d.w * 1.3f))));
                const float r = d.w * (1.f - 0.42f * q) + bead;
                const float xc = d.cx + 0.7f * u * std::sin(yc / (13.f * u) + d.seed) * q;
                const float run = std::hypot(x - xc, y - yc) - r;
                // The heavy drop at the tip, longer than it is wide.
                const float by = d.len + d.bulb * 0.75f;
                const float dy = (y - by) * (y < by ? 0.62f : 1.05f);
                const float tip = std::hypot(x - (d.cx + 0.7f * u * std::sin(d.len / (13.f * u) + d.seed)), dy) - d.bulb;
                f = smin(f, smin(run, tip, d.w * 0.9f), 5.f * u);
            }
            return f;
        };
        const Liquid lq{7.f * u, 1.2f * u, 2.2f * u, 0.5f, 0.6f * u, 0.5f, 0.55f, 0.1f};
        auto none = [](float, float) { return 0.f; };
        auto no_mirror = [](float, float, float, float) { return Color{}; };
        auto all_rows = [](int) { return 1 << 30; };
        // Blood dries unevenly, so the run is not quite smooth.
        auto clots = [&](float x, float y) { return vnoise(x / (16.f * u), y / (8.f * u), 23u); };
        // Below the run and its drips, a column is empty.
        auto reach_of = [&](int x) {
            const int xi = std::clamp(x - cx0 + 1, 0, int(edge.size()) - 1);
            float r = edge[size_t(xi)] + 8.f * u;
            for (int k = 0; k < 2; ++k) {
                const int i = close_by[size_t(xi) * 2 + size_t(k)];
                if (i >= 0) r = std::max(r, drips[i].len + drips[i].bulb * 2.6f + 4.f * u);
            }
            return int(r) + 2;
        };
        shade_liquid(c, cx0, 0, cx1, int(std::ceil(bottom)), lq, field, clots, no_mirror, reach_of);
        // Spatter: small round beads, each with its own shine.
        const Liquid dots{2.2f * u, 0.8f * u, 1.4f * u, 0.4f, 0.f};
        for (const Spot& s : spots) {
            if (s.cy - edge[size_t(std::clamp(int(s.cx) - cx0 + 1, 0, int(edge.size()) - 1))] < s.r) continue;
            const int b = int(std::ceil(s.r + 3.f * u));
            shade_liquid(c, int(s.cx) - b, int(s.cy) - b, int(s.cx) + b + 1, int(s.cy) + b + 1, dots,
                         [&](float x, float y) { return std::hypot(x - s.cx, (y - s.cy) * 0.9f) - s.r; }, none,
                         no_mirror, all_rows);
        }
    }

    // ---- Now and then a thin runner breaks away from the run along the top
    // and creeps down the wall, slowing as it goes, then dries where it stops.
    if (!still) {
        const Liquid thin{1.6f * u, 0.7f * u, 1.1f * u, 0.4f, 0.f, 0.6f, 0.4f, 0.1f};
        for (int k = 0; k < kRunners; ++k) {
            const RunnerPath path = runner_path(k, W, H, u);
            const float p = std::fmod(tt / path.period + path.offset, 1.f);
            if (p > 0.8f) continue;
            const float x0 = path.x, y0 = path.top, L = path.len - 6.f * u;
            const float q = std::min(1.f, p / 0.55f);
            const float head = y0 + 6.f * u + L * (1.f - std::pow(1.f - q, 2.2f));
            const float dry = 1.f - smoothstep(0.55f, 0.8f, p);
            const float w0 = 1.3f * u * dry, wh = 0.65f * u * dry;
            const float rb = (1.1f + 0.9f * (1.f - q)) * u * dry;
            if (rb < 0.3f * u) continue;
            auto wob = [&](float y) { return runner_wobble(path, y, u); };
            const int bx = int(6.f * u) + 2;
            const int by0 = int(y0) - 2, by1 = int(head + rb * 2.f + 3.f * u);
            if (by1 < c.clip_y0() || by0 > c.clip_y1()) continue;
            shade_liquid(
                c, int(x0) - bx, by0, int(x0) + bx + 1, by1, thin,
                [&](float px, float py) {
                    const float yy = std::clamp(py, y0, head);
                    const float sdown = (yy - y0) / std::max(1.f, head - y0);
                    const float wd = w0 + (wh - w0) * sdown;
                    const float line = std::hypot(px - (x0 + wob(yy)), py - yy) - wd;
                    const float bead = std::hypot(px - (x0 + wob(head)), (py - head - rb * 0.4f) * 0.85f) - rb;
                    return std::min(line, bead);
                },
                [](float, float) { return 0.f; }, [](float, float, float, float) { return Color{}; },
                [](int) { return 1 << 30; });
        }
    }

    // ---- Drops falling through, stretched by their speed.
    const Liquid drop{3.f * u, 1.2f * u, 2.f * u, 0.35f, 0.f};
    for (int i = 0; i < nfall; ++i) {
        const Fall& f = falls[i];
        if (f.landed_at < 0.f) continue;  // already in the pool
        const float rx = f.r / std::sqrt(f.stretch), ry = f.r * f.stretch;
        const int bx = int(rx + 4.f * u), by = int(ry * 1.6f + 4.f * u);
        shade_liquid(c, int(f.cx) - bx, int(f.y) - by, int(f.cx) + bx + 1, int(f.y) + by / 2 + 1, drop,
                     [&](float x, float y) {
                         const float dy = (y - f.y) / ry;
                         // Round below, drawn to a point above.
                         const float k = dy < 0.f ? 1.f + 0.9f * std::min(1.f, -dy) : 1.f;
                         return (std::hypot((x - f.cx) / rx * k, dy) - 1.f) * std::min(rx, ry);
                     },
                     [](float, float) { return 0.f; }, [](float, float, float, float) { return Color{}; },
                     [](int) { return 1 << 30; });
    }

    // ---- The pool along the bottom: a slow swell, with rings where drops land.
    const float pool_top = pool_level - 6.f * u;
    if (c.clip_y1() > int(pool_top)) {
        static thread_local std::vector<float> surf;
        surf.assign(size_t(std::max(0, cx1 - cx0 + 2)), 0.f);
        const float slow = still ? 0.f : tt;
        for (int x = cx0 - 1; x < cx1 + 1; ++x) {
            const float fx = float(x) + 0.5f;
            float s = pool_level + 1.4f * u * std::sin(fx / (110.f * u) + slow * 0.55f) +
                      4.f * u * (fbm(fx / (190.f * u) + slow * 0.015f, 3.3f, 1 << 12, 433u) - 0.5f);
            // A few places where the pool has crept higher up the wall.
            s -= 3.f * u * std::pow(fbm(fx / (60.f * u), 7.1f, 1 << 12, 91u), 3.f);
            surf[size_t(x - cx0 + 1)] = s;
        }
        // Each landed drop raises a ring that spreads and settles.
        for (int i = 0; i < nfall; ++i) {
            const float age = -falls[i].landed_at;
            if (age <= 0.f || age > 1.6f) continue;
            const float front = age * 120.f * u, fade = 2.f * u * falls[i].mass * std::exp(-age * 2.2f);
            const int r0 = std::max(cx0 - 1, int(falls[i].cx - front - 30.f * u));
            const int r1 = std::min(cx1 + 1, int(falls[i].cx + front + 30.f * u));
            for (int x = r0; x < r1; ++x) {
                const float d = std::fabs(float(x) + 0.5f - falls[i].cx);
                surf[size_t(x - cx0 + 1)] -= fade * std::exp(-sq((d - front) / (9.f * u))) * std::cos((d - front) / (4.f * u));
            }
        }
        auto field = [&](float x, float y) {
            return surf[size_t(std::clamp(int(x) - cx0 + 1, 0, int(surf.size()) - 1))] - y;
        };
        static thread_local Coarse waves, glints;
        const int ry0 = std::max(c.clip_y0(), int(pool_top)) - 6, ry1 = c.clip_y1() + 2;
        waves.fill(cx0 - 8, ry0, cx1 + 8, ry1, [&](float x, float y) {
            const float a = vnoise(x / (90.f * u) + slow * 0.12f, y / (26.f * u), 5u);
            const float b = vnoise(x / (40.f * u) - slow * 0.2f, y / (14.f * u) + slow * 0.1f, 19u);
            return a * 0.7f + b * 0.3f;
        });
        glints.fill(cx0 - 8, ry0, cx1 + 8, ry1, [&](float x, float y) {
            return vnoise(x / (46.f * u) + slow * 0.18f, y / (2.6f * u) + slow * 0.05f, 401u);
        });
        auto ripple = [&](float x, float y) { return waves.at(x, y); };
        const Liquid lq{2.8f * u, 0.f, 2.4f * u, 0.55f, 0.8f * u, 0.15f, 0.3f, 0.05f, 0.7f};
        // The room seen upside down in the pool, wobbling with its surface.
        const Canvas& room = backdrop_;
        auto mirror = [&](float x, float y, float nx, float ny) {
            const int mx = std::clamp(int(x + nx * 40.f * u), 0, room.width() - 1);
            const int my = std::clamp(int(2.f * pool_level - y + ny * 60.f * u), 0, room.height() - 1);
            const float* p = room.row(my) + size_t(mx) * 3;
            Color m{p[0] * 0.8f, p[1] * 0.35f, p[2] * 0.4f};
            // Light caught on the moving surface, in long thin streaks.
            const float depth = clamp01((y - pool_level) / (pool_depth * 0.9f));
            float g = glints.at(x, y);
            g = smoothstep(0.7f, 0.95f, g) * (1.f - 0.75f * depth);
            return mix(m, rgb(236, 120, 124), 0.55f * g);
        };
        shade_liquid(c, cx0, int(pool_top), cx1, c.height(), lq, field, ripple, mirror, [](int) { return 1 << 30; });
    }

    // ---- Bubbles that rise through the pool, sit on its surface and pop.
    if (!still && c.clip_y1() > int(pool_level - 10.f * u)) {
        const Liquid bub{2.2f * u, 0.5f * u, 1.1f * u, 0.3f, 0.f, 0.7f, 0.6f, 0.12f};
        for (int i = 0; i < 9; ++i) {
            const uint32_t h = uint32_t(i) * 2654435761u + 313u;
            const float period = 4.f + 5.f * hash01(h + 1u);
            const float p = std::fmod(tt / period + hash01(h + 2u), 1.f);
            if (p > 0.32f) continue;
            const float x = W * (0.04f + 0.92f * hash01(h + uint32_t(std::floor(tt / period + hash01(h + 2u))) * 7u));
            const float sy = pool_level + 1.4f * u * std::sin((x + 0.5f) / (110.f * u) + tt * 0.55f) +
                             4.f * u * (fbm((x + 0.5f) / (190.f * u) + tt * 0.015f, 3.3f, 1 << 12, 433u) - 0.5f) -
                             3.f * u * std::pow(fbm((x + 0.5f) / (60.f * u), 7.1f, 1 << 12, 91u), 3.f);
            // It swells on the surface for a moment, then is gone.
            const float q = p / 0.32f;
            const float r = (2.2f + 2.4f * hash01(h + 3u)) * u * (q < 0.85f ? smoothstep(0.f, 0.5f, q) : 1.f + (q - 0.85f) * 2.f);
            if (q > 0.97f) continue;
            const float cyb = sy - r * 0.7f;
            const int b = int(r + 3.f * u) + 1;
            shade_liquid(c, int(x) - b, int(cyb) - b, int(x) + b + 1, int(cyb) + b + 1, bub,
                         [&](float px, float py) { return std::max(std::hypot(px - x, py - cyb) - r, py - sy - 1.f); },
                         [](float, float) { return 0.f; }, [](float, float, float, float) { return Color{}; },
                         [](int) { return 1 << 30; });
            // A thin skin that catches the light, so it reads as a bubble.
            stroke_arc(c, x, cyb, r * 0.92f, std::max(0.8f, 0.5f * u), kPi * 1.1f, kPi * 1.9f, rgb(255, 200, 200), 0.35f);
            fill_circle(c, x - r * 0.38f, cyb - r * 0.42f, std::max(0.7f, r * 0.2f), rgb(255, 236, 236), 0.75f);
        }
    }

    // ---- Where a drop lands, a crown of droplets jumps up and falls back,
    // and a short column rises from the middle and sinks again.
    if (!still) {
        const Liquid bead{1.6f * u, 0.6f * u, 1.1f * u, 0.35f, 0.f};
        auto none = [](float, float) { return 0.f; };
        auto no_mirror = [](float, float, float, float) { return Color{}; };
        auto all_rows = [](int) { return 1 << 30; };
        const float g = 1900.f * u;
        for (int i = 0; i < nfall; ++i) {
            const Fall& f = falls[i];
            const float age = -f.landed_at;
            if (age <= 0.f || age > 0.6f) continue;
            const uint32_t seed = uint32_t(f.cx * 7.f) * 2654435761u + uint32_t(i);
            const int n = f.mass > 0.5f ? 7 : 3;
            for (int k = 0; k < n; ++k) {
                const float side = (k % 2 == 0 ? -1.f : 1.f);
                const float vx = side * (40.f + 130.f * hash01(seed + uint32_t(k) * 3u)) * u * f.mass;
                const float vy = (150.f + 170.f * hash01(seed + uint32_t(k) * 3u + 1u)) * u * std::sqrt(f.mass);
                const float x = f.cx + vx * age;
                const float y = pool_level - (vy * age - 0.5f * g * age * age);
                if (y > pool_level + 1.f * u) continue;
                const float r = (0.6f + 0.8f * hash01(seed + uint32_t(k) * 3u + 2u)) * u * (0.6f + 0.4f * f.mass);
                const int b = int(r + 3.f * u) + 1;
                shade_liquid(c, int(x) - b, int(y) - b, int(x) + b + 1, int(y) + b + 1, bead,
                             [&](float px, float py) { return std::hypot(px - x, py - y) - r; }, none, no_mirror,
                             all_rows);
            }
            if (f.mass > 0.5f && age < 0.4f) {
                const float rise = 16.f * u * std::sin(kPi * age / 0.4f);
                const float top = pool_level - rise, wj = 1.3f * u;
                const int bx = int(wj * 2.f + 4.f * u);
                shade_liquid(c, int(f.cx) - bx, int(top - wj * 2.f) - 2, int(f.cx) + bx + 1, int(pool_level) + 3, bead,
                             [&](float px, float py) {
                                 const float yy = std::clamp(py, top, pool_level);
                                 const float wd = wj * (1.f + 0.8f * (yy - top) / std::max(1.f, rise));
                                 return std::min(std::hypot(px - f.cx, py - yy) - wd,
                                                 std::hypot(px - f.cx, py - top) - wj * 1.4f);
                             },
                             none, no_mirror, all_rows);
            }
        }
    }
}

// ---------------------------------------------------------------------------
// The XMB itself.

void Scene::draw_xmb(Canvas& c, const Model& m, const SceneState& s, float enter) {
    const float W = float(c.width()), H = float(c.height());
    const bool still = m.reduce_motion();
    const float rowY = H * 0.29f, baseX = W * 0.27f, spacing = 128 * u_;
    const float catAt = m.category_at();
    const float slide = (1.f - enter) * 120.f * u_;
    const auto& cats = m.categories();
    // Icons the open panel slides over fade out rather than being cut in half.
    const float coverLeft = W - (400.f * u_ + 40.f * u_);
    for (int i = 0; i < int(cats.size()); ++i) {
        const float dist = std::fabs(float(i) - catAt);
        const float focus = std::max(0.f, 1.f - dist);
        const float cx = baseX + (float(i) - catAt) * spacing + slide * (1.f + float(i) * 0.25f);
        if (cx < -spacing || cx > W + spacing) continue;
        const float size = (36.f + 16.f * focus) * u_;
        const float edge = clamp01(std::min(cx + spacing * 0.5f, W - cx) / spacing);
        const float covered = m.panel_open() * clamp01((cx + 80.f * u_ - coverLeft) / (40.f * u_));
        const float alpha = enter * (0.48f + 0.52f * focus) * edge * (1.f - covered);
        if (alpha < 0.03f) continue;
        add_hit({{cx - 44 * u_, rowY - 38 * u_, 88 * u_, 76 * u_}, i, -1, -1, false});
        const bool current = i == m.category();
        const float age = still_ ? 10.f : float(s.time - category_moved_);
        const float kick = current ? punch(age) : 0.f;
        const float sz = size * (1.f + 0.16f * kick);
        if (focus > 0.05f) {
            glow(c, cx, rowY, 50.f * u_ * focus, kAccent, 0.36f * focus * enter);
            glow(c, cx, rowY, 22.f * u_ * focus, kHot, (0.16f + 0.25f * std::max(0.f, kick)) * focus * enter);
        }
        // The focused category grows and brightens, with a red pulse when
        // it is picked.
        const float heat = current ? clamp01(1.f - age / 0.45f) : 0.f;
        draw_icon(c, cats[size_t(i)].icon, cx + 1.f * u_, rowY + 2.f * u_, sz, rgb(0, 0, 0), alpha * 0.45f * focus);
        draw_icon(c, cats[size_t(i)].icon, cx, rowY, sz,
                  mix(mix(rgb(190, 182, 182), kInk, focus), rgb(255, 90, 96), heat * 0.8f), alpha);
        if (current && !still_) draw_sparks(c, cx, rowY, age, moves_ * 31u + 7u, 16, -kPi * 0.5f, kPi * 2.f, 380.f);
        if (focus > 0.02f) {
            const std::string name = upper(cats[size_t(i)].name);
            const float px = 12.5f * u_, tr = 1.8f * u_, tw = fonts_.ui.width(name, px, tr);
            const float ly = rowY + 42 * u_;
            fonts_.ui.draw(c, name, px, cx - tw * 0.5f + 1.f * u_, ly + 1.2f * u_, rgb(0, 0, 0), 0.7f * alpha * focus, tr);
            fonts_.ui.draw(c, name, px, cx - tw * 0.5f, ly, kInk, alpha * focus, tr, Blend::over, [&](float, float y) {
                const float v = clamp01((y - (ly - px * 0.72f)) / (px * 0.72f));
                return mix(rgb(250, 246, 246), rgb(214, 180, 182), v * v);
            });
            // A short red line under the name, drawn out from the middle.
            const float grow = current ? (still_ ? 1.f : ease(clamp01(age / 0.35f))) : 0.f;
            const float lw = (tw * 0.55f) * grow * focus;
            if (lw > 1.f) {
                const float ly2 = ly + 8.f * u_, lh = std::max(1.5f, 1.6f * u_);
                glow(c, cx, ly2, lw * 0.6f, kAccent, 0.22f * alpha * focus);
                fill_round_rect(c, {cx - lw * 0.5f, ly2 - lh * 0.5f, lw, lh}, lh * 0.5f, mix(kAccent, rgb(255, 120, 124), 0.4f),
                                alpha * focus);
            }
        }
    }

    const int shown = std::clamp(int(std::lround(catAt)), 0, int(cats.size()) - 1);
    const float columnAlpha = enter * std::max(0.f, 1.f - std::fabs(float(shown) - catAt) * 2.f);
    if (columnAlpha <= 0.01f) return;
    const std::vector<Item> items = m.items(shown);
    const float at = m.item_at(shown);
    const float columnX = baseX + (float(shown) - catAt) * spacing + slide * 0.6f;
    const float panelLeft = W - (400.f * u_ + 40.f * u_) * m.panel_open();
    auto item_y = [&](float off) {
        if (off >= 0) return rowY + 96 * u_ + off * 48 * u_ + 20 * u_ * std::min(off, 1.f);
        if (off >= -1) return rowY - 72 * u_ + (off + 1) * (168 * u_);
        return rowY - 72 * u_ + (off + 1) * 46 * u_;
    };
    for (int j = 0; j < int(items.size()); ++j) {
        const Item& it = items[size_t(j)];
        const float off = float(j) - at;
        const float focus = std::max(0.f, 1.f - std::fabs(off));
        const float cy = item_y(off);
        if (cy < 96 * u_ || cy > H - 60 * u_) continue;
        const float crossing = off < 0 && off > -1 ? 1.f - std::sin(-off * kPi) * 0.85f : 1.f;
        const float fade_far = clamp01(1.f - (std::fabs(off) - (off < 0 ? 2.5f : 5.5f)) * 0.5f);
        // Items deal in from the left one after another when a category opens.
        const float deal = still_ ? 1.f : ease(clamp01((float(s.time - category_moved_) - 0.035f * float(std::max(0, j - int(at) + 1))) / 0.22f));
        const float alpha = columnAlpha * crossing * (off < -0.5f ? 0.5f : 0.74f + 0.26f * focus) * fade_far * deal;
        if (alpha < 0.02f) continue;
        const float dealX = (1.f - deal) * -40.f * u_;
        const bool game = it.action == Action::play;
        const float tile = game ? (32.f + 30.f * focus) * u_ : (32.f + 10.f * focus) * u_;
        const float colX = columnX + dealX;
        const float rowLeft = colX - 48 * u_;
        const float rowRight = std::min(std::min(W - 24 * u_, panelLeft - 24 * u_), colX + 600 * u_);
        const float rowH = std::max(tile, 46.f * u_) + 14 * u_ * focus;
        const Rect selection{rowLeft, cy - rowH * 0.5f, std::max(0.f, rowRight - rowLeft), rowH};
        if (alpha >= 0.14f) {
            const float hh = std::min(23.f * u_, rowH * 0.5f);
            add_hit({{rowLeft, cy - hh, std::max(0.f, rowRight - rowLeft), 2 * hh}, shown, j, -1, false});
        }
        const float highlight = focus * focus * (3 - 2 * focus) * columnAlpha;
        if (highlight > 0.01f) draw_selection(c, selection, highlight, s.time, still);
        if (game) {
            const float tileAlpha = std::min(1.f, alpha * 1.25f);
            const bool current = j == m.item(shown);
            const float since = still_ ? 10.f : float(s.time - std::max(item_moved_, category_moved_));
            const float ignite = current ? clamp01(1.f - since / 0.6f) : 0.f;
            draw_badge(c, m.games()[size_t(it.arg)], colX, cy, tile, tileAlpha, ignite * ignite, focus);
        }
        if (!game) {
            const float iconAlpha = std::min(1.f, alpha * 1.25f);
            const float iconSize = tile * (0.62f + 0.08f * focus);
            draw_icon(c, it.icon, colX, cy, iconSize, kInk, iconAlpha);
        }
        const float textX = colX + tile * 0.5f + 16 * u_;
        const float textW = std::max(0.f, rowRight - textX - 16 * u_);
        if (focus > 0.5f) {
            const float tpx = 30 * u_, dpx = 13.5f * u_, tr = 0.6f * u_;
            const std::string title = ellipsize(fonts_.title, upper(it.title), tpx, textW - tr * 24);
            const float block = fonts_.title.ascent(tpx) + 8 * u_ + fonts_.body.ascent(dpx);
            const float top = cy - block * 0.5f;
            const float tb = top + fonts_.title.ascent(tpx);
            const float a = std::min(1.f, alpha * (0.4f + 0.6f * focus));
            const bool current = j == m.item(shown);
            const float since = still_ ? 10.f : float(s.time - std::max(item_moved_, category_moved_));
            const float heat = current ? clamp01(1.f - since / 0.4f) * 0.8f : 0.f;
            display_text(c, fonts_.title, title, tpx, textX, tb, tr, heat, a, kInk, rgb(208, 200, 200));
            if (current && !still_ && since < 1.f)
                draw_sparks(c, textX - 6 * u_, cy, since, moves_ * 131u + 3u, 12, 0.f, kPi * 0.9f, 340.f);
            float dx = textX;
            // The detail settles in under the title a moment after the move.
            const float settle = (current && !still_) ? ease(clamp01((since - 0.06f) / 0.3f)) : 1.f;
            const float dy = tb + 8 * u_ + fonts_.body.ascent(dpx) + (1.f - settle) * 6.f * u_;
            std::string body = it.detail;
            // Every selected row carries a small glass chip at the right of its
            // name: a setting's current choice, a game's disc state, or what
            // pressing it does. The line under it keeps only the description.
            std::string value;
            bool lit = true;
            const size_t cut = it.detail.find("  \xC2\xB7  ");
            if (it.action == Action::option) {
                value = it.detail.substr(0, cut);
                if (cut != std::string::npos) body = it.detail.substr(cut + 6);
            } else if (game) {
                const GameSlot& g = m.games()[size_t(it.arg)];
                if (g.disc.empty()) { value = "Not added"; lit = false; }
                else if (!g.disc_found) { value = "Disc not found"; lit = false; body = "Choose the disc image again"; }
                else { value = "Ready"; if (cut != std::string::npos) body = it.detail.substr(cut + 6); }
            } else if (it.action == Action::open_folder) {
                value = "Open folder";
            } else if (it.action == Action::info) {
                value = "View";
            } else if (it.action == Action::self_test) {
                value = "Run";
            } else if (it.action == Action::add_disc) {
                value = "Browse";
            }
            if (!value.empty()) {
                for (size_t d; (d = value.find("  ")) != std::string::npos;) value.erase(d, 1);
                const float vpx = 13.f * u_;
                const float vw = fonts_.body.width(value, vpx, 0.f);
                const float chipH = 26.f * u_, padX = 11.f * u_;
                const float dotW = game && lit ? 12.f * u_ : 0.f;
                const float titleMid = tb - fonts_.title.ascent(tpx) * 0.42f;
                const Rect chip{rowRight - 18.f * u_ - vw - 2 * padX - dotW, titleMid - chipH * 0.5f, vw + 2 * padX + dotW, chipH};
                if (chip.x > textX + fonts_.title.width(title, tpx, tr) + 20.f * u_) {
                    const float ca = a * focus * settle;
                    const Color rim = lit ? mix(kAccent, rgb(255, 140, 140), 0.35f) : rgb(120, 108, 110);
                    fill_round_rect(c, chip, chipH * 0.5f, rgb(22, 8, 10), 0.55f * ca);
                    fill_round_rect(c, {chip.x, chip.y, chip.w, chip.h * 0.5f}, chipH * 0.5f, rgb(255, 255, 255), 0.04f * ca);
                    stroke_round_rect(c, chip, chipH * 0.5f, 1.f * u_, rim, 0.7f * ca);
                    if (dotW > 0.f) {
                        const float bx = chip.x + padX + 3.f * u_, by = chip.y + chipH * 0.5f;
                        const float pulse = still_ ? 1.f : 0.7f + 0.3f * std::sin(float(s.time) * 1.6f);
                        glow(c, bx, by, 8.f * u_, kAccent, 0.45f * pulse * ca);
                        fill_circle(c, bx, by, 3.f * u_, rgb(255, 110, 116), ca);
                    }
                    const float vb = chip.y + chipH * 0.5f + fonts_.body.ascent(vpx) * 0.36f;
                    fonts_.body.draw(c, value, vpx, chip.x + padX + dotW, vb, lit ? kInk : rgb(200, 190, 192), 0.95f * ca);
                } else if (it.action == Action::option) {
                    body = it.detail;
                }
            }
            const float avail = std::max(0.f, textW - (dx - textX));
            const float full = fonts_.body.width(body, dpx, 0.f);
            const float da = a * 0.88f * focus * settle;
            if (full <= avail || still_ || !current) {
                const std::string detail = ellipsize(fonts_.body, body, dpx, avail);
                fonts_.body.draw(c, detail, dpx, dx, dy, kWarm, da);
            } else {
                // Too long to fit: hold the start for a moment, then scroll it
                // along like the XMB does, looping with a gap.
                const float gap = 60.f * u_, speed = 34.f * u_, hold = 2.4f;
                const float loop = full + gap;
                const float phase = std::fmod(since, hold + loop / speed);
                const float off = phase < hold ? 0.f : (phase - hold) * speed;
                const float asc = fonts_.body.ascent(dpx), desc = -fonts_.body.descent(dpx);
                c.set_clip({dx, dy - asc - 4.f * u_, avail, asc + desc + 8.f * u_});
                fonts_.body.draw(c, body, dpx, dx - off, dy, kWarm, da);
                if (off > 0.f) fonts_.body.draw(c, body, dpx, dx - off + loop, dy, kWarm, da);
                c.reset_clip();
            }
        } else {
            const Font& f = fonts_.display;
            const float ipx = 21 * u_, tr = 0.6f * u_;
            const std::string title = ellipsize(f, upper(it.title), ipx, textW - tr * 20);
            const float base = cy + f.ascent(ipx) * 0.36f;
            f.draw(c, title, ipx, textX + 0.8f * u_, base + 1.4f * u_, rgb(0, 0, 0), 0.55f * alpha, tr);
            f.draw(c, title, ipx, textX, base, rgb(226, 220, 220), alpha, tr);
            // A setting shows its current choice at the right of its row, the
            // way the XMB does, and a game says when its disc is missing.
            std::string value;
            if (it.action == Action::option) {
                value = it.detail.substr(0, it.detail.find("  \xC2\xB7  "));
            } else if (it.action == Action::open_folder) {
                value = "Open folder";
            } else if (it.action == Action::info) {
                value = "View";
            } else if (it.action == Action::self_test) {
                value = "Run";
            } else if (game) {
                const GameSlot& g = m.games()[size_t(it.arg)];
                if (g.disc.empty()) value = "Not added";
                else if (!g.disc_found) value = "Disc not found";
            }
            if (!value.empty()) {
                const float vpx = 13.5f * u_;
                const float vx = rowRight - 22.f * u_ - fonts_.body.width(value, vpx, 0.f);
                if (vx > textX + f.width(title, ipx, tr) + 28.f * u_) {
                    const float vb = cy + fonts_.body.ascent(vpx) * 0.36f;
                    fonts_.body.draw(c, value, vpx, vx, vb, rgb(196, 182, 184), alpha * 0.72f);
                }
            }
        }
    }
    // A slim rail at the left of a long list, its thumb showing where the
    // selection sits. It brightens while the selection moves.
    if (items.size() > 4 && columnAlpha > 0.02f) {
        const float n = float(items.size());
        const float railX = columnX - 66.f * u_;
        const float top = rowY + 60.f * u_;
        const float len = std::min(300.f * u_, H - 110.f * u_ - top);
        if (len > 40.f * u_) {
            const float since = still_ ? 10.f : float(s.time - item_moved_);
            const float wake = 0.55f + 0.45f * clamp01(1.f - (since - 0.8f) / 0.8f);
            const float ra = columnAlpha * wake;
            fill_round_rect(c, {railX - 1.5f * u_, top, 3.f * u_, len}, 1.5f * u_, rgb(255, 255, 255), 0.08f * ra);
            const float thumb = std::max(22.f * u_, len / n * 2.f);
            const float ty = top + (len - thumb) * clamp01(at / std::max(1.f, n - 1.f));
            glow_line(c, railX, ty + 3.f * u_, railX, ty + thumb - 3.f * u_, 7.f * u_, kAccent, 0.35f * ra);
            fill_round_rect(c, {railX - 1.5f * u_, ty, 3.f * u_, thumb}, 1.5f * u_, mix(kAccent, rgb(255, 130, 136), 0.4f), 0.9f * ra);
        }
    }
    draw_panel(c, m, s, rowY, enter);
}

// The panel that opens on the right for a setting's choices or an info page.
void Scene::draw_panel(Canvas& c, const Model& m, const SceneState& s, float rowY, float enter) {
    const float open = m.panel_open();
    if (open <= 0.01f) return;
    const float W = float(c.width()), H = float(c.height());
    const float pw = 400 * u_;
    const float px = W - 40 * u_ - pw + (1.f - ease(open)) * 60.f * u_;
    const float alpha = ease(open) * enter;
    const bool options = m.panel() == Model::Panel::options;
    // While closing, keep drawing what was open.
    std::string title, about;
    std::vector<std::string> choices;
    std::vector<InfoLine> lines;
    int current = -1;
    const bool show_options = options || (m.panel() == Model::Panel::none && open > 0 && last_was_options_);
    if (show_options) {
        const Option& o = m.options()[size_t(m.panel_option())];
        title = o.title;
        about = o.about;
        for (auto& ch : o.choices) choices.push_back(ch.first);
        current = o.value;
    } else {
        title = Model::info_title(m.panel_info());
        lines = m.info(m.panel_info());
    }
    const float pad = 22 * u_;
    const float apx = 13.5f * u_, aline = 18 * u_;
    const std::vector<std::string> about_lines =
        about.empty() ? std::vector<std::string>{} : wrap(fonts_.body, about, apx, pw - 2 * pad);
    const float rowH = show_options ? 38 * u_ : 32 * u_;
    const int rows = show_options ? int(choices.size()) : int(lines.size());
    const float header = 54 * u_ + float(about_lines.size()) * aline;
    float ph = header + float(rows) * rowH + 18 * u_;
    const float maxH = H - 150 * u_;
    ph = std::min(ph, maxH);
    const float py = std::clamp(rowY - 40 * u_, 104 * u_, H - 46 * u_ - ph);
    const Rect panel{px, py, pw, ph};
    const float radius = 14 * u_;
    add_hit({panel, -1, -1, -1, true});
    // Shadow, glass and edge.
    c.shade(
        {panel.x - 30 * u_, panel.y - 20 * u_, panel.w + 60 * u_, panel.h + 60 * u_},
        [&](float x, float y) {
            return sd_round_rect(x, y, {panel.x, panel.y + 10 * u_, panel.w, panel.h}, radius) - 26 * u_;
        },
        [&](float x, float y, float& a) {
            const float d = sd_round_rect(x, y, {panel.x, panel.y + 10 * u_, panel.w, panel.h}, radius);
            const float f = clamp01(1.f - (d + 6 * u_) / (32 * u_));
            a *= f * f * 0.6f * alpha;
            return rgb(0, 0, 0);
        });
    c.shade(
        panel, [&](float x, float y) { return sd_round_rect(x, y, panel, radius); },
        [&](float, float y, float& a) {
            const float v = (y - panel.y) / panel.h;
            a *= alpha * (0.93f - 0.05f * v);
            return mix(rgb(40, 26, 22), rgb(16, 11, 10), clamp01(v * 1.6f));
        });
    c.shade(
        {panel.x, panel.y, panel.w, 70 * u_},
        [&](float x, float y) { return sd_round_rect(x, y, panel, radius); },
        [&](float, float y, float& a) {
            const float v = clamp01((y - panel.y) / (70 * u_));
            a *= alpha * 0.10f * (1.f - v) * (1.f - v);
            return rgb(255, 255, 255);
        },
        Blend::screen);
    c.shade(
        panel, [&](float x, float y) { return std::fabs(sd_round_rect(x, y, panel, radius) + 0.5f * u_) - 0.55f * u_; },
        [&](float x, float y, float& a) {
            const float k = clamp01(((x - panel.x) / panel.w + (y - panel.y) / panel.h) * 0.6f);
            a *= alpha * (0.7f - 0.55f * k);
            return mix(kAccent, rgb(236, 220, 222), k);
        });
    // Header.
    const float tx = panel.x + pad;
    const float tpx = 24 * u_;
    const std::string head = ellipsize(fonts_.title, upper(title), tpx, pw - 2 * pad);
    display_text(c, fonts_.title, head, tpx, tx, panel.y + 20 * u_ + fonts_.title.ascent(tpx), 0.6f * u_, 0, alpha, kInk,
                 rgb(208, 200, 200));
    float y = panel.y + 52 * u_;
    for (const std::string& l : about_lines) {
        fonts_.body.draw(c, l, apx, tx, y + fonts_.body.ascent(apx) - 3 * u_, kWarm, alpha * 0.85f);
        y += aline;
    }
    line(c, tx, y + 4 * u_, panel.x + pw - pad, y + 4 * u_, 1.f * u_, rgb(220, 200, 204), 0.16f * alpha);
    y += 10 * u_;
    const float list_top = y, list_h = std::max(0.f, panel.y + panel.h - y - 8 * u_);
    // Long lists scroll to keep the choice in view, with a slim rail on the right.
    float scroll = 0;
    const float content = float(rows) * rowH;
    if (show_options && content > list_h + 0.5f) {
        scroll = std::clamp(m.panel_choice_at() * rowH - (list_h - rowH) * 0.5f, 0.f, content - list_h);
        const float rail_x = panel.x + pw - 8 * u_, rail_w = std::max(2.f, 3.f * u_);
        fill_round_rect(c, {rail_x, list_top, rail_w, list_h}, rail_w * 0.5f, rgb(236, 220, 222), 0.10f * alpha);
        const float thumb_h = std::max(18.f * u_, list_h * list_h / content);
        const float thumb_y = list_top + (list_h - thumb_h) * (scroll / (content - list_h));
        fill_round_rect(c, {rail_x, thumb_y, rail_w, thumb_h}, rail_w * 0.5f, mix(kHot, kAccent, 0.4f), 0.85f * alpha);
    }
    c.set_clip({panel.x, list_top, panel.w, list_h});
    y -= scroll;
    if (show_options) {
        const float sel_y = y + m.panel_choice_at() * rowH;
        draw_selection(c, {panel.x + 8 * u_, sel_y + 3 * u_, pw - 22 * u_, rowH - 6 * u_}, alpha, s.time,
                       m.reduce_motion());
        for (int i = 0; i < rows; ++i) {
            const float ry = y + float(i) * rowH;
            if (ry + rowH > list_top && ry < list_top + list_h) {
                const float t0 = std::max(ry, list_top), t1 = std::min(ry + rowH, list_top + list_h);
                add_hit({{panel.x, t0, pw, t1 - t0}, -1, -1, i, true});
            }
            const Font& f = fonts_.display;
            const float ipx = 20 * u_;
            const float focus = std::max(0.f, 1.f - std::fabs(float(i) - m.panel_choice_at()));
            const std::string text = ellipsize(f, choices[size_t(i)], ipx, pw - 2 * pad - 30 * u_);
            f.draw(c, text, ipx, tx + 10 * u_, ry + rowH * 0.5f + f.ascent(ipx) * 0.36f, kInk,
                   alpha * (0.72f + 0.28f * focus), 0.5f * u_);
            if (i == current) {
                // A check mark for the value in use.
                const float mx = panel.x + pw - pad - 8 * u_, my = ry + rowH * 0.5f;
                line(c, mx - 6 * u_, my, mx - 2 * u_, my + 4 * u_, 1.8f * u_, kHot, alpha);
                line(c, mx - 2 * u_, my + 4 * u_, mx + 6 * u_, my - 5 * u_, 1.8f * u_, kHot, alpha);
            }
        }
    } else {
        const float label_w = 104 * u_, lpx = 13.5f * u_, vpx = 14.5f * u_;
        for (int i = 0; i < rows; ++i) {
            const float ry = y + float(i) * rowH;
            const float base = ry + rowH * 0.5f + fonts_.ui.ascent(vpx) * 0.36f;
            fonts_.body.draw(c, ellipsize(fonts_.body, lines[size_t(i)].label, lpx, label_w - 8 * u_), lpx,
                             tx, base, kMuted, alpha);
            fonts_.ui.draw(c, ellipsize(fonts_.ui, lines[size_t(i)].value, vpx, pw - 2 * pad - label_w), vpx,
                           tx + label_w, base, kInk, alpha, 0.3f * u_);
            if (i + 1 < rows)
                line(c, tx, ry + rowH, panel.x + pw - pad, ry + rowH, 1.f * u_, rgb(236, 220, 222), 0.06f * alpha);
        }
    }
    c.reset_clip();
}

// ---------------------------------------------------------------------------
// Footer: status on the left, button hints on the right.

void Scene::draw_footer(Canvas& c, const Model& m, const SceneState& s, float enter) {
    const float W = float(c.width()), H = float(c.height());
    const float base = H - 30 * u_;
    const Font& body = fonts_.body;
    const float hpx = 14 * u_;
    // Hints, laid out from the right.
    struct Hint {
        int glyph;  // 0 key, 1 cross, 2 circle
        std::string key, text;
    };
    std::vector<Hint> hints;
    const bool panel = m.panel() != Model::Panel::none;
    // A soft shadow along the bottom keeps the hints readable over the blood.
    const float band = 68 * u_;
    c.shade(
        {0, H - band, W, band}, [&](float, float y) { return (H - band) - y; },
        [&](float, float y, float& a) {
            const float k = clamp01((y - (H - band)) / band);
            a *= 0.42f * k * k * (3 - 2 * k) * enter;
            return rgb(8, 5, 5);
        });
    // A hairline of red light across the top of the hints, fading at each end.
    {
        const float ly = H - 52.f * u_;
        const float lit = room_light(s.time, still_);
        c.shade(
            {W * 0.5f, ly - 1.f, W * 0.5f - 40.f * u_, 2.f + u_},
            [&](float, float y) { return std::fabs(y - ly) - 0.5f * u_; },
            [&](float x, float, float& a) {
                const float f = (x - W * 0.5f) / (W * 0.5f - 40.f * u_);
                a *= 0.35f * enter * lit * smoothstep(0.f, 0.5f, f) * smoothstep(1.f, 0.85f, f);
                return rgb(220, 40, 48);
            },
            Blend::screen);
    }
    if (s.pad_hints) {
        if (m.panel() == Model::Panel::info) hints = {{2, "", "Close"}};
        else hints = {{1, "", panel ? "Choose" : "Select"}, {2, "", "Back"}};
    } else {
        if (m.panel() == Model::Panel::info) hints = {{0, "Esc", "Close"}};
        else hints = {{0, "Enter", panel ? "Choose" : "Select"}, {0, "Esc", "Back"}};
        if (!panel) hints.insert(hints.begin() + 1, {3, "", "Category"});
    }
    float x = W - 48 * u_;
    for (auto it = hints.rbegin(); it != hints.rend(); ++it) {
        const float tw = body.width(it->text, hpx);
        x -= tw;
        body.draw(c, it->text, hpx, x, base, kWarm, 0.82f * enter);
        x -= 7 * u_;
        const float cy = base - body.ascent(hpx) * 0.36f;
        if (it->glyph == 3) {
            // Left and right arrow keys, drawn so no font has to have them.
            const float kw = 19 * u_;
            for (int side = 1; side >= 0; --side) {
                const Rect cap{x - kw, cy - 9.5f * u_, kw, 19 * u_};
                key_cap(c, cap, u_, enter);
                const float ax = cap.x + kw * 0.5f, k = 3.4f * u_;
                const float dir = side == 1 ? 1.f : -1.f;
                const float tri[6] = {ax + dir * k, cy, ax - dir * k * 0.7f, cy - k, ax - dir * k * 0.7f, cy + k};
                fill_convex(c, tri, 3, kInk, 0.9f * enter);
                x -= kw + (side == 1 ? 4 * u_ : 0);
            }
        } else if (it->glyph == 0) {
            const float kpx = 10.5f * u_, kw = std::max(19 * u_, fonts_.ui.width(it->key, kpx) + 12 * u_);
            const Rect cap{x - kw, cy - 9.5f * u_, kw, 19 * u_};
            key_cap(c, cap, u_, enter);
            fonts_.ui.draw(c, it->key, kpx, cap.x + (kw - fonts_.ui.width(it->key, kpx)) * 0.5f,
                           cy + fonts_.ui.ascent(kpx) * 0.36f, kInk, 0.9f * enter);
            x -= kw;
        } else {
            const float r = 9.5f * u_, bx = x - r;
            fill_circle(c, bx, cy + 1.5f * u_, r, rgb(0, 0, 0), 0.35f * enter);
            c.shade(
                {bx - r - 1, cy - r - 1, 2 * r + 2, 2 * r + 2}, [&](float px, float py) { return sd_circle(px, py, bx, cy, r); },
                [&](float, float py, float& a) {
                    const float v = clamp01((py - (cy - r)) / (2 * r));
                    a *= enter * 0.82f;
                    return mix(rgb(62, 50, 52), rgb(22, 17, 18), v);
                });
            stroke_circle(c, bx, cy, r, std::max(1.f, 0.9f * u_), rgb(236, 220, 222), 0.4f * enter);
            if (it->glyph == 1) {
                const float k = 3.8f * u_;
                line(c, bx - k, cy - k, bx + k, cy + k, 1.6f * u_, rgb(150, 190, 255), enter);
                line(c, bx - k, cy + k, bx + k, cy - k, 1.6f * u_, rgb(150, 190, 255), enter);
            } else {
                stroke_circle(c, bx, cy, 4.2f * u_, 1.6f * u_, rgb(255, 120, 120), enter);
            }
            x -= 2 * r;
        }
        x -= 18 * u_;
    }
    // Status.
    if (s.status.empty()) return;
    const float cy = base - body.ascent(hpx) * 0.36f;
    const float dot_x = 52 * u_;
    if (s.busy) {
        const float a0 = float(s.time) * 5.f;
        stroke_circle(c, dot_x, cy, 6 * u_, 1.8f * u_, rgb(236, 220, 222), 0.18f * enter);
        stroke_arc(c, dot_x, cy, 6 * u_, 1.8f * u_, a0, a0 + kPi * 1.1f, kEmber, enter);
    } else {
        const Color dot = s.error ? rgb(255, 92, 92) : rgb(220, 40, 46);
        glow(c, dot_x, cy, 12 * u_, dot, 0.35f * enter);
        fill_circle(c, dot_x, cy, 3.5f * u_, dot, enter);
    }
    const float maxw = std::max(0.f, x - 68 * u_ - 24 * u_);
    body.draw(c, ellipsize(body, s.status, hpx, maxw), hpx, 66 * u_, base, s.error ? rgb(255, 150, 150) : kWarm,
              0.9f * enter);
}

// ---------------------------------------------------------------------------

void Scene::add_hit(const Hit& hit) {
    if (t_record_hits) hits_.push_back(hit);
}

void Scene::draw(Canvas& c, const Model& m, const SceneState& s) {
    hits_.clear();
    const int w = c.width(), h = c.height();
    u_ = std::max(0.45f, std::min(float(w) / 1280.f, float(h) / 720.f));
    if (w != bw_ || h != bh_) build_backdrop(w, h);
    c.reset_clip();
    const bool still = m.reduce_motion();
    still_ = still;
    now_ = s.time;
    const float enter = still ? 1.f : ease(float(s.time) / 0.9f);
    // Note when the selection moves, for the animations that follow it.
    if (m.category() != last_category_) {
        if (last_category_ >= 0) {
            category_moved_ = s.time;
            ++moves_;
        } else {
            category_moved_ = s.time - 0.4;  // first frame: the menu deals in with the brand
        }
        last_category_ = m.category();
        last_item_ = m.item(m.category());
    } else if (m.item(m.category()) != last_item_) {
        item_moved_ = s.time;
        ++moves_;
        last_item_ = m.item(m.category());
    }
    // Software drawing at 60 frames a second is heavy, so the screen is split
    // into bands of rows drawn on several threads at once. Each band draws the
    // whole scene clipped to its rows; only the first records what can be
    // pointed at.
    parallel_rows(h, [&](int y0, int y1) {
        Canvas band = c.view(y0, y1);
        t_record_hits = y0 == 0;
        band.copy_rows(backdrop_);
        draw_fire(band, s.time, still);
        draw_blood(band, s.time, still);
        draw_fog(band, s.time, still);
        draw_embers(band, s.time, still);
        draw_header(band, s, enter);
        draw_xmb(band, m, s, enter);
        draw_footer(band, m, s, enter);
        t_record_hits = false;
    });
    if (m.panel() != Model::Panel::none) last_was_options_ = m.panel() == Model::Panel::options;

    // Only what is on screen can be pointed at.
    std::vector<Hit> shown;
    for (Hit hit : hits_) {
        const float x0 = std::max(0.f, hit.area.x), y0 = std::max(0.f, hit.area.y);
        const float x1 = std::min(float(w), hit.area.x + hit.area.w), y1 = std::min(float(h), hit.area.y + hit.area.h);
        if (x1 - x0 < 1 || y1 - y0 < 1) continue;
        hit.area = {x0, y0, x1 - x0, y1 - y0};
        shown.push_back(hit);
    }
    hits_.swap(shown);
}

}  // namespace nativetm::launcher
