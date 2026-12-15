#include "scene.h"

#include "chrome.h"


#include <cmath>
#include <cstdint>
#include <cstring>

namespace nativetm::launcher {

namespace {

constexpr float kPi = 3.14159265358979f;

// The palette: smoke, steel and fire.
const Color kInk = rgb(255, 247, 238);       // main text
const Color kWarm = rgb(246, 220, 196);      // details
const Color kMuted = rgb(196, 170, 152);     // hints
const Color kAccent = rgb(255, 112, 36);     // selection, focus
const Color kEmber = rgb(255, 150, 60);
const Color kHot = rgb(255, 222, 160);
const Color kBlood = rgb(176, 32, 10);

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

// Whether a shape centred at y could touch the canvas's clip rows.
bool cy_visible(const Canvas& c, float y, float size) {
    return y + size >= float(c.clip_y0()) && y - size <= float(c.clip_y1());
}

// A damped spring: 0 at rest, swinging either side for a moment after age 0.
float punch(float age) {
    if (age < 0 || age > 0.9f) return 0;
    return std::exp(-age * 7.f) * std::sin(age * 26.f);
}

// Fire colour for a heat from 0 (dark red) to 1 (white-hot).
Color fire(float heat) {
    heat = clamp01(heat);
    if (heat < 0.45f) return mix(kBlood, rgb(255, 96, 22), heat / 0.45f);
    if (heat < 0.8f) return mix(rgb(255, 96, 22), rgb(255, 176, 70), (heat - 0.45f) / 0.35f);
    return mix(rgb(255, 176, 70), kHot, (heat - 0.8f) / 0.2f);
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
    const Color top = rgb(12, 10, 10), upper = rgb(22, 14, 13), low = rgb(56, 20, 11), floor_ = rgb(98, 30, 9);
    for (int y = 0; y < h; ++y) {
        float* p = backdrop_.row(y);
        const float v = float(y) / H;
        Color base = v < 0.42f   ? mix(top, upper, v / 0.42f)
                     : v < 0.8f ? mix(upper, low, smoothstep(0.42f, 0.8f, v))
                                : mix(low, floor_, (v - 0.8f) / 0.2f);
        for (int x = 0; x < w; ++x, p += 3) {
            const float fx = float(x) + 0.5f, fy = float(y) + 0.5f;
            Color col = base;
            // Fire light from below the horizon, warmest a little right of centre.
            const float ex = (fx - W * 0.62f) / (W * 0.75f), ey = (fy - H * 1.1f) / (H * 0.55f);
            const float heat = std::exp(-(ex * ex + ey * ey));
            col.r += 0.42f * heat;
            col.g += 0.13f * heat;
            col.b += 0.02f * heat;
            // Smoke: lighter billows lit from below, dark gaps above.
            const float s = sample(smoke, fx, fy);
            const float billow = smoothstep(0.48f, 0.82f, s);
            const Color lit = mix(rgb(70, 58, 54), rgb(130, 72, 46), clamp01(v * 1.2f));
            col = mix(col, lit, billow * (0.10f + 0.16f * v));
            col = scale(col, 1.f - 0.30f * smoothstep(0.55f, 0.15f, s) * (1.f - v));
            // Thin streaks of haze, like heat over asphalt.
            const float hz = sample(haze, fx, fy);
            col = mix(col, rgb(160, 84, 52), smoothstep(0.62f, 0.9f, hz) * 0.06f * v);
            // Brushed-metal grain, very faint.
            const float grain = hash01(uint32_t(x / 3) * 2654435761u ^ uint32_t(y) * 40503u) - 0.5f;
            col = scale(col, 1.f + grain * 0.035f);
            // Vignette.
            const float vx = (fx / W - 0.5f) * 1.9f, vy = (fy / H - 0.45f) * 1.7f;
            const float vig = clamp01(1.f - 0.42f * std::pow(vx * vx + vy * vy, 1.3f));
            col = scale(col, vig);
            p[0] = col.r;
            p[1] = col.g;
            p[2] = col.b;
        }
    }
    // The radar's glass, rings and bezel do not move, so they live here too.
    const float R = radar_r_, cx = radar_x_, cy = radar_y_;
    backdrop_.shade(
        {cx - R, cy - R, 2 * R, 2 * R}, [&](float x, float y) { return sd_circle(x, y, cx, cy, R); },
        [&](float x, float y, float& a) {
            const float d = std::hypot(x - cx, y - cy) / R;
            a *= 0.42f + 0.25f * d * d;
            return mix(rgb(10, 7, 7), rgb(34, 16, 11), d);
        });
    const Color ring = rgb(255, 128, 60);
    for (int i = 1; i <= 3; ++i) stroke_circle(backdrop_, cx, cy, R * float(i) * 0.25f, 1.1f * u_, ring, 0.16f);
    line(backdrop_, cx - R, cy, cx + R, cy, 1.f * u_, ring, 0.12f);
    line(backdrop_, cx, cy - R, cx, cy + R, 1.f * u_, ring, 0.12f);
    for (int i = 0; i < 60; ++i) {
        const float a = float(i) * kPi / 30.f, long_tick = (i % 5 == 0) ? 1.f : 0.f;
        const float r0 = R - (9.f + 7.f * long_tick) * u_, r1 = R - 5.f * u_;
        line(backdrop_, cx + std::cos(a) * r0, cy + std::sin(a) * r0, cx + std::cos(a) * r1, cy + std::sin(a) * r1,
             (1.f + 0.4f * long_tick) * u_, rgb(255, 190, 150), 0.18f + 0.16f * long_tick);
    }
    stroke_circle(backdrop_, cx, cy, R - 1.5f * u_, 5.f * u_, rgb(32, 26, 25), 0.85f);
    stroke_circle(backdrop_, cx, cy, R - 4.f * u_, 1.1f * u_, rgb(210, 190, 180), 0.32f);
    stroke_circle(backdrop_, cx, cy, R + 0.8f * u_, 1.2f * u_, rgb(255, 150, 90), 0.28f);
    stroke_arc(backdrop_, cx, cy, R - 1.5f * u_, 2.2f * u_, -kPi * 0.92f, -kPi * 0.62f, rgb(255, 236, 220), 0.55f);
    glow(backdrop_, cx + std::cos(-kPi * 0.77f) * R, cy + std::sin(-kPi * 0.77f) * R, 26.f * u_, rgb(255, 200, 160),
         0.25f);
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
            c.put(x, y, rgb(255, 104, 40), inside * (0.035f + 0.05f * mid) * edge, Blend::screen);
        }
    }
    for (int i = 0; i < 4; ++i) {
        const Ribbon& r = ribbons[i];
        for (int x = cx0; x < cx1; ++x) {
            const float fx = float(x) + 0.5f;
            const float cy = centre(r, i, fx);
            const float k3 = 2 * kPi / (W * 0.33f);
            const float th = std::max(0.7f * u_, 0.8f * H * r.thick * (0.75f + 0.25f * std::sin(k3 * fx + tt * 0.5f + float(i))));
            const float edge = smoothstep(0.f, 0.22f, fx / W) * smoothstep(1.f, 0.78f, fx / W);
            const float pulse = 0.85f + 0.15f * std::sin(fx / W * 9.f - tt * 1.3f + float(i) * 2.f);
            const float reach = th * 3.2f + 1.5f;
            const int y0 = std::max(c.clip_y0(), int(cy - reach)), y1 = std::min(c.clip_y1() - 1, int(cy + reach));
            if (y0 > y1) continue;
            for (int y = y0; y <= y1; ++y) {
                const float d = (float(y) + 0.5f - cy) / th;
                const float v = gauss(d * d);
                if (v < 0.004f) continue;
                c.put(x, y, fire(r.heat * (0.55f + 0.45f * v) + 0.25f * v * v), v * r.strength * 0.7f * edge * pulse,
                      Blend::screen);
            }
        }
    }
}

void Scene::draw_radar_sweep(Canvas& c, double t, bool still) {
    const float R = radar_r_ - 6.f * u_, cx = radar_x_, cy = radar_y_;
    const float sweep = still ? -kPi * 0.75f : std::fmod(float(t) * 0.75f, 2 * kPi);
    const float trail = kPi * 0.42f;
    // Only the wedge the trail covers needs shading.
    float bx0 = cx, by0 = cy, bx1 = cx, by1 = cy;
    for (int i = 0; i <= 12; ++i) {
        const float a = sweep - trail * float(i) / 12.f;
        const float px = cx + std::cos(a) * R, py = cy + std::sin(a) * R;
        bx0 = std::min(bx0, px);
        by0 = std::min(by0, py);
        bx1 = std::max(bx1, px);
        by1 = std::max(by1, py);
    }
    const float pad = R * 0.03f + 2.f;  // the arc bulges a little between samples
    c.shade(
        {bx0 - pad, by0 - pad, bx1 - bx0 + 2 * pad, by1 - by0 + 2 * pad},
        [&](float x, float y) { return sd_circle(x, y, cx, cy, R); },
        [&](float x, float y, float& a) {
            float ang = sweep - std::atan2(y - cy, x - cx);
            ang = std::fmod(ang + 4 * kPi, 2 * kPi);
            if (ang > trail) {
                a = 0;
                return kAccent;
            }
            const float f = 1.f - ang / trail;
            const float r = std::hypot(x - cx, y - cy) / R;
            a *= f * f * f * (0.22f + 0.1f * r);
            return kAccent;
        },
        Blend::screen);
    const float ex = cx + std::cos(sweep) * R, ey = cy + std::sin(sweep) * R;
    glow_line(c, cx, cy, ex, ey, 7.f * u_, rgb(255, 140, 60), 0.35f);
    line(c, cx, cy, ex, ey, 1.4f * u_, rgb(255, 214, 170), 0.85f, Blend::screen);
    // Targets light up as the sweep passes and fade until it comes round again.
    for (int i = 0; i < 6; ++i) {
        const float drift = still ? 0.f : float(t) * (0.02f + 0.013f * float(i));
        const float a = hash01(uint32_t(i) * 977u) * 2 * kPi + drift;
        const float r = (0.28f + 0.6f * hash01(uint32_t(i) * 131u + 7u)) * R;
        const float bx = cx + std::cos(a) * r, by = cy + std::sin(a) * r;
        float since = std::fmod(sweep - a + 8 * kPi, 2 * kPi);
        const float lit = still ? 0.6f : std::exp(-since * 1.1f);
        if (by > float(c.height()) + 10 || bx > float(c.width()) + 10) continue;
        glow(c, bx, by, 14.f * u_, rgb(255, 80, 30), 0.55f * lit);
        fill_circle(c, bx, by, 2.6f * u_, rgb(255, 150, 90), 0.25f + 0.75f * lit, Blend::screen);
    }
}

void Scene::draw_embers(Canvas& c, double t, bool still) {
    const float W = float(c.width()), H = float(c.height());
    const int count = still ? 26 : 70;
    for (int i = 0; i < count; ++i) {
        const float period = 7.f + 9.f * hash01(uint32_t(i) * 31u + 3u);
        const float phase = hash01(uint32_t(i) * 17u + 11u);
        const float p = still ? phase : std::fmod(float(t) / period + phase, 1.f);
        const float x0 = hash01(uint32_t(i) * 7u + 1u) * W;
        const float sway = std::sin(float(t) * (0.6f + hash01(uint32_t(i)) * 0.8f) + float(i)) * 22.f * u_;
        const float x = x0 + (still ? 0.f : sway) + p * 60.f * u_ * (hash01(uint32_t(i) * 5u) - 0.35f);
        const float y = H * (1.03f - p * (0.55f + 0.4f * hash01(uint32_t(i) * 13u)));
        const float size = (0.9f + 1.8f * hash01(uint32_t(i) * 19u + 5u)) * u_ * (1.f - p * 0.5f);
        const float flicker = still ? 0.8f : 0.65f + 0.35f * std::sin(float(t) * (7.f + float(i % 5)) + float(i));
        const float life = std::sin(p * kPi);
        const float a = life * flicker;
        if (a < 0.02f) continue;
        const Color col = fire(0.6f + 0.4f * hash01(uint32_t(i) * 23u));
        glow(c, x, y, size * 6.f, col, 0.30f * a);
        fill_circle(c, x, y, size, mix(col, kHot, 0.5f), 0.9f * a, Blend::screen);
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
            const Color col = mix(rgb(255, 150, 80), rgb(150, 50, 18), v);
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
            return mix(rgb(255, 226, 196), kAccent, v);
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
            return rgb(255, 246, 236);
        },
        Blend::screen);
    // The marker on the left edge.
    const float edge = std::max(2.f, 3.f * u_), inset = std::min(r.h * 0.28f, 10.f * u_);
    const Rect bar{r.x + 6.f * u_, r.y + inset, edge, r.h - 2 * inset};
    if (bar.h > 2) {
        glow(c, bar.x + edge * 0.5f, r.y + r.h * 0.5f, std::max(bar.h * 0.6f, 12.f * u_), kAccent, 0.35f * strength);
        fill_round_rect(c, bar, edge * 0.5f, mix(kHot, kAccent, 0.35f), strength);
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
                        return rgb(255, 246, 236);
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
            return mix(rgb(70, 52, 46), rgb(26, 18, 16), v);
        });
    stroke_round_rect(c, cap, r, std::max(1.f, 0.9f * u), rgb(255, 214, 190), 0.38f * alpha);
    // Hairline of light at the top.
    line(c, cap.x + r, cap.y + 1.2f * u, cap.x + cap.w - r, cap.y + 1.2f * u, std::max(0.8f, 0.8f * u),
         rgb(255, 240, 230), 0.35f * alpha, Blend::screen);
}

// A game's tile: a riveted gunmetal plate with its number in fire.
void Scene::draw_badge(Canvas& c, const GameSlot& g, float cx, float cy, float size, float alpha, float ignite) {
    if (alpha <= 0.01f) return;
    const Rect plate{cx - size * 0.5f, cy - size * 0.5f, size, size};
    const float radius = size * 0.14f;
    // Shadow.
    c.shade(
        {plate.x - 8 * u_, plate.y - 4 * u_, plate.w + 16 * u_, plate.h + 18 * u_},
        [&](float x, float y) {
            return sd_round_rect(x, y, {plate.x, plate.y + 5 * u_, plate.w, plate.h}, radius) - 8 * u_;
        },
        [&](float x, float y, float& a) {
            const float d = sd_round_rect(x, y, {plate.x, plate.y + 5 * u_, plate.w, plate.h}, radius);
            const float f = clamp01(1.f - (d + 8 * u_) / (16 * u_));
            a *= f * f * 0.55f * alpha;
            return rgb(0, 0, 0);
        });
    const bool ready = g.disc_found;
    c.shade(
        plate, [&](float x, float y) { return sd_round_rect(x, y, plate, radius); },
        [&](float x, float y, float& a) {
            const float v = (y - plate.y) / plate.h;
            Color col = mix(rgb(104, 100, 102), rgb(30, 28, 30), v);
            const float streak = hash01(uint32_t(int(y)) * 2246822519u ^ uint32_t(int(x / (size * 0.25f)))) - 0.5f;
            col = scale(col, 1.f + streak * 0.10f);
            // A diagonal sheen across the metal.
            const float diag = ((x - plate.x) - (y - plate.y) * 0.6f) / plate.w;
            col = mix(col, rgb(170, 166, 170), 0.18f * std::exp(-(diag - 0.25f) * (diag - 0.25f) * 18.f));
            a *= alpha;
            return col;
        });
    // Bevel: bright on top, dark at the bottom.
    c.shade(
        plate, [&](float x, float y) { return std::fabs(sd_round_rect(x, y, plate, radius) + 1.2f * u_) - 0.8f * u_; },
        [&](float, float y, float& a) {
            const float v = (y - plate.y) / plate.h;
            a *= alpha * (0.55f * (1.f - v) + 0.15f);
            return v < 0.5f ? rgb(230, 226, 228) : rgb(10, 8, 8);
        });
    stroke_round_rect(c, plate, radius, 1.f * u_, rgb(8, 6, 6), 0.7f * alpha);
    // Hazard stripes along the bottom.
    const float band_h = size * 0.12f, band_y = plate.y + plate.h - band_h - size * 0.08f;
    const Rect band{plate.x + size * 0.12f, band_y, plate.w - size * 0.24f, band_h};
    c.shade(
        band, [&](float x, float y) { return sd_round_rect(x, y, band, band_h * 0.2f); },
        [&](float x, float y, float& a) {
            const float k = std::fmod((x - band.x) + (y - band.y) + 1000.f, band_h * 1.4f) / (band_h * 1.4f);
            const float stripe = smoothstep(0.46f, 0.54f, k) - smoothstep(0.96f, 1.f, k);
            a *= alpha * (ready ? 0.9f : 0.45f);
            return mix(rgb(24, 18, 14), ready ? rgb(255, 170, 40) : rgb(130, 120, 112), stripe);
        });
    // Rivets.
    const float inset = size * 0.11f;
    const float rx[2] = {plate.x + inset, plate.x + plate.w - inset}, ry[2] = {plate.y + inset, band_y - size * 0.06f};
    for (float x : rx)
        for (float y : ry) {
            fill_circle(c, x, y + 0.6f * u_, size * 0.032f, rgb(8, 6, 6), 0.7f * alpha);
            fill_circle(c, x, y, size * 0.03f, rgb(150, 146, 148), alpha);
            fill_circle(c, x - size * 0.008f, y - size * 0.01f, size * 0.012f, rgb(240, 236, 236), 0.8f * alpha);
        }
    // The number, in chrome; it flares white hot when the game is picked.
    const std::string badge = g.badge;
    const float px = size * (badge.size() <= 1 ? 0.60f : badge.size() == 2 ? 0.44f : 0.38f);
    const Font& f = fonts_.display;
    const float tw = f.width(badge, px);
    const float baseline = plate.y + size * 0.40f + f.ascent(px) * 0.5f;
    if (ready) {
        chrome_text(c, f, badge, px, cx - tw * 0.5f, baseline, 0, ignite > 0 ? 1.2f - ignite * 1.4f : -1,
                    ignite * 0.9f, 0.35f + 0.6f * ignite, alpha);
    } else {
        const float top = baseline - f.ascent(px), bottom = baseline;
        f.draw(c, badge, px, cx - tw * 0.5f + 1.2f * u_, baseline + 1.6f * u_, rgb(0, 0, 0), 0.6f * alpha);
        f.draw(c, badge, px, cx - tw * 0.5f, baseline, kInk, alpha, 0, Blend::over, [&](float, float y) {
            const float v = clamp01((y - top) / std::max(1.f, bottom - top));
            return mix(rgb(200, 196, 196), rgb(120, 114, 114), v);
        });
    }
}

// ---------------------------------------------------------------------------
// Header: brand on the left, clock on the right.

void Scene::draw_header(Canvas& c, const SceneState& s, float enter) {
    const float W = float(c.width());
    // The brand lands from above, white hot, and cools to chrome.
    const float age = still_ ? 10.f : float(s.time);
    const float land = clamp01(age / 0.34f);
    const float scale_by = 1.f + 0.55f * (1.f - land) * (1.f - land) * (1.f - land) + 0.04f * punch(age - 0.34f);
    const float px = 32 * u_ * scale_by;
    const Font& d = fonts_.display;
    const float track = 1.2f * u_;
    const float w0 = d.width("NATIVETM", 32 * u_, track);
    const float cx = 46 * u_ + w0 * 0.5f, cy = 44 * u_;
    const float w = d.width("NATIVETM", px, track * scale_by);
    const float base = cy + px * 0.36f;
    const float heat = clamp01(1.f - (age - 0.3f) / 0.9f);
    float glint = -1;
    const float cycle = std::fmod(std::max(0.f, age - 1.2f), 7.f);
    if (age > 1.2f && cycle < 1.1f) glint = cycle / 1.1f * 1.5f - 0.25f;
    chrome_text(c, d, "NATIVETM", px, cx - w * 0.5f, base, track * scale_by, glint, heat, 0.55f + 0.6f * heat,
                clamp01(age / 0.12f));
    if (!still_) draw_sparks(c, cx, base + 2 * u_, age - 0.34f, 91u, 30, -kPi * 0.5f, kPi * 1.7f, 560.f);
    fonts_.ui.draw(c, "TWISTED METAL  \xC2\xB7  RECOMPILED", 9.5f * u_, 48 * u_, 44 * u_ + 32 * u_ * 0.36f + 19 * u_,
                   kEmber, 0.85f * enter, 2.2f * u_);

    const float right = W - 48 * u_;
    const Font& ui = fonts_.ui;
    const float cpx = 22 * u_;
    const float cw = ui.width(s.clock, cpx);
    ui.draw(c, s.clock, cpx, right - cw + 1.2f * u_, 54 * u_ + 1.6f * u_, rgb(0, 0, 0), 0.5f * enter);
    ui.draw(c, s.clock, cpx, right - cw, 54 * u_, kInk, 0.95f * enter);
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

void Scene::chrome_text(Canvas& c, const Font& f, const std::string& text, float px, float x, float y,
                        float tracking, float glint, float heat, float glow, float alpha) {
    if (alpha <= 0.01f || text.empty()) return;
    const float outline = std::max(1.f, px * 0.055f);
    const Mask m = text_mask(f, text, px, x, y, tracking, int(std::ceil(outline * 2 + 4 * u_)));
    ChromeStyle st;
    st.top = y - px * 0.70f;
    st.bottom = y + px * 0.06f;
    st.outline = outline;
    st.shadow = std::max(1.f, px * 0.07f);
    st.bevel = std::max(1.f, px * 0.035f);
    st.glint = glint;
    st.heat = heat;
    st.glow = glow;
    st.alpha = alpha;
    draw_chrome(c, m, st);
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

// A wall of flame along the bottom of the screen, like the menus of old.
void Scene::draw_flames(Canvas& c, double t, bool still) {
    // Tiling fire noise, made once.
    static constexpr int N = 128;
    static const std::vector<float> noise = [] {
        std::vector<float> n(size_t(N) * N);
        for (int y = 0; y < N; ++y)
            for (int x = 0; x < N; ++x)
                n[size_t(y) * N + size_t(x)] = fbm(float(x) / 16.f, float(y) / 16.f, N / 16, 4242u);
        return n;
    }();
    auto sample = [&](float x, float y) {
        // N is a power of two, so wrapping is a mask.
        const float fx = std::floor(x), fy = std::floor(y);
        const int x0 = int(int64_t(fx) & (N - 1)), y0 = int(int64_t(fy) & (N - 1));
        const int x1 = (x0 + 1) & (N - 1), y1 = (y0 + 1) & (N - 1);
        const float tx = x - fx, ty = y - fy;
        const float* r0 = &noise[size_t(y0) * N];
        const float* r1 = &noise[size_t(y1) * N];
        const float top = r0[x0] + (r0[x1] - r0[x0]) * tx;
        const float bot = r1[x0] + (r1[x1] - r1[x0]) * tx;
        return top + (bot - top) * ty;
    };
    const float W = float(c.width()), H = float(c.height());
    const float tt = still ? 3.f : float(t);
    const float fh = H * 0.30f;
    const float cell = 2.6f * u_;  // screen pixels per noise texel
    const int y0 = std::max(c.clip_y0(), int(H - fh)), y1 = c.clip_y1();
    if (y0 >= y1) return;
    std::vector<float> reach(size_t(c.width()));
    for (int x = std::max(0, (c.clip_x0() & ~1)); x < c.width() && x < c.clip_x1() + 3; ++x) {
        const float fx = float(x) + 0.5f;
        // Taller tongues in places, low embers in others; rising at the sides.
        const float roll = sample(fx / (cell * 9.f) + tt * 0.9f, 37.f + tt * 0.35f);
        const float side = 0.35f + 0.65f * std::pow(std::fabs(fx / W * 2.f - 1.f), 1.6f);
        reach[size_t(x)] = (0.25f + 0.75f * roll) * (0.45f + 0.55f * side);
    }
    // The flames are soft, so their heat is worked out on a grid of every
    // other pixel and row (fixed to the screen, so bands agree) and blended
    // between; that is a quarter of the work.
    const int cx0 = c.clip_x0(), cx1 = c.clip_x1();
    const int gx0 = cx0 & ~1, gn = (cx1 - gx0) / 2 + 2;
    auto heat_at = [&](float fx, float fy) {
        const float h = (H - fy) / fh;
        const int xi = std::clamp(int(fx), 0, c.width() - 1);
        const float sway = (sample(fx / (cell * 6.f), fy / (cell * 6.f) + tt * 4.f) - 0.5f) * 10.f;
        const float n1 = sample(fx / cell + sway, fy / (cell * 2.8f) + tt * 11.f);
        const float n2 = sample(fx / (cell * 0.45f) + 51.f + sway * 2.f, fy / (cell * 1.1f) + tt * 26.f);
        const float n = n1 * 0.7f + n2 * 0.3f;
        const float lift = std::max(0.f, h) / std::max(0.05f, reach[size_t(xi)]);
        return (n - 0.22f) * 1.9f - lift * lift * 1.1f - lift * 0.25f;
    };
    std::vector<float> rowA(static_cast<size_t>(gn)), rowB(static_cast<size_t>(gn));
    auto fill_row = [&](std::vector<float>& row, int gy) {
        for (int i = 0; i < gn; ++i) row[size_t(i)] = heat_at(float(gx0 + 2 * i) + 0.5f, float(gy) + 0.5f);
    };
    int have = -1000;
    for (int y = y0; y < y1; ++y) {
        const int ga = y & ~1;
        if (ga != have) {
            if (ga == have + 2) {
                rowA.swap(rowB);
            } else {
                fill_row(rowA, ga);
            }
            fill_row(rowB, ga + 2);
            have = ga;
        }
        const float fyv = float(y - ga) * 0.5f;
        const float fy = float(y) + 0.5f;
        const float h = (H - fy) / fh;
        const float bed = std::max(0.f, 0.32f - h * 0.9f);
        for (int x = cx0; x < cx1; ++x) {
            const int i = (x - gx0) >> 1;
            const float fxv = float((x - gx0) & 1) * 0.5f;
            const float top = rowA[size_t(i)] + (rowA[size_t(i) + 1] - rowA[size_t(i)]) * fxv;
            const float bot = rowB[size_t(i)] + (rowB[size_t(i) + 1] - rowB[size_t(i)]) * fxv;
            const float heat = top + (bot - top) * fyv;
            if (heat <= 0.f) {
                if (bed > 0.f) c.put(x, y, kBlood, bed * 0.8f, Blend::screen);
                continue;
            }
            const float a = smoothstep(0.f, 0.22f, heat);
            c.put(x, y, fire(std::min(0.92f, heat * 0.95f + 0.08f)), std::max(bed, a * 0.78f), Blend::screen);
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
        // The focused category is a chrome emblem; the rest stay flat and
        // cross-fade into it as they come into focus.
        const float flat = 1.f - smoothstep(0.35f, 0.9f, focus);
        if (flat > 0.01f) draw_icon(c, cats[size_t(i)].icon, cx, rowY, sz, rgb(236, 220, 210), alpha * flat);
        if (flat < 0.99f && cy_visible(c, rowY, sz)) {
            const int pad = int(std::ceil(8 * u_));
            const Mask mk = icon_mask(cats[size_t(i)].icon, cx, rowY, sz, pad);
            ChromeStyle st;
            st.top = rowY - sz * 0.5f;
            st.bottom = rowY + sz * 0.5f;
            st.outline = std::max(1.2f, 2.0f * u_);
            st.shadow = std::max(1.f, 2.4f * u_);
            st.bevel = std::max(1.f, 1.3f * u_);
            st.heat = current ? clamp01(1.f - age / 0.45f) * 0.8f : 0.f;
            st.glint = current && age < 0.9f ? age / 0.9f * 1.5f - 0.25f : -1.f;
            st.glow = 0.25f;
            st.alpha = alpha * (1.f - flat);
            draw_chrome(c, mk, st);
        }
        if (current && !still_) draw_sparks(c, cx, rowY, age, moves_ * 31u + 7u, 16, -kPi * 0.5f, kPi * 2.f, 380.f);
        if (focus > 0.02f) {
            const std::string name = upper(cats[size_t(i)].name);
            const float px = 12.5f * u_, tr = 1.8f * u_, tw = fonts_.ui.width(name, px, tr);
            const float ly = rowY + 42 * u_;
            fonts_.ui.draw(c, name, px, cx - tw * 0.5f + 1.f * u_, ly + 1.2f * u_, rgb(0, 0, 0), 0.7f * alpha * focus, tr);
            fonts_.ui.draw(c, name, px, cx - tw * 0.5f, ly, kInk, alpha * focus, tr, Blend::over, [&](float, float y) {
                const float v = clamp01((y - (ly - px * 0.72f)) / (px * 0.72f));
                return mix(rgb(255, 250, 240), rgb(255, 160, 70), v * v);
            });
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
        const float tile = game ? (32.f + 40.f * focus) * u_ : (32.f + 10.f * focus) * u_;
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
        if (game && focus > 0.15f) {
            const float tileAlpha = std::min(1.f, alpha * 1.25f) * clamp01((focus - 0.15f) / 0.5f);
            const bool current = j == m.item(shown);
            const float since = still_ ? 10.f : float(s.time - std::max(item_moved_, category_moved_));
            const float ignite = current ? clamp01(1.f - since / 0.6f) : 0.f;
            draw_badge(c, m.games()[size_t(it.arg)], colX, cy, tile, tileAlpha, ignite * ignite);
        }
        if (!game || focus < 0.65f) {
            const float iconAlpha = std::min(1.f, alpha * 1.25f) * (game ? clamp01((0.65f - focus) / 0.5f) : 1.f);
            const float iconSize = game ? 24.f * u_ : tile * (0.62f + 0.08f * focus);
            draw_icon(c, it.icon, colX, cy, iconSize, kInk, iconAlpha);
        }
        const float textX = colX + tile * 0.5f + 16 * u_;
        const float textW = std::max(0.f, rowRight - textX - 16 * u_);
        if (focus > 0.5f) {
            const float tpx = 27 * u_, dpx = 13.5f * u_, tr = 0.8f * u_;
            const std::string title = ellipsize(fonts_.title, upper(it.title), tpx, textW - tr * 24);
            const float block = fonts_.title.ascent(tpx) + 8 * u_ + fonts_.body.ascent(dpx);
            const float top = cy - block * 0.5f;
            const float tb = top + fonts_.title.ascent(tpx);
            const float a = std::min(1.f, alpha * (0.4f + 0.6f * focus));
            const bool current = j == m.item(shown);
            const float since = still_ ? 10.f : float(s.time - std::max(item_moved_, category_moved_));
            float glint = -1, heat = 0;
            if (current && since < 0.8f) {
                glint = since / 0.8f * 1.5f - 0.25f;
                heat = clamp01(1.f - since / 0.35f) * 0.7f;
            } else if (current && !still_) {
                const float cyc = std::fmod(since - 0.8f, 6.f);
                if (cyc < 1.2f) glint = cyc / 1.2f * 1.5f - 0.25f;
            }
            chrome_text(c, fonts_.title, title, tpx, textX, tb, tr, glint, heat, 0.25f + heat * 0.5f, a);
            if (current && !still_ && since < 1.f)
                draw_sparks(c, textX - 6 * u_, cy, since, moves_ * 131u + 3u, 12, 0.f, kPi * 0.9f, 340.f);
            const std::string detail = ellipsize(fonts_.body, it.detail, dpx, textW);
            fonts_.body.draw(c, detail, dpx, textX, tb + 8 * u_ + fonts_.body.ascent(dpx), kWarm, a * 0.88f * focus);
        } else {
            const float ipx = 16 * u_, tr = 0.9f * u_;
            const std::string title = ellipsize(fonts_.ui, upper(it.title), ipx, textW - tr * 20);
            const float base = cy + fonts_.ui.ascent(ipx) * 0.36f;
            fonts_.ui.draw(c, title, ipx, textX + 0.8f * u_, base + 1.2f * u_, rgb(0, 0, 0), 0.55f * alpha, tr);
            fonts_.ui.draw(c, title, ipx, textX, base, rgb(238, 226, 216), alpha, tr);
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
            return mix(kAccent, rgb(255, 230, 210), k);
        });
    // Header.
    const float tx = panel.x + pad;
    const float tpx = 20 * u_;
    const std::string head = ellipsize(fonts_.title, upper(title), tpx, pw - 2 * pad);
    chrome_text(c, fonts_.title, head, tpx, tx, panel.y + 20 * u_ + fonts_.title.ascent(tpx), 0.6f * u_, -1, 0, 0.12f, alpha);
    float y = panel.y + 52 * u_;
    for (const std::string& l : about_lines) {
        fonts_.body.draw(c, l, apx, tx, y + fonts_.body.ascent(apx) - 3 * u_, kWarm, alpha * 0.85f);
        y += aline;
    }
    line(c, tx, y + 4 * u_, panel.x + pw - pad, y + 4 * u_, 1.f * u_, rgb(255, 160, 110), 0.18f * alpha);
    y += 10 * u_;
    const float list_top = y, list_h = std::max(0.f, panel.y + panel.h - y - 8 * u_);
    // Long lists scroll to keep the choice in view, with a slim rail on the right.
    float scroll = 0;
    const float content = float(rows) * rowH;
    if (show_options && content > list_h + 0.5f) {
        scroll = std::clamp(m.panel_choice_at() * rowH - (list_h - rowH) * 0.5f, 0.f, content - list_h);
        const float rail_x = panel.x + pw - 8 * u_, rail_w = std::max(2.f, 3.f * u_);
        fill_round_rect(c, {rail_x, list_top, rail_w, list_h}, rail_w * 0.5f, rgb(255, 220, 200), 0.10f * alpha);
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
            const float ipx = 16 * u_;
            const float focus = std::max(0.f, 1.f - std::fabs(float(i) - m.panel_choice_at()));
            const std::string text = ellipsize(fonts_.ui, choices[size_t(i)], ipx, pw - 2 * pad - 30 * u_);
            fonts_.ui.draw(c, text, ipx, tx + 10 * u_, ry + rowH * 0.5f + fonts_.ui.ascent(ipx) * 0.36f, kInk,
                           alpha * (0.72f + 0.28f * focus));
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
                line(c, tx, ry + rowH, panel.x + pw - pad, ry + rowH, 1.f * u_, rgb(255, 200, 170), 0.06f * alpha);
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
    // A soft shadow along the bottom keeps the hints readable over the radar.
    const float band = 68 * u_;
    c.shade(
        {0, H - band, W, band}, [&](float, float y) { return (H - band) - y; },
        [&](float, float y, float& a) {
            const float k = clamp01((y - (H - band)) / band);
            a *= 0.42f * k * k * (3 - 2 * k) * enter;
            return rgb(8, 5, 5);
        });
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
                    return mix(rgb(70, 52, 46), rgb(26, 18, 16), v);
                });
            stroke_circle(c, bx, cy, r, std::max(1.f, 0.9f * u_), rgb(255, 214, 190), 0.4f * enter);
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
        stroke_circle(c, dot_x, cy, 6 * u_, 1.8f * u_, rgb(255, 200, 150), 0.18f * enter);
        stroke_arc(c, dot_x, cy, 6 * u_, 1.8f * u_, a0, a0 + kPi * 1.1f, kEmber, enter);
    } else {
        const Color dot = s.error ? rgb(255, 92, 72) : rgb(255, 176, 70);
        glow(c, dot_x, cy, 12 * u_, dot, 0.35f * enter);
        fill_circle(c, dot_x, cy, 3.5f * u_, dot, enter);
    }
    const float maxw = std::max(0.f, x - 68 * u_ - 24 * u_);
    body.draw(c, ellipsize(body, s.status, hpx, maxw), hpx, 66 * u_, base, s.error ? rgb(255, 160, 140) : kWarm,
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
    radar_r_ = float(h) * 0.38f;
    radar_x_ = float(w) - float(h) * 0.16f;
    radar_y_ = float(h) * 0.95f;
    if (w != bw_ || h != bh_) build_backdrop(w, h);
    c.reset_clip();
    const bool still = m.reduce_motion();
    still_ = still;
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
        draw_radar_sweep(band, s.time, still);
        draw_fire(band, s.time, still);
        draw_flames(band, s.time, still);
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
