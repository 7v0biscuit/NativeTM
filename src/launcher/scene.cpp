#include "scene.h"

#include <cstdio>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "scene_parts.h"

namespace nativetm::launcher {

namespace {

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

// The room's colour through the day, like the XMB's own: a deep crimson late
// at night, rose with a touch of violet at dawn, a brighter red through the
// day leaning orange in the afternoon, amber-red towards evening. The light
// keeps its red; each hour pulls it a little towards its own hue.
struct DayLight {
    Color hue;
    float amount, bright;
};
DayLight day_light(float hour) {
    if (hour < 0) return {rgb(255, 255, 255), 0.f, 1.f};
    struct Key { float h; DayLight l; };
    static const Key keys[] = {
        {0.f, {rgb(150, 14, 70), 0.30f, 0.82f}},   {4.5f, {rgb(150, 14, 70), 0.30f, 0.80f}},
        {7.f, {rgb(230, 60, 170), 0.42f, 1.00f}},  {11.f, {rgb(255, 54, 44), 0.22f, 1.08f}},
        {15.f, {rgb(255, 92, 40), 0.36f, 1.12f}},  {18.5f, {rgb(255, 120, 30), 0.40f, 1.06f}},
        {21.f, {rgb(200, 20, 50), 0.22f, 0.94f}},  {24.f, {rgb(150, 14, 70), 0.30f, 0.82f}},
    };
    hour = std::fmod(hour, 24.f);
    for (size_t i = 0; i + 1 < sizeof keys / sizeof keys[0]; ++i) {
        const Key& a = keys[i];
        const Key& b = keys[i + 1];
        if (hour > b.h) continue;
        const float k = smoothstep(a.h, b.h, hour);
        return {mix(a.l.hue, b.l.hue, k), a.l.amount + (b.l.amount - a.l.amount) * k,
                a.l.bright + (b.l.bright - a.l.bright) * k};
    }
    return keys[0].l;
}

// A colour of the room's light, turned towards the hour's hue.
Color daylit(Color c, const DayLight& d) {
    const float peak = std::max(c.r, std::max(c.g, c.b));
    return scale(mix(c, scale(d.hue, peak / std::max(d.hue.r, std::max(d.hue.g, d.hue.b))), d.amount), d.bright);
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


// ---------------------------------------------------------------------------
// The sky: built once per window size.

namespace {
// The room's light, like a failing tube: steady most of the time, with a
// quick stutter now and then.
float room_light(double t, bool still) {
    if (still) return 1.f;
    // About every ten seconds the light may stutter, though not on a beat:
    // each stretch of time picks whether it does, when, and for how long.
    const double span = 9.5;
    const double n = std::floor(t / span);
    const float cyc = float(t - n * span);
    const uint32_t h = uint32_t(int64_t(n)) * 2654435761u + 77u;
    float k = 1.f;
    if (hash01(h) > 0.3f) {
        const float start = 2.f + 6.f * hash01(h + 1u), len = 0.3f + 0.4f * hash01(h + 2u);
        if (cyc > start && cyc < start + len) {
            const float q = (cyc - start) / len;
            const float stutter = std::sin(q * (24.f + 14.f * hash01(h + 3u))) * std::sin(q * 13.f);
            k = 0.72f + 0.28f * std::fabs(stutter) + 0.28f * q * q;
        }
    }
    return std::min(1.f, k) * (0.97f + 0.03f * std::sin(float(t) * 1.7f));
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
            p[0] = col.r;
            p[1] = col.g;
            p[2] = col.b;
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
    // The ribbons keep their own slow roll and don't react to moves.
    const int cx0 = c.clip_x0(), cx1 = c.clip_x1();
    auto centre = [&](const Ribbon& r, int i, float x) {
        const float k1 = 2 * kPi / (W * r.len1), k2 = 2 * kPi / (W * r.len2);
        return H * r.base + H * r.amp1 * std::sin(k1 * x + tt * r.speed1 + float(i) * 1.7f) +
               H * r.amp2 * std::sin(k2 * x + tt * r.speed2 + float(i) * 0.9f) - H * 0.04f * (x / W);
    };
    const Color sheet = daylit(rgb(200, 24, 36), DayLight{day_.hue, day_.amount, day_.bright});
    // Lower while the menu rests.
    const float lit = room_light(t, still) * (1.f - 0.3f * rest_);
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
            c.put(x, y, sheet, inside * (0.03f + 0.04f * mid) * edge * lit,
                  Blend::screen);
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
                const float heat = clamp01(r.heat * (0.55f + 0.45f * v) + 0.25f * v * v);
                c.put(x, y, fire_lut_[size_t(heat * 63.f + 0.5f)],
                      v * r.strength * 0.7f * edge * pulse * lit, Blend::screen);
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
        // A move stirs the air: the ash is blown along, nearer flecks further.
        const float depth = 0.4f + 0.6f * hash01(uint32_t(i) * 29u + 2u);
        const float span = W + 40.f * u_;
        float x = x0 + (still ? 0.f : sway) + p * 80.f * u_ * (hash01(uint32_t(i) * 5u) - 0.5f) + wind_x_ * depth;
        x = std::fmod(x + 20.f * u_, span);
        if (x < 0) x += span;
        x -= 20.f * u_;
        const float y = H * (-0.03f + p * (0.7f + 0.3f * hash01(uint32_t(i) * 13u))) + wind_y_ * depth;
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
                        40.f * u_ * std::sin(tt * (0.05f + 0.08f * hash01(h + 2u)) + 6.28f * hash01(h + 3u)) +
                        0.3f * wind_x_ * hash01(h + 10u);
        const float y = -H * 0.12f + along * (0.92f - 0.4f * across) +
                        30.f * u_ * std::sin(tt * (0.04f + 0.07f * hash01(h + 5u)) + 6.28f * hash01(h + 6u)) +
                        0.3f * wind_y_ * hash01(h + 11u);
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

thread_local Color Scene::accent_ = rgb(196, 20, 30);

void Scene::draw_fog(Canvas& c, double t, bool still) {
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
    const float lit = room_light(t, still) * (1.f - 0.15f * rest_);
    const float slide0 = tt * 0.006f, slide1 = -tt * 0.011f;
    const Color cool = daylit(rgb(96, 80, 86), DayLight{day_.hue, day_.amount, day_.bright}), warm = daylit(rgb(150, 44, 52), DayLight{day_.hue, day_.amount, day_.bright});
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

float Scene::press_amount(bool in_panel) const {
    if (still_ || press_in_panel_ != in_panel) return 1.f;
    return clamp01(float(now_ - pressed_at_) / 0.42f);
}

void Scene::draw_selection(Canvas& c, Rect r, float strength, double t, bool still, float moved, float press) {
    if (strength <= 0.01f || r.w <= 2 || r.h <= 2) return;
    // A press squeezes the pane in and lets it spring back, a little brighter,
    // while an outline of light spreads out from it and fades.
    if (press < 1.f) {
        const float q = 1.f - press;
        const float squeeze = std::sin(kPi * std::min(1.f, press * 1.7f)) * q * 3.2f * u_;
        const Rect pane = r;
        r = {r.x + squeeze, r.y + squeeze * 0.5f, r.w - 2 * squeeze, r.h - squeeze};
        strength *= 1.f + 0.55f * q * q;
        const float grow = ease(press) * 16.f * u_;
        const float rad = std::min(pane.h * 0.5f, 10.f * u_) + grow;
        stroke_round_rect(c, {pane.x - grow, pane.y - grow, pane.w + 2 * grow, pane.h + 2 * grow}, rad,
                          1.4f * u_, kHot, 0.7f * q * q * std::min(1.f, strength));
    }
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
                return accent_;
            }
            const float k = 1.f - d / spill;
            a *= k * k * 0.16f * fade(x) * strength;
            return accent_;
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
    c.shade_edge(
        r, radius + 3, [&](float x, float y) { return std::fabs(sd_round_rect(x, y, r, radius) + 0.5f) - 0.5f; },
        [&](float x, float y, float& a) {
            const float v = clamp01((y - r.y) / r.h);
            a *= strength * fade(x) * (0.62f - 0.40f * v);
            return mix(rgb(255, 214, 214), accent_, v);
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
        const float beat = still ? 0.f : breath(t, 0.24f, 11u);
        glow(c, bar.x + edge * 0.5f, r.y + r.h * 0.5f, std::max(bar.h * 0.6f, 12.f * u_) * (1.f + 0.25f * beat), accent_,
             (0.35f + 0.25f * beat) * strength);
        fill_round_rect(c, bar, edge * 0.5f, mix(mix(kHot, accent_, 0.35f), rgb(255, 170, 170), 0.35f * beat), strength);
    }
    // The drifting gleam.
    if (!still && strength > 0.5f) {
        // Right after a move a quick sweep crosses the row; then the slow drift.
        const bool quick = moved < 0.55f;
        const float cycle = quick ? moved / 0.55f * 1.4f : std::fmod(float(t) * 0.42f, 2.4f);
        if (cycle < 1.4f) {
            const float centre = r.x + r.w * (cycle / 1.4f) * 1.2f - r.w * 0.1f;
            const float half = std::max(46.f * u_, r.w * 0.09f);
            const float peak = (quick ? 0.34f : 0.22f) * strength * (1.f - cycle / 1.4f * 0.6f);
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
    // It spins up quickly when picked, then settles to a slow turn.
    const float picked = float(now_ - std::max(item_moved_, category_moved_));
    const float spin_up = picked >= 0.f ? 2.6f * (1.f - std::exp(-picked * 3.f)) : 0.f;
    const float spin = still_ ? 0.f : (float(std::fmod(now_ * 0.7, 2.0 * kPi)) + spin_up) * focus;
    const float breathe = still_ ? 1.f : 0.72f + 0.28f * breath(now_, 0.3f, uint32_t(g.badge[0]));
    if (focus > 0.05f && ready) glow(c, cx, cy, R * 1.7f, accent_, 0.16f * focus * breathe * alpha);
    if (g.disc.empty()) {
        // An empty slot: a dashed outline waiting for its disc, with a small
        // plus at its heart. Picked, the dashes walk slowly round.
        const float n = 12.f;
        const float turn = still_ ? 0.f : float(std::fmod(now_ * 0.35, 2.0 * kPi)) * focus;
        const Color dash = rgb(170, 160, 162);
        // One pass for the whole ring: the dashes are cut from it by angle,
        // with soft ends, which is much cheaper than drawing each dash.
        auto dashed = [&](float ox, float oy, Color col, float a0) {
            const float half = wline * 0.5f, e = R + half + 1.f;
            c.shade(
                {cx + ox - e, cy + oy - e, 2 * e, 2 * e},
                [&](float x, float y) { return std::fabs(sd_circle(x, y, cx + ox, cy + oy, R)) - half; },
                [&](float x, float y, float& a) {
                    const float ang = std::atan2(y - cy - oy, x - cx - ox) - turn;
                    float ph = ang * n / (2.f * kPi);
                    ph -= std::floor(ph);
                    // Half of each step is dash, half is gap; edges are about a pixel wide.
                    const float soft = n / (2.f * kPi * R);
                    const float on = clamp01((0.5f - ph) / soft + 0.5f) * clamp01(ph / soft + 0.5f);
                    a *= a0 * on;
                    return col;
                });
        };
        dashed(1.f * u_, 2.f * u_, rgb(0, 0, 0), 0.35f * alpha);
        dashed(0.f, 0.f, dash, 0.8f * alpha);
        const float pk = R * (0.22f + 0.06f * focus * breathe);
        line(c, cx - pk, cy, cx + pk, cy, wline, dash, (0.55f + 0.35f * focus) * alpha);
        line(c, cx, cy - pk, cx, cy + pk, wline, dash, (0.55f + 0.35f * focus) * alpha);
    } else {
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
    }
    // The game's mark on a small tag at the lower right.
    const std::string mark = g.badge;
    const Font& f = fonts_.ui;
    const float px = std::max(8.5f * u_, size * 0.24f);
    const float tw = f.width(mark, px);
    const float th = px * 1.25f, tagw = std::max(th, tw + px * 0.7f);
    const Rect tag{cx + R * 0.82f - tagw * 0.5f, cy + R * 0.62f - th * 0.5f, tagw, th};
    fill_round_rect(c, {tag.x, tag.y + 1.f * u_, tag.w, tag.h}, th * 0.5f, rgb(0, 0, 0), 0.4f * alpha);
    const Color tagc = ready ? mix(accent_, rgb(255, 90, 96), ignite)
                       : g.disc.empty() ? rgb(70, 64, 66)
                                        : scale(kAmber, 0.62f);
    fill_round_rect(c, tag, th * 0.5f, tagc, alpha);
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
    fonts_.ui.draw(c, "TWISTED METAL  \xC2\xB7  RECOMPILED", 10 * u_, 48 * u_, 44 * u_ + 32 * u_ * 0.36f + 19 * u_,
                   kWarm, 0.9f * enter, 1.7f * u_);

    const float right = W - 48 * u_;
    const Font& ui = fonts_.ui;
    const float cpx = 21 * u_;
    const float cw = ui.width(s.clock, cpx);
    // The colon between hours and minutes beats once a second, and when the
    // time changes, the digits that changed roll up: the old one rises out of
    // sight as the new one rises into place.
    auto glyphs = [](const std::string& str) {
        std::vector<std::string> g;
        for (size_t i = 0; i < str.size();) {
            const unsigned char b0 = static_cast<unsigned char>(str[i]);
            const size_t n = b0 >= 0xF0 ? 4 : b0 >= 0xE0 ? 3 : b0 >= 0xC0 ? 2 : 1;
            g.push_back(str.substr(i, n));
            i += n;
        }
        return g;
    };
    const std::vector<std::string> now_g = glyphs(s.clock), old_g = glyphs(old_clock_);
    const float roll = still_ ? 1.f : clamp01(float(s.time - clock_changed_) / 0.5f);
    const float rolled = ease(roll), rise = cpx * 0.95f;
    const float blink = still_ ? 1.f : 0.35f + 0.65f * (0.5f + 0.5f * std::cos(float(std::fmod(s.time, 1.0)) * 2.f * kPi));
    const float base_y = 54 * u_;
    const Rect line_box{right - cw - 6 * u_, base_y - cpx * 1.02f, cw + 12 * u_, cpx * 1.34f};
    for (int pass = 0; pass < 2; ++pass) {
        const float ox = pass == 0 ? 1.2f * u_ : 0.f, oy = pass == 0 ? 1.6f * u_ : 0.f;
        const Color col = pass == 0 ? rgb(0, 0, 0) : kInk;
        const float a = (pass == 0 ? 0.5f : 0.95f) * enter;
        std::string prefix;
        for (size_t i = 0; i < now_g.size(); ++i) {
            const std::string& g = now_g[i];
            const float x = right - cw + ui.width(prefix, cpx) + ox;
            prefix += g;
            const bool colon = g == ":";
            const Color gc = colon && pass == 1 ? mix(kInk, rgb(255, 110, 114), 1.f - blink) : col;
            const float ga = colon ? a * blink : a;
            const bool changed = roll < 1.f && (i >= old_g.size() || old_g[i] != g);
            if (!changed) {
                ui.draw(c, g, cpx, x, base_y + oy, gc, ga);
                continue;
            }
            c.set_clip(line_box);
            if (i < old_g.size()) ui.draw(c, old_g[i], cpx, x, base_y + oy - rolled * rise, gc, ga * (1.f - rolled));
            ui.draw(c, g, cpx, x, base_y + oy + (1.f - rolled) * rise, gc, ga * rolled);
            c.reset_clip();
        }
    }
    const float dpx = 14 * u_;
    const float dw = fonts_.body.width(s.date, dpx);
    fonts_.body.draw(c, s.date, dpx, right - dw, 75 * u_, kWarm, 0.8f * enter);
    // Controllers connected, as small pad marks before the date. One that
    // has just been plugged in pops into place with a ring; one pulled out
    // shrinks away. For a moment, a few words say which happened.
    float mx = right - dw - 14 * u_;
    const float since = still_ ? 10.f : float(s.time - pads_at_);
    const int shown = std::min(2, std::max(s.controllers, since < 0.5f ? old_pads_ : 0));
    for (int i = 0; i < shown; ++i) {
        float k = 1.f, a = 0.9f;
        if (since < 0.5f && i >= old_pads_ && i < s.controllers) k = ease_back(clamp01(since / 0.4f));
        if (i >= s.controllers) { k = 1.f - ease(clamp01(since / 0.5f)); a *= k; }
        const float px = mx - 9 * u_, py = 70.5f * u_;
        if (since < 1.f && i >= old_pads_ && i < s.controllers) {
            const float g = clamp01(since / 0.8f);
            stroke_circle(c, px, py, (10.f + 16.f * g) * u_, 1.4f * u_, accent_, (1.f - g) * 0.7f * enter);
            glow(c, px, py, 18.f * u_, accent_, (1.f - g) * 0.5f * enter);
        }
        if (k > 0.02f) draw_icon(c, Icon::gamepad, px, py, 18 * u_ * k, kEmber, a * enter);
        mx -= 24 * u_;
    }
    if (since < 3.f && old_pads_ != s.controllers) {
        const std::string note = s.controllers > old_pads_ ? "Pad connected" : "Pad disconnected";
        const float na = std::min(clamp01(since / 0.25f), clamp01((3.f - since) / 0.6f)) * enter;
        const float npx = 13 * u_;
        fonts_.body.draw(c, note, npx, mx - 4 * u_ - fonts_.body.width(note, npx) + (1.f - na) * 8.f * u_, 75 * u_, kWarm,
                         0.75f * na);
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
        return mix(mix(top, bottom, v), mix(rgb(255, 120, 120), accent_, v), clamp01(heat));
    });
}

void Scene::cascade_text(Canvas& c, const Font& f, const std::string& text, float px, float x, float y,
                         float tracking, float heat, float alpha, Color top, Color bottom, float age) {
    const float step = 0.016f, each = 0.24f;
    if (still_ || age >= each + step * float(text.size())) {
        display_text(c, f, text, px, x, y, tracking, heat, alpha, top, bottom);
        return;
    }
    // Letter by letter, each rising a touch past its place and settling, so
    // the name reads as written out rather than switched on.
    std::string prefix;
    int n = 0;
    for (size_t i = 0; i < text.size();) {
        const unsigned char b0 = static_cast<unsigned char>(text[i]);
        const size_t len = b0 >= 0xF0 ? 4 : b0 >= 0xE0 ? 3 : b0 >= 0xC0 ? 2 : 1;
        const std::string g = text.substr(i, len);
        i += len;
        const float gx = x + (prefix.empty() ? 0.f : f.width(prefix, px, tracking) + tracking);
        prefix += g;
        const float k = clamp01((age - step * float(n++)) / each);
        if (k <= 0.f || g == " ") continue;
        const float rise = (1.f - ease_back(k)) * px * 0.32f;
        display_text(c, f, g, px, gx, y + rise, tracking, std::max(heat, 1.f - k), alpha * std::min(1.f, k * 1.6f), top,
                     bottom);
    }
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

// ---------------------------------------------------------------------------
// The XMB itself.

void Scene::draw_xmb(Canvas& c, const Model& m, const SceneState& s, float enter) {
    const float W = float(c.width());
    const float rowY = 42 * u_, spacing = 104 * u_;
    const float navX = W * 0.5f - spacing * float(m.categories().size() - 1) * 0.5f;
    const float catAt = m.category_at();
    const float slide = (1.f - enter) * 120.f * u_;
    const auto& cats = m.categories();
    bool lost_disc = false;
    for (const GameSlot& g : m.games()) lost_disc = lost_disc || (!g.disc.empty() && !g.disc_found);
    for (int i = 0; i < int(cats.size()); ++i) {
        const float dist = std::fabs(float(i) - catAt);
        const float focus = std::max(0.f, 1.f - dist);
        const float cx = navX + float(i) * spacing;
        const float size = (24.f + 8.f * focus) * u_;
        const float alpha = enter * (0.55f + 0.45f * focus);
        if (alpha < 0.03f) continue;
        add_hit({{cx - 50 * u_, rowY - 34 * u_, 100 * u_, 76 * u_}, i, -1, -1, false});
        const bool current = i == m.category();
        const float age = still_ ? 10.f : float(s.time - category_moved_);
        const float kick = current ? punch(age) : 0.f;
        const float sz = size * (1.f + 0.16f * kick);
        // The picked icon hops up as it arrives and lands with a little give,
        // and while the menu waits it floats with the picked row.
        const float hop = current && !still_ ? std::sin(kPi * clamp01(age / 0.42f)) * (1.f - clamp01(age / 0.42f)) : 0.f;
        const float bob = current && float_ > 0.f ? float_ * 2.f * u_ * (breath(s.time, 0.2f, 41u) - 0.5f) : 0.f;
        const float iy = rowY - 7.f * u_ * hop + bob;
        if (focus > 0.05f) {
            glow(c, cx, rowY, 38.f * u_ * focus, accent_, 0.36f * focus * enter);
            glow(c, cx, rowY, 22.f * u_ * focus, kHot, (0.16f + 0.25f * std::max(0.f, kick)) * focus * enter);
        }
        // The focused category grows and brightens, with a red pulse when
        // it is picked.
        const float heat = current ? clamp01(1.f - age / 0.45f) : 0.f;
        draw_icon(c, cats[size_t(i)].icon, cx + 1.f * u_, rowY + 2.f * u_, sz, rgb(0, 0, 0), alpha * 0.45f * focus);
        draw_icon(c, cats[size_t(i)].icon, cx, iy, sz,
                  mix(mix(rgb(190, 182, 182), kInk, focus), rgb(255, 90, 96), heat * 0.8f), alpha);
        if (current && !still_) draw_sparks(c, cx, rowY, age, moves_ * 31u + 7u, 16, -kPi * 0.5f, kPi * 2.f, 380.f);
        if (i == 0 && lost_disc) {
            // A small amber light on the Games icon while a disc can't be found.
            const float nx = cx + sz * 0.46f, ny = iy - sz * 0.42f;
            const float b = still_ ? 1.f : 0.6f + 0.4f * breath(s.time, 0.35f, 91u);
            glow(c, nx, ny, 8.f * u_, kAmber, 0.5f * b * alpha);
            fill_circle(c, nx, ny, 3.4f * u_, kAmber, alpha);
            stroke_circle(c, nx, ny, 3.4f * u_, std::max(1.f, 1.f * u_), rgb(20, 10, 8), 0.6f * alpha);
        }
        {
            const float named = 0.62f + 0.38f * focus;
            const std::string name = upper(cats[size_t(i)].name);
            // The picked category's name arrives spread out and draws together.
            const float gather = (current && !still_) ? 1.f - ease(clamp01(age / 0.5f)) : 0.f;
            const float px = 11.5f * u_, tr = (1.4f + 1.6f * gather) * u_, tw = fonts_.ui.width(name, px, tr);
            const float ly = rowY + 34 * u_;
            fonts_.ui.draw(c, name, px, cx - tw * 0.5f + 1.f * u_, ly + 1.2f * u_, rgb(0, 0, 0), 0.7f * alpha * named, tr);
            fonts_.ui.draw(c, name, px, cx - tw * 0.5f, ly, kInk, alpha * named, tr, Blend::over, [&](float, float y) {
                const float v = clamp01((y - (ly - px * 0.72f)) / (px * 0.72f));
                return mix(rgb(250, 246, 246), rgb(214, 180, 182), v * v);
            });
            // A short red line under the name, drawn out from the middle.
            const float grow = current ? (still_ ? 1.f : ease(clamp01(age / 0.35f))) : 0.f;
            const float lw = (tw * 0.55f) * grow * focus;
            if (lw > 1.f) {
                const float ly2 = ly + 8.f * u_, lh = std::max(1.5f, 1.6f * u_);
                glow(c, cx, ly2, lw * 0.6f, accent_, 0.22f * alpha * focus);
                fill_round_rect(c, {cx - lw * 0.5f, ly2 - lh * 0.5f, lw, lh}, lh * 0.5f, mix(accent_, rgb(255, 120, 124), 0.4f),
                                alpha * focus);
            }
        }
    }

    const int shown = std::clamp(int(std::lround(catAt)), 0, int(cats.size()) - 1);
    const float columnAlpha = enter * std::max(0.f, 1.f - std::fabs(float(shown) - catAt) * 2.f);
    if (columnAlpha <= 0.01f) return;
    const Color usual = accent_;
    if (shown == Model::kMods) accent_ = look_of(m.tab(shown)).colour;  // the whole page takes its game's colour
    const float side = (float(shown) - catAt) * 60 * u_ + slide * 0.6f;
    draw_heading(c, m, shown, columnAlpha);
    draw_stage(c, m, s, columnAlpha);
    draw_list(c, m, s, shown, side, columnAlpha);
    draw_menu(c, m, s, enter);
    accent_ = usual;
}

// ---------------------------------------------------------------------------
// Footer: status on the left, button hints on the right.

// What pressing the selected row does, in a word, for the footer's main hint.
const char* Scene::main_action(const Model& m) const {
    const bool panel = m.panel() != Model::Panel::none;
    const char* act = "Select";
    if (!panel && m.category() >= 0) {
        const std::vector<Item> list = m.items(m.category());
        const int sel = m.item(m.category());
        if (sel >= 0 && sel < int(list.size())) {
            const Item& it = list[size_t(sel)];
            switch (it.action) {
            case Action::play: {
                const GameSlot& g = m.games()[size_t(it.arg)];
                act = g.disc.empty() ? "Add disc" : !g.disc_found ? "Find disc" : "Play";
                break;
            }
            case Action::add_disc: act = "Add disc"; break;
            case Action::surprise: act = "Pick for me"; break;
            case Action::option: act = "Change"; break;
            case Action::info: act = it.arg == int(InfoKind::about) ? "View" : "Try them"; break;
            case Action::vehicle: act = "Tools"; break;
            case Action::open_folder: act = "Open"; break;
            case Action::self_test: act = "Run"; break;
            case Action::quit: act = "Quit"; break;
            case Action::reset_settings: act = "Reset"; break;
            case Action::update: act = "Update"; break;
            case Action::online_sign_in: act = it.arg == kSignUp ? "Create" : it.arg == kRecover ? "Start" : "Sign in"; break;
            case Action::online_sign_out: act = "Sign out"; break;
            case Action::online_ranked: act = "Find a match"; break;
            case Action::online_profile:
            case Action::online_leaderboard: act = "Refresh"; break;
            case Action::choose_look:
            case Action::choose_picture:
            case Action::choose_name: act = "Change"; break;
            case Action::find_player: act = "Search"; break;
            case Action::person: act = m.people().invited_by(it.who) ? "Answer" : "Options"; break;
            case Action::change_disc: act = "Add disc"; break;
            case Action::edit_stats:
            case Action::open_mods: act = "Open"; break;
            case Action::show_mods: act = "Import"; break;
            case Action::any_vehicle: act = it.value == "On" ? "Turn off" : "Turn on"; break;
            case Action::none: act = ""; break;  // nothing to press
            default: break;
            }
        }
    }
    return act;
}

void Scene::draw_footer(Canvas& c, const Model& m, const SceneState& s, float enter) {
    const float W = float(c.width()), H = float(c.height());
    const float base = H - 30 * u_;
    const Font& body = fonts_.body;
    const float hpx = 15 * u_;
    // Hints, laid out from the right.
    struct Hint {
        int glyph;  // 0 key, 1 cross, 2 circle, 3 arrow keys, 4 triangle
        std::string key, text;
    };
    std::vector<Hint> hints;
    const bool panel = m.panel() != Model::Panel::none;
    // A soft shadow along the bottom keeps the hints readable over the fog.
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
    const char* act = main_action(m);
    const bool lobby = m.panel() == Model::Panel::info && m.panel_info() == InfoKind::lobby;
    const bool person_row = m.category() == Model::kOnline && !panel && !m.shown_person().empty();
    const bool menu = !panel && m.has_menu() && !person_row;  // there, Enter opens it too
    const bool over = lobby && m.lobby().stage == Lobby::Stage::finished;
    // What an open page can do beside closing.
    const auto info_hints = [&](bool pad) {
        std::vector<Hint> out;
        const bool person = m.panel_info() == InfoKind::person, talk = m.panel_info() == InfoKind::talk;
        const bool board = m.panel_info() == InfoKind::leaderboard && m.online().signed_in;
        const char* const does = m.panel_info() == InfoKind::recovery ? "Copy it" : person ? "Options" : talk ? "Write" : board ? "See their profile" : nullptr;
        if (does && pad) out.push_back({1, "", does});
        if (does && !pad) out.push_back({0, "Enter", does});
        if (talk) out.push_back({0, "Up  Down", "Scroll"});
        if (pad) out.push_back({2, "", lobby && !over ? "Leave" : "Close"});
        else out.push_back({0, "Esc", lobby && !over ? "Leave" : "Close"});
        return out;
    };
    if (s.pad_hints) {
        if (m.panel() == Model::Panel::text) hints = {{1, "", "Type"}, {4, "", "Delete"}, {0, "L1  R1", "Shift"}, {2, "", "Cancel"}};
        else if (m.panel() == Model::Panel::info) hints = info_hints(true);
        else if (m.tune_row() >= 0) hints = {{3, "", "Change"}, {0, "L1  R1", "By ten"}, {4, "", "As on the disc"}, {2, "", "Done"}};
        else hints = {{1, "", panel ? "Choose" : act}, {2, "", "Back"}};
        if (menu) hints.insert(hints.begin() + 1, {4, "", "Options"});
        if (!panel && !m.tabs(m.category()).empty()) hints.insert(hints.end() - 1, {0, "L1  R1", "Tab"});
    } else {
        if (m.panel() == Model::Panel::text) hints = {{0, "Enter", "Done"}, {0, "Esc", "Cancel"}};
        else if (m.panel() == Model::Panel::info) hints = info_hints(false);
        else if (m.tune_row() >= 0) hints = {{3, "", "Change"}, {0, "Q  W", "By ten"}, {0, "Tab", "As on the disc"}, {0, "Esc", "Done"}};
        else hints = {{0, "Enter", panel ? "Choose" : act}, {0, "Esc", "Back"}};
        if (!panel) hints.insert(hints.begin() + 1, {3, "", "Section"});
        if (!panel && !m.tabs(m.category()).empty()) hints.insert(hints.begin() + 1, {0, "Q  W", "Tab"});
        if (menu) hints.insert(hints.begin() + 1, {0, "Tab", "Options"});
    }
    if (hints.size() > 1 && hints.front().text.empty()) hints.erase(hints.begin());
    // The main hint's word rolls to its new one when it changes, and its key
    // lights for a moment when pressed.
    const float roll = still_ ? 1.f : ease(clamp01(float(s.time - act_at_) / 0.28f));
    const float flash = still_ ? 0.f : std::max(0.f, 1.f - float(s.time - pressed_at_) / 0.35f);
    float x = W - 48 * u_;
    for (auto it = hints.rbegin(); it != hints.rend(); ++it) {
        const bool main = it == std::prev(hints.rend());
        const float tw = body.width(it->text, hpx);
        x -= tw;
        if (main && roll < 1.f) {
            const float asc = body.ascent(hpx);
            c.set_clip({x - 4 * u_, base - asc - 4 * u_, W - x, asc * 1.6f + 8 * u_});
            if (!old_act_.empty())
                body.draw(c, old_act_, hpx, x + tw - body.width(old_act_, hpx), base - roll * 12.f * u_, kWarm,
                          0.82f * enter * (1.f - roll));
            body.draw(c, it->text, hpx, x, base + (1.f - roll) * 12.f * u_, kWarm, 0.82f * enter * roll);
            c.reset_clip();
        } else {
            body.draw(c, it->text, hpx, x, base, main ? mix(kWarm, kInk, flash) : kWarm, 0.82f * enter);
        }
        if (main && flash > 0.f) glow(c, x - 18 * u_, base - body.ascent(hpx) * 0.36f, 26 * u_, accent_, 0.5f * flash * enter);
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
            pad_button(c, it->glyph == 1 ? 1 : it->glyph == 2 ? 2 : 4, bx, cy, r, u_, enter);
            x -= 2 * r;
        }
        x -= 18 * u_;
    }
    // With nothing else to say, a quiet line of welcome: the time of day and
    // where the player left off. It eases in once the menu has opened, and
    // a new line takes over once the old one has lifted away, so the two
    // never sit on top of each other.
    if (s.status.empty() && !s.busy) {
        const float maxw = std::max(0.f, x - 48 * u_ - 24 * u_);
        const float since = still_ ? 10.f : float(s.time - whisper_at_);
        const float shown = still_ ? 1.f : clamp01((float(s.time) - 1.3f) / 0.8f);
        const float out = 1.f - clamp01(since / 0.3f);
        const float in = ease(clamp01((since - (old_whisper_.empty() ? 0.f : 0.28f)) / 0.5f));
        const float a = 0.78f * enter * shown * (1.f + 0.15f * rest_);
        if (!old_whisper_.empty() && out > 0.f)
            body.draw(c, ellipsize(body, old_whisper_, hpx, maxw), hpx, 48 * u_, base - (1.f - out) * 6.f * u_, kWarm,
                      a * out);
        body.draw(c, ellipsize(body, whisper_, hpx, maxw), hpx, 48 * u_, base + (1.f - in) * 6.f * u_, kWarm, a * in);
        return;
    }
    // Status. While a game is got ready the progress card carries it instead.
    if (s.status.empty() || (s.busy && !s.busy_title.empty()) || (lobby && s.busy)) return;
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


// While a game is got ready: a glass card in the middle of the screen with a
// turning disc, the game's title, what the work is doing now and how long it
// has taken. The menu behind it dims so the card reads as the one thing
// happening.
void Scene::draw_busy_card(Canvas& c, const SceneState& s) {
    const float shown = busy_open_;
    const float a = ease(shown);
    if (a <= 0.001f) return;
    const float W = float(c.width()), H = float(c.height());
    fill_round_rect(c, {0, 0, W, H}, 0, rgb(0, 0, 0), 0.55f * a);

    // The card rises into place with a little give.
    const float cw = 560 * u_, ch = 150 * u_;
    const float land = still_ ? 1.f : ease_back(shown);
    const Rect card{(W - cw) * 0.5f, (H - ch) * 0.5f + (1.f - land) * 18 * u_, cw, ch};
    fill_round_rect(c, card, 16 * u_, rgb(12, 8, 8), a);
    glass_panel(c, card, 16 * u_, u_, a, accent_);
    const float p = busy_shown_;  // below 0: no count to go by
    // The disc turns, quicker while there is a lot left to do, and a ring
    // round it fills as the work goes on, its leading end glowing.
    const float r = 38 * u_, dcx = card.x + 30 * u_ + r, dcy = card.y + ch * 0.5f;
    const float spin = still_ ? 0.f : float(s.time) * (p < 0.f ? 1.6f : 2.6f - 1.4f * p);
    glow(c, dcx, dcy, r * 2.2f, accent_, (0.14f + 0.12f * std::max(0.f, p)) * a);
    fill_circle(c, dcx, dcy, r, rgb(232, 228, 230), 0.95f * a);
    for (int k = 1; k <= 4; ++k)
        stroke_circle(c, dcx, dcy, r * (0.45f + 0.12f * k), 0.8f * u_, rgb(150, 144, 150), 0.35f * a);
    stroke_arc(c, dcx, dcy, r * 0.78f, 3.5f * u_, spin, spin + 0.7f, rgb(255, 255, 255), 0.85f * a);
    stroke_arc(c, dcx, dcy, r * 0.78f, 3.5f * u_, spin + kPi, spin + kPi + 0.7f, rgb(255, 255, 255), 0.6f * a);
    fill_circle(c, dcx, dcy, r * 0.3f, rgb(40, 34, 38), a);
    fill_circle(c, dcx, dcy, r * 0.12f, rgb(10, 8, 10), a);
    stroke_circle(c, dcx, dcy, r * 0.3f, 1.2f * u_, rgb(110, 100, 108), 0.8f * a);
    const float ring = r + 8 * u_;
    stroke_circle(c, dcx, dcy, ring, 3.f * u_, rgb(236, 220, 222), 0.1f * a);
    if (p >= 0.f) {
        const float a0 = -kPi * 0.5f, a1 = a0 + 2.f * kPi * std::max(0.01f, p);
        stroke_arc(c, dcx, dcy, ring, 3.f * u_, a0, a1, mix(accent_, rgb(255, 120, 124), 0.25f), a);
        const float hx = dcx + std::cos(a1) * ring, hy = dcy + std::sin(a1) * ring;
        const float beat = still_ ? 1.f : 0.75f + 0.25f * breath(s.time, 0.9f, 77u);
        glow(c, hx, hy, 12 * u_, accent_, 0.7f * beat * a);
        fill_circle(c, hx, hy, 2.4f * u_, rgb(255, 210, 210), a);
    } else {
        const float run = still_ ? 0.f : float(s.time) * 3.2f;
        stroke_arc(c, dcx, dcy, ring, 3.f * u_, run, run + kPi * 0.9f, accent_, a);
    }

    // Words: what is being got ready, what is happening now, and how far along.
    const Font& body = fonts_.body;
    const float tx = dcx + ring + 26 * u_, right = card.x + cw - 26 * u_, maxw = right - tx;
    const float kpx = 10.5f * u_, tpx = 21 * u_, dpx = 13 * u_;
    fonts_.ui.draw(c, "GETTING READY", kpx, tx, card.y + 34 * u_, accent_, 0.95f * a, 0.12f * kpx);
    std::string elapsed;
    if (s.busy_since >= 0) {
        const int secs = int(std::max(0.0, s.time - s.busy_since));
        if (secs >= 3) {
            char buf[32];
            if (secs < 60) std::snprintf(buf, sizeof buf, "%d s", secs);
            else std::snprintf(buf, sizeof buf, "%d min %02d s", secs / 60, secs % 60);
            elapsed = buf;
        }
    }
    float title_room = maxw;
    if (p >= 0.f) {
        // How far along, in large figures at the right.
        char pct[16];
        std::snprintf(pct, sizeof pct, "%d%%", int(std::lround(p * 100.f)));
        const float ppx = 26 * u_, pw = fonts_.title.width(pct, ppx, 0.5f * u_);
        display_text(c, fonts_.title, pct, ppx, right - pw, card.y + 70 * u_, 0.5f * u_, 0.f, a, kInk, rgb(208, 200, 200));
        title_room = maxw - pw - 16 * u_;
    }
    body.draw(c, ellipsize(body, s.busy_title, tpx, title_room), tpx, tx, card.y + 66 * u_, kInk, a);
    body.draw(c, ellipsize(body, busy_detail_, dpx, maxw), dpx, tx, card.y + 92 * u_, kWarm, 0.9f * a);
    // A thin bar under the words, filling with the work, and the count and
    // time so far beneath it.
    const float by = card.y + 112 * u_, bh = 4 * u_;
    fill_round_rect(c, {tx, by, maxw, bh}, bh * 0.5f, rgb(255, 255, 255), 0.07f * a);
    if (p >= 0.f) {
        const float fw = std::max(bh, maxw * p);
        fill_round_rect(c, {tx, by, fw, bh}, bh * 0.5f, mix(accent_, rgb(255, 120, 124), 0.2f), a);
        glow(c, tx + fw, by + bh * 0.5f, 14 * u_, accent_, 0.55f * a);
    } else {
        // No count to go by: a short light runs along the bar instead.
        const float run = still_ ? 0.3f : std::fmod(float(s.time) * 0.6f, 1.f);
        const float lw = maxw * 0.22f, lx = tx + (maxw + lw) * run - lw;
        c.set_clip({tx, by - 6 * u_, maxw, bh + 12 * u_});
        fill_round_rect(c, {lx, by, lw, bh}, bh * 0.5f, accent_, 0.9f * a);
        c.reset_clip();
    }
    // Once the count has moved far enough to judge by, a rough guess at what
    // is left takes the place of the time so far, rounded the way a person
    // would say it.
    std::string left;
    if (p >= 0.12f && p < 0.98f && s.busy_since >= 0) {
        const double spent = std::max(0.0, s.time - s.busy_since);
        const double rest = spent * (1.0 - double(p)) / double(p);
        if (spent >= 5.0) {
            char buf[40];
            if (rest < 10.0) std::snprintf(buf, sizeof buf, "nearly there");
            else if (rest < 60.0) std::snprintf(buf, sizeof buf, "about %d s to go", int(std::lround(rest / 5.0)) * 5);
            else std::snprintf(buf, sizeof buf, "about %d min to go", int(std::lround(rest / 60.0)));
            left = buf;
        }
    }
    std::string foot = busy_count_;
    if (!left.empty()) foot += (foot.empty() ? "" : "  \xC2\xB7  ") + left;
    else if (!elapsed.empty()) foot += (foot.empty() ? "" : "  \xC2\xB7  ") + elapsed + " so far";
    const float fpx = 11.5f * u_;
    if (!foot.empty())
        body.draw(c, foot, fpx, right - body.width(foot, fpx), by + bh + 17 * u_, kMuted, 0.9f * a);
    if (s.can_stop)
        body.draw(c, s.pad_hints ? "Back stops it" : "Esc stops it", fpx, tx, by + bh + 17 * u_, kMuted, 0.9f * a);
}

void Scene::draw_drop(Canvas& c) {
    if (drop_ <= 0.01f) return;
    const float k = ease(drop_);
    const float W = float(c.width()), H = float(c.height());
    // The room dims a touch and a soft frame lights around it, with a disc
    // in the middle that breathes, so letting go reads as putting it in.
    fill_round_rect(c, {0, 0, W, H}, 0, rgb(0, 0, 0), 0.42f * k);
    const float in = 14 * u_ + 6 * u_ * (1.f - k);
    const Rect r{in, in, W - 2 * in, H - 2 * in};
    stroke_round_rect(c, r, 20 * u_, 2.2f * u_, mix(accent_, rgb(255, 190, 180), 0.35f), 0.85f * k);
    stroke_round_rect(c, r, 20 * u_, 7 * u_, accent_, 0.16f * k);
    const float cx = W * 0.5f, cy = H * 0.5f;
    const float breathe = still_ ? 0.f : 0.5f + 0.5f * float(std::sin(drop_last_ * 2.6));
    glow(c, cx, cy, (150 + 24 * breathe) * u_, accent_, 0.32f * k);
    const float rr = (46 + 3 * breathe) * u_ * (0.85f + 0.15f * k);
    fill_circle(c, cx, cy, rr, rgb(20, 8, 10), 0.6f * k);
    stroke_circle(c, cx, cy, rr, 2.f * u_, mix(accent_, rgb(255, 190, 180), 0.35f), 0.9f * k);
    draw_icon(c, Icon::disc, cx, cy, rr * 1.15f, kInk, 0.95f * k);
}

void Scene::draw_launch(Canvas& c, const SceneState& s) {
    if (s.launch_at < 0) return;
    const float k = still_ ? 1.f : clamp01(float(s.time - s.launch_at) / 0.6f);
    const float W = float(c.width()), H = float(c.height());
    // The room flares in the game's colour, a ring of light runs outwards,
    // the name writes itself in the middle, and everything goes dark.
    fill_round_rect(c, {0, 0, W, H}, 0, rgb(0, 0, 0), ease(k));
    const float cx = W * 0.5f, cy = H * 0.5f;
    const float bloom = std::sin(kPi * clamp01(k / 0.7f));
    if (!still_ && bloom > 0.f) {
        glow(c, cx, cy, (160.f + 420.f * ease(k)) * u_, accent_, 0.35f * bloom);
        const float rr = (60.f + 520.f * ease(k)) * u_;
        stroke_circle(c, cx, cy, rr, (3.5f * (1.f - k) + 0.6f) * u_, mix(accent_, rgb(255, 170, 170), 0.4f),
                      0.8f * (1.f - k));
    }
    if (s.launch_title.empty()) return;
    const float fade = 1.f - clamp01((k - 0.78f) / 0.22f);
    const std::string title = upper(s.launch_title);
    const float px = 34 * u_, tr = 0.8f * u_;
    const float tw = fonts_.title.width(title, px, tr);
    const float y = cy + px * 0.36f;
    glow(c, cx, cy, 200 * u_, accent_, 0.2f * fade * clamp01(k * 3.f));
    cascade_text(c, fonts_.title, title, px, cx - tw * 0.5f, y, tr, 0.f, fade, kInk, rgb(208, 200, 200),
                 still_ ? 10.f : k * 0.6f);
    const float lw = tw * 0.6f * ease(clamp01((k - 0.15f) / 0.5f));
    fill_round_rect(c, {cx - lw * 0.5f, y + 14 * u_, lw, 2 * u_}, u_, accent_, 0.9f * fade);
}

// ---------------------------------------------------------------------------

void Scene::prepare(const Model& m, const SceneState& s) {
    const float dt = last_frame_ < 0 ? 0.f : float(std::clamp(s.time - last_frame_, 0.0, 0.25));
    last_frame_ = s.time;
    // Everything the bands share is worked out here, before they start: they
    // are drawn on several threads at once and may only read it.
    if (fog_.empty()) {
        fog_.resize(size_t(kFogW) * kFogH);
        for (int j = 0; j < kFogH; ++j)
            for (int i = 0; i < kFogW; ++i)
                fog_[size_t(j) * kFogW + size_t(i)] =
                    fbm(float(i) / kFogW * 5.f, float(j) / kFogH * 1.6f, 5, 4421u);
    }
    const bool busy = s.busy && !s.busy_title.empty();
    const float busy_dt = float(std::clamp(s.time - busy_last_, 0.0, 0.1));  // eased in and out across frames
    busy_last_ = s.time;
    busy_open_ = still_ ? (busy ? 1.f : 0.f) : std::clamp(busy_open_ + (busy ? busy_dt : -busy_dt) / 0.25f, 0.f, 1.f);
    // Buttons held light at once and fade out quickly when let go.
    for (int b = 0; b < 16; ++b)
        button_lit_[b] = (s.held >> b) & 1u ? 1.f : std::max(0.f, button_lit_[b] - (still_ ? 1.f : dt / 0.3f));
    if (s.held && m.panel() == Model::Panel::info &&
        (m.panel_info() == InfoKind::keyboard || m.panel_info() == InfoKind::gamepad)) {
        tried_at_ = s.time;
        for (int b = 0; b < 16; ++b)
            if (((s.held >> b) & 1u) && first_tried_[b] < 0) first_tried_[b] = s.time;
    }
    // A file dragged over the window lights the edges; they fade when it
    // leaves or is let go.
    drop_ = s.drop_hover ? std::min(1.f, drop_ + (still_ ? 1.f : dt / 0.18f))
                         : std::max(0.f, drop_ - (still_ ? 1.f : dt / 0.25f));
    drop_last_ = s.time;
    // A game has just closed: say welcome back.
    if (m.sessions() != seen_sessions_) {
        if (seen_sessions_ >= 0) back_at_ = s.time;
        seen_sessions_ = m.sessions();
    }
    // How long since the player last did anything.
    double last = std::max(std::max(category_moved_, item_moved_), std::max(pressed_at_, panel_opened_));
    last = std::max(last, value_changed_);
    idle_ = float(std::max(0.0, s.time - last));
    if (s.busy || s.launch_at >= 0) idle_ = 0;
    // Settling down is slow; waking up is quick.
    auto follow = [&](float& v, float want, float wake) {
        v = want >= v ? want : std::max(want, v - dt / wake);
    };
    follow(float_, still_ ? 0.f : smoothstep(9.f, 13.f, idle_), 0.5f);
    follow(rest_, still_ ? 0.f : smoothstep(48.f, 62.f, idle_), 0.35f);
    // The wind a move stirs up dies away over a second or two.
    const float calm = std::exp(-dt * 1.7f);
    wind_vx_ *= calm;
    wind_vy_ *= calm;
    wind_x_ += wind_vx_ * dt;
    wind_y_ += wind_vy_ * dt;
    wind_y_ *= std::exp(-dt * 0.25f);  // the ash drifts back to its own fall
    // The picked game's own colour, blended in over a moment.
    Color want = mood_;
    float amount = 0.f;
    int picked_game = -1;
    if (m.category() == 0) {
        const std::vector<Item> items = m.items(0);
        const int j = m.item(0);
        if (j >= 0 && j < int(items.size()) && items[size_t(j)].action == Action::play) picked_game = items[size_t(j)].arg;
    }
    if (picked_game >= 0) {
        float a = 0.f;
        const GameLook& look = look_of(picked_game);
        const Color col = look.colour;
        a = look.tint;
        if (a > 0.f) { want = col; amount = a; }
    }
    // With Quit picked the room dims, as if the lights were going down.
    bool quitting = false;
    {
        const int cat = m.category();
        const std::vector<Item> its = m.items(cat);
        const int j = m.item(cat);
        quitting = m.panel() == Model::Panel::none && j >= 0 && j < int(its.size()) && its[size_t(j)].action == Action::quit;
    }
    dim_ = still_ ? (quitting ? 1.f : 0.f) : dim_ + ((quitting ? 1.f : 0.f) - dim_) * (1.f - std::exp(-dt * 2.5f));
    if (s.controllers != seen_pads_) {
        old_pads_ = seen_pads_ < 0 ? s.controllers : seen_pads_;
        if (seen_pads_ >= 0) pads_at_ = s.time;
        seen_pads_ = s.controllers;
    }
    const float blend = still_ ? 1.f : 1.f - std::exp(-dt * 3.f);
    if (amount > 0.f) mood_ = mood_amount_ <= 0.001f ? want : mix(mood_, want, blend);
    mood_amount_ += (amount - mood_amount_) * blend;
    // The ribbons' colours for this hour, worked out once for the frame.
    DayLight d = day_light(s.hour);
    if (mood_amount_ > 0.002f) {
        const float total = d.amount + mood_amount_ * (1.f - d.amount);
        d.hue = mix(d.hue, mood_, mood_amount_ / std::max(0.001f, d.amount + mood_amount_));
        d.amount = total;
    }
    day_ = {d.hue, d.amount, d.bright};
    accent_ = mix(kAccent, scale(mood_, 0.8f), std::min(1.f, mood_amount_ * 1.5f));
    // How far along the work is, when its line carries a count such as
    // "(312 of 540)" or "[312/540]". The count moves to under the bar and
    // the line keeps only its words.
    busy_detail_ = s.status;
    busy_count_.clear();
    float target = -1.f;
    {
        long a = 0, b = 0;
        const size_t open = s.status.find_last_of("([");
        if (open != std::string::npos) {
            const size_t close = s.status.find_first_of(")]", open);
            const std::string inside = s.status.substr(open + 1, close == std::string::npos ? std::string::npos : close - open - 1);
            if (std::sscanf(inside.c_str(), "%ld of %ld", &a, &b) == 2 || std::sscanf(inside.c_str(), "%ld/%ld", &a, &b) == 2) {
                if (b > 0 && a >= 0) {
                    target = std::clamp(float(a) / float(b), 0.f, 1.f);
                    busy_count_ = std::to_string(a) + " of " + std::to_string(b);
                    busy_detail_ = s.status.substr(0, open);
                    busy_detail_ += close == std::string::npos ? std::string() : s.status.substr(close + 1);
                    while (!busy_detail_.empty() && (busy_detail_.back() == ' ' || busy_detail_.back() == ':'))
                        busy_detail_.pop_back();
                    while (!busy_detail_.empty() && busy_detail_.front() == ' ') busy_detail_.erase(0, 1);
                }
            }
        }
    }
    if (target < 0.f || !s.busy) busy_shown_ = target;
    else if (busy_shown_ < 0.f || still_) busy_shown_ = target;
    else busy_shown_ += (target - busy_shown_) * (1.f - std::exp(-dt * 8.f));
    // When a match's XP comes in, its count starts from here.
    const Lobby::Earned& got = m.lobby().earned;
    if (const long long total = got.known ? got.total : -1; total != earned_xp_) {
        earned_xp_ = total;
        earned_at_ = s.time;
    }
    // The footer's main word, noted here so its roll is timed once a frame.
    // (The lobby says for itself how getting ready is going.)
    const std::string act = m.panel() == Model::Panel::text ? (s.pad_hints ? "Type" : "Done")
                            : m.panel() == Model::Panel::info ? (m.panel_info() == InfoKind::lobby ? "Leave" : "Close")
                            : m.panel() != Model::Panel::none ? "Choose"
                                                              : main_action(m);
    if (act != act_) {
        old_act_ = act_;
        act_ = act;
        act_at_ = old_act_.empty() ? -10.0 : s.time;
    }
    for (int i = 0; i < 64; ++i) fire_lut_[size_t(i)] = scale(daylit(fire(float(i) / 63.f), d), 1.f - 0.45f * dim_);
    // The footer line: the welcome, then a few things worth knowing, taking
    // turns. When a ready game has been picked for a while with nothing
    // pressed, it says so quietly.
    const std::vector<std::string> lines = m.footer_lines(s.hour);
    std::string w = lines.empty() ? std::string() : lines[size_t(int(s.time / 9.0) % int(lines.size()))];
    if (picked_game >= 0 && idle_ > 16.f && idle_ < 48.f && m.games()[size_t(picked_game)].disc_found)
        w = std::string(m.games()[size_t(picked_game)].title) + " is ready whenever you are.";
    if (quitting) w = "See you next time.";
    if (w != whisper_) {
        old_whisper_ = whisper_;
        whisper_ = w;
        whisper_at_ = s.time;
    }
}

void Scene::add_hit(const Hit& hit) {
    if (t_record_hits) hits_.push_back(hit);
}

void Scene::draw_welcome_back(Canvas& c, const Model& m, const SceneState& s, float enter) {
    const std::vector<std::string> lines = m.welcome_back();
    if (lines.empty() || s.busy || s.launch_at >= 0 || s.error) return;
    const float age = float(s.time - back_at_);
    const float dur = lines.size() > 2 ? 9.f : 6.5f;
    if (age < 0.f || age > dur) return;
    const float W = float(c.width());
    const float drop = still_ ? 1.f : ease_back(clamp01(age / 0.5f));
    const float a = (still_ ? 1.f : std::min(clamp01(age / 0.25f), clamp01((dur - age) / 0.7f))) * enter;
    if (a <= 0.01f) return;
    const float tpx = 19.f * u_, bpx = 13.5f * u_, line_h = 19.f * u_, pad = 20.f * u_, dot = 30.f * u_;
    float tw = fonts_.title.width(lines[0], tpx, 0.6f * u_);
    for (size_t i = 1; i < lines.size(); ++i) tw = std::max(tw, fonts_.body.width(lines[i], bpx));
    const float w = tw + pad * 2 + dot, h = 32.f * u_ + float(lines.size() - 1) * line_h + 12.f * u_;
    const Rect card{W * 0.5f - w * 0.5f, 22.f * u_ - (1.f - drop) * 16.f * u_, w, h};
    glass_panel(c, card, 14.f * u_, u_, a, accent_);
    // A line of the game's colour draws itself along the top edge.
    const GameSlot& g = m.games()[size_t(std::max(0, m.last_session_game()))];
    const Color col = look_of(game_index(g.id)).colour;
    const float run = still_ ? 1.f : ease(clamp01((age - 0.1f) / 0.6f));
    line(c, card.x + 16 * u_, card.y + 1.5f * u_, card.x + 16 * u_ + (w - 32 * u_) * run, card.y + 1.5f * u_, 1.6f * u_,
         col, 0.8f * a);
    // The game's dot, glowing softly, then the words.
    const float dx = card.x + pad + 6.f * u_, dy = card.y + 22.f * u_;
    const float beat = still_ ? 1.f : 0.75f + 0.25f * breath(s.time, 0.35f, 91u);
    glow(c, dx, dy, 14.f * u_, col, 0.55f * beat * a);
    fill_circle(c, dx, dy, 4.5f * u_, col, a);
    const float x = card.x + pad + dot;
    cascade_text(c, fonts_.title, lines[0], tpx, x, card.y + 22.f * u_ + fonts_.title.ascent(tpx) * 0.36f, 0.6f * u_, 0.f,
                 a, kInk, rgb(208, 200, 200), age - 0.15f);
    for (size_t i = 1; i < lines.size(); ++i) {
        const float la = a * (still_ ? 1.f : clamp01((age - 0.35f - 0.15f * float(i)) / 0.35f));
        fonts_.body.draw(c, lines[i], bpx, x, card.y + 30.f * u_ + float(i) * line_h + fonts_.body.ascent(bpx) * 0.1f,
                         i == 1 ? kWarm : kMuted, 0.9f * la);
    }
}

void Scene::draw(Canvas& c, const Model& m, const SceneState& s, uint32_t* out, int stride) {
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
    if (m.tab(m.category()) != last_tab_ && m.category() == last_category_) {
        category_moved_ = s.time;  // the new tab's rows deal in
        ++moves_;
        last_item_ = m.item(m.category());
    }
    last_tab_ = m.tab(m.category());
    if (m.category() != last_category_) {
        if (last_category_ >= 0) {
            category_moved_ = s.time;
            ++moves_;
            const float dir = m.category() > last_category_ ? 1.f : -1.f;
            wind_vx_ -= dir * 320.f * u_;
        } else {
            category_moved_ = s.time - 0.4;  // first frame: the menu deals in with the brand
        }
        last_category_ = m.category();
        last_item_ = m.item(m.category());
    } else if (m.item(m.category()) != last_item_) {
        item_moved_ = s.time;
        ++moves_;
        const float dir = m.item(m.category()) > last_item_ ? 1.f : -1.f;
        wind_vy_ -= dir * 150.f * u_;
        last_item_ = m.item(m.category());
    }
    // A press: remember whether it was made in the side panel or on the bar,
    // going by where the selection was before the press opened anything.
    if (m.presses() != seen_presses_) {
        if (seen_presses_ >= 0) {
            pressed_at_ = s.time;
            press_in_panel_ = seen_panel_ != Model::Panel::none;
        }
        seen_presses_ = m.presses();
    }
    if (s.clock != seen_clock_) {
        if (!seen_clock_.empty()) {
            old_clock_ = seen_clock_;
            clock_changed_ = s.time;
        }
        seen_clock_ = s.clock;
    }
    // The side panel deals its rows in each time it opens or changes kind.
    if (m.panel() != seen_panel_) {
        if (m.panel() != Model::Panel::none) panel_opened_ = s.time;
        for (double& t : first_tried_) t = -1;
        seen_panel_ = m.panel();
    }
    // A setting's chip rolls to its new value when the value changes.
    long long values = 0;
    for (const Option& o : m.options()) values = values * 7 + o.value;
    if (seen_values_ >= 0 && values != seen_values_) value_changed_ = s.time;
    seen_values_ = values;
    // The stage starts over when it has something else to show, and the parts
    // of it follow one another in. A setting's picture slides between choices.
    {
        const std::vector<Item> list = m.items(m.category());
        const int j = m.item(m.category());
        const Item it = j >= 0 && j < int(list.size()) ? list[size_t(j)] : Item{};
        const bool talking = m.panel() == Model::Panel::info && m.panel_info() == InfoKind::talk;
        const bool alone = m.panel() == Model::Panel::text || (m.panel() == Model::Panel::info && m.panel_info() == InfoKind::lobby);
        std::string subject = std::to_string(m.category()) + "/" + std::to_string(m.tab(m.category())) + "/" + it.title;
        if (alone) subject = m.panel() == Model::Panel::text ? "text" : "lobby" + std::to_string(int(m.lobby().stage)) + std::to_string(m.lobby().match);
        else if (s.vehicle) subject = "vehicle " + std::to_string(s.vehicle->game) + s.vehicle->name + (s.vehicle->page ? " page" : "");
        else if (talking) subject = "talk";
        else if (const std::string who = m.shown_person(); !who.empty()) subject = "person " + who + (m.people().pages.count(who) ? " known" : "");
        else if (it.action == Action::choose_picture || it.action == Action::online_profile || it.action == Action::choose_look || it.action == Action::choose_name)
            subject = m.profile() ? "profile" : "no profile";  // one card, whichever of its rows is picked
        else if (it.action == Action::online_leaderboard) subject += m.board(m.board_shown()).known ? " known" : "";
        if (subject != subject_) {
            subject_ = subject;
            stage_at_ = s.time;
            art_at_ = -1;
        }
        if (it.action == Action::option) {
            const Option& o = m.options()[size_t(it.arg)];
            const float want = m.panel() == Model::Panel::options ? float(m.panel_choice()) : float(o.value);
            const float step = last_frame_ < 0 ? 0.f : float(std::clamp(s.time - last_frame_, 0.0, 0.1));
            art_at_ = still || art_at_ < 0 ? want : art_at_ + (want - art_at_) * (1.f - std::exp(-step * 9.f));
        }
        const float tab = float(m.tab(m.category())), step = last_frame_ < 0 ? 0.f : float(std::clamp(s.time - last_frame_, 0.0, 0.1));
        if (still || tab_of_ != m.category()) tab_at_ = tab;
        else tab_at_ += (tab - tab_at_) * (1.f - std::exp(-step * 16.f));
        if (std::fabs(tab - tab_at_) < 0.002f) tab_at_ = tab;
        tab_of_ = m.category();
    }
    prepare(m, s);
    lay_out_talk(m, float(w), float(h));
    // Software drawing at 60 frames a second is heavy, so the screen is split
    // into bands of rows drawn on several threads at once. Each band draws the
    // whole scene clipped to its rows; only the first records what can be
    // pointed at.
    const Color accent = accent_;
    parallel_rows(h, [&](int y0, int y1) {
        Canvas band = c.view(y0, y1);
        t_record_hits = y0 == 0;
        accent_ = accent;
        // The picked game's colour washes through the room's red light. Dark
        // stays dark: each pixel turns towards the hue by its own brightness.
        // Done while copying the backdrop in, so it costs no extra pass.
        if (mood_amount_ <= 0.01f && dim_ <= 0.01f) {
            band.copy_rows(backdrop_);
        } else {
            const float peak = std::max(mood_.r, std::max(mood_.g, mood_.b));
            const float hr = mood_.r / std::max(peak, 1e-4f), hg = mood_.g / std::max(peak, 1e-4f),
                        hb = mood_.b / std::max(peak, 1e-4f), k = mood_amount_ * 0.7f;
            const float lit = 1.f - 0.35f * dim_;
            for (int y = band.clip_y0(); y < band.clip_y1(); ++y) {
                const float* q = backdrop_.row(y);
                float* p = band.row(y);
                for (int x = 0; x < w; ++x, p += 3, q += 3) {
                    const float v = std::max(q[0], std::max(q[1], q[2]));
                    p[0] = (q[0] + (hr * v - q[0]) * k) * lit;
                    p[1] = (q[1] + (hg * v - q[1]) * k) * lit;
                    p[2] = (q[2] + (hb * v - q[2]) * k) * lit;
                }
            }
        }
        draw_fire(band, s.time, still);
        draw_fog(band, s.time, still);
        draw_embers(band, s.time, still);
        draw_header(band, s, enter);
        draw_xmb(band, m, s, enter);
        draw_footer(band, m, s, enter);
        draw_welcome_back(band, m, s, enter);
        draw_busy_card(band, s);
        draw_launch(band, s);
        draw_drop(band);
        if (out) band.to_argb(out, stride, y0, y1);
        t_record_hits = false;
    });
    if (m.panel() != Model::Panel::none && m.panel() != Model::Panel::tune) last_panel_ = m.panel();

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
