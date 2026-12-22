#include "scene.h"



#include <cstdio>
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

// Like ease, but it runs a little past the end and comes back, as a thing
// set down by hand does.
float ease_back(float t) {
    t = clamp01(t);
    const float k = 1.25f, u = t - 1.f;
    return 1.f + (k + 1.f) * u * u * u + k * u * u;
}

// A breath, from 0 to 1: a slow rise and an easier fall. Its pace drifts a
// little from one breath to the next, so a pulse never ticks like a clock.
float breath(double t, float per_second, uint32_t seed) {
    const float s = float(seed % 97u);
    const float wander = 0.16f * std::sin(float(t) * 0.21f + s) + 0.09f * std::sin(float(t) * 0.53f + s * 1.7f);
    const float ph = float(std::fmod(t * double(per_second) + double(wander) + double(s) * 0.37, 1.0));
    const float q = ph < 0 ? ph + 1.f : ph;
    if (q < 0.42f) {
        const float k = q / 0.42f;
        return k * k * (3 - 2 * k);
    }
    const float k = (q - 0.42f) / 0.58f;
    return 1.f - k * k * (3 - 2 * k);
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
    case Icon::globe: {
        stroke_circle(c, cx, cy, s * 0.40f, w, col, alpha);
        line(c, cx - s * 0.40f, cy, cx + s * 0.40f, cy, w * 0.8f, col, alpha);
        line(c, cx, cy - s * 0.40f, cx, cy + s * 0.40f, w * 0.8f, col, alpha * 0.8f);
        // Two meridians and two parallels, as flattened ellipses.
        auto ellipse = [&](float a, float b, float oy, float k) {
            stroke_sdf(c, box, w * 0.7f, [&, a, b, oy](float x, float y) {
                const float u = (x - cx) / a, v = (y - cy - oy) / b;
                return (std::sqrt(u * u + v * v) - 1.f) * std::min(a, b);
            }, col, alpha * k);
        };
        ellipse(s * 0.19f, s * 0.40f, 0.f, 0.8f);
        stroke_arc(c, cx, cy - s * 0.62f, s * 0.42f, w * 0.7f, kPi * 0.27f, kPi * 0.73f, col, alpha * 0.65f);
        stroke_arc(c, cx, cy + s * 0.62f, s * 0.42f, w * 0.7f, kPi * 1.27f, kPi * 1.73f, col, alpha * 0.65f);
        break;
    }
    case Icon::trophy: {
        const Rect cup{cx - s * 0.22f, cy - s * 0.36f, s * 0.44f, s * 0.40f};
        stroke_sdf(c, box, w, [&](float x, float y) { return sd_round_rect(x, y, cup, s * 0.16f); }, col, alpha);
        stroke_arc(c, cx - s * 0.26f, cy - s * 0.20f, s * 0.10f, w * 0.8f, kPi * 0.5f, kPi * 1.5f, col, alpha);
        stroke_arc(c, cx + s * 0.26f, cy - s * 0.20f, s * 0.10f, w * 0.8f, -kPi * 0.5f, kPi * 0.5f, col, alpha);
        line(c, cx, cy + s * 0.04f, cx, cy + s * 0.24f, w, col, alpha);
        line(c, cx - s * 0.16f, cy + s * 0.34f, cx + s * 0.16f, cy + s * 0.34f, w * 1.2f, col, alpha);
        line(c, cx - s * 0.08f, cy + s * 0.24f, cx + s * 0.08f, cy + s * 0.24f, w, col, alpha);
        break;
    }
    case Icon::person: {
        stroke_circle(c, cx, cy - s * 0.15f, s * 0.15f, w, col, alpha);
        stroke_arc(c, cx, cy + s * 0.38f, s * 0.30f, w, kPi * 1.08f, kPi * 1.92f, col, alpha);
        break;
    }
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
    case Icon::resolution: {  // a small screen growing into a large one
        stroke_round_rect(c, {cx - s * 0.40f, cy - s * 0.30f, s * 0.80f, s * 0.60f}, s * 0.05f, w, col, alpha);
        stroke_round_rect(c, {cx - s * 0.30f, cy - s * 0.02f, s * 0.32f, s * 0.22f}, s * 0.03f, w * 0.85f, col,
                          alpha * 0.8f);
        line(c, cx + s * 0.06f, cy - s * 0.06f, cx + s * 0.25f, cy - s * 0.19f, w * 0.85f, col, alpha);
        const float pts[6] = {cx + s * 0.29f, cy - s * 0.22f, cx + s * 0.15f, cy - s * 0.21f, cx + s * 0.25f,
                              cy - s * 0.10f};
        fill_convex(c, pts, 3, col, alpha);
        break;
    }
    case Icon::widescreen: {  // a wide frame with arrows pushing out to the sides
        stroke_round_rect(c, {cx - s * 0.44f, cy - s * 0.22f, s * 0.88f, s * 0.44f}, s * 0.05f, w, col, alpha);
        line(c, cx - s * 0.22f, cy, cx + s * 0.22f, cy, w * 0.85f, col, alpha);
        for (float d : {-1.f, 1.f}) {
            const float tip = cx + d * s * 0.30f;
            const float pts[6] = {tip, cy, tip - d * s * 0.11f, cy - s * 0.08f, tip - d * s * 0.11f, cy + s * 0.08f};
            fill_convex(c, pts, 3, col, alpha);
        }
        break;
    }
    case Icon::pixels: {  // a 3 by 3 grid with a few cells lit
        const float g = s * 0.66f, x0 = cx - g * 0.5f, y0 = cy - g * 0.5f, cell = g / 3.f;
        stroke_round_rect(c, {x0, y0, g, g}, s * 0.04f, w, col, alpha);
        for (int i = 1; i < 3; ++i) {
            line(c, x0 + cell * float(i), y0, x0 + cell * float(i), y0 + g, w * 0.6f, col, alpha * 0.6f);
            line(c, x0, y0 + cell * float(i), x0 + g, y0 + cell * float(i), w * 0.6f, col, alpha * 0.6f);
        }
        const int lit[3][2] = {{0, 0}, {1, 1}, {2, 0}};
        for (const auto& l : lit)
            fill_round_rect(c, {x0 + cell * float(l[0]) + cell * 0.2f, y0 + cell * float(l[1]) + cell * 0.2f,
                                cell * 0.6f, cell * 0.6f},
                            s * 0.015f, col, alpha * 0.9f);
        break;
    }
    case Icon::fullscreen: {  // four corners pointing out
        const float o = s * 0.38f, k = s * 0.16f;
        for (float dx : {-1.f, 1.f})
            for (float dy : {-1.f, 1.f}) {
                const float x = cx + dx * o, y = cy + dy * o;
                line(c, x, y, x - dx * k, y, w, col, alpha);
                line(c, x, y, x, y - dy * k, w, col, alpha);
            }
        stroke_round_rect(c, {cx - s * 0.15f, cy - s * 0.11f, s * 0.30f, s * 0.22f}, s * 0.03f, w * 0.8f, col,
                          alpha * 0.7f);
        break;
    }
    case Icon::gauge: {  // a dial with a needle
        stroke_arc(c, cx, cy + s * 0.06f, s * 0.38f, w, kPi * 0.80f, kPi * 2.20f, col, alpha);
        for (int i = 0; i <= 4; ++i) {
            const float a = kPi * (0.95f + 0.275f * float(i)), ca = std::cos(a), sa = std::sin(a);
            line(c, cx + ca * s * 0.25f, cy + s * 0.06f + sa * s * 0.25f, cx + ca * s * 0.30f,
                 cy + s * 0.06f + sa * s * 0.30f, w * 0.7f, col, alpha * 0.7f);
        }
        const float a = -kPi * 0.28f;
        line(c, cx, cy + s * 0.06f, cx + std::cos(a) * s * 0.24f, cy + s * 0.06f + std::sin(a) * s * 0.24f, w, col,
             alpha);
        fill_circle(c, cx, cy + s * 0.06f, s * 0.06f, col, alpha);
        break;
    }
    case Icon::colour: {  // three overlapping rings, like mixing light
        for (int i = 0; i < 3; ++i) {
            const float a = -kPi * 0.5f + float(i) * kPi * 2.f / 3.f;
            stroke_circle(c, cx + std::cos(a) * s * 0.13f, cy + std::sin(a) * s * 0.13f + s * 0.02f, s * 0.21f,
                          w * 0.9f, col, alpha * (i == 0 ? 1.f : 0.8f));
        }
        break;
    }
    case Icon::vertices: {  // a triangle with its corners marked
        const float pts[6] = {cx, cy - s * 0.34f, cx + s * 0.36f, cy + s * 0.28f, cx - s * 0.36f, cy + s * 0.28f};
        for (int i = 0; i < 3; ++i) {
            const int j = (i + 1) % 3;
            line(c, pts[i * 2], pts[i * 2 + 1], pts[j * 2], pts[j * 2 + 1], w * 0.85f, col, alpha * 0.8f);
        }
        for (int i = 0; i < 3; ++i) fill_circle(c, pts[i * 2], pts[i * 2 + 1], s * 0.075f, col, alpha);
        break;
    }
    case Icon::remove: {  // a circle with a cross
        stroke_circle(c, cx, cy, s * 0.36f, w, col, alpha);
        const float k = s * 0.14f;
        line(c, cx - k, cy - k, cx + k, cy + k, w, col, alpha);
        line(c, cx - k, cy + k, cx + k, cy - k, w, col, alpha);
        break;
    }
    case Icon::reset: {  // an arrow turning back on itself
        stroke_arc(c, cx, cy, s * 0.30f, w, -kPi * 0.65f, kPi * 1.05f, col, alpha);
        const float a = -kPi * 0.65f, ex = cx + std::cos(a) * s * 0.30f, ey = cy + std::sin(a) * s * 0.30f;
        const float pts[6] = {ex + s * 0.12f, ey - s * 0.03f, ex - s * 0.09f, ey - s * 0.12f, ex - s * 0.04f,
                              ey + s * 0.12f};
        fill_convex(c, pts, 3, col, alpha);
        fill_circle(c, cx, cy, s * 0.05f, col, alpha * 0.8f);
        break;
    }
    case Icon::dice: {  // a die showing five, tipped a little
        const float a = -0.18f, ca = std::cos(a), sa = std::sin(a), h = s * 0.31f, rr = s * 0.08f;
        float pts[8];
        const float corner[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
        for (int i = 0; i < 4; ++i) {
            pts[i * 2] = cx + (corner[i][0] * ca - corner[i][1] * sa) * (h - rr);
            pts[i * 2 + 1] = cy + (corner[i][0] * sa + corner[i][1] * ca) * (h - rr);
        }
        stroke_sdf(c, box, w, [&](float x, float y) { return sd_convex(x, y, pts, 4) - rr; }, col, alpha);
        const float pip[5][2] = {{0, 0}, {-0.55f, -0.55f}, {0.55f, -0.55f}, {-0.55f, 0.55f}, {0.55f, 0.55f}};
        for (const auto& p : pip)
            fill_circle(c, cx + (p[0] * ca - p[1] * sa) * h, cy + (p[0] * sa + p[1] * ca) * h, s * 0.05f, col, alpha);
        break;
    }
    case Icon::more: {  // three dots in a ring
        stroke_circle(c, cx, cy, s * 0.36f, w, col, alpha);
        for (int i = -1; i <= 1; ++i) fill_circle(c, cx + float(i) * s * 0.15f, cy, s * 0.045f, col, alpha);
        break;
    }
    case Icon::back: {  // an arrow pointing left
        line(c, cx - s * 0.28f, cy, cx + s * 0.30f, cy, w, col, alpha);
        line(c, cx - s * 0.28f, cy, cx - s * 0.08f, cy - s * 0.20f, w, col, alpha);
        line(c, cx - s * 0.28f, cy, cx - s * 0.08f, cy + s * 0.20f, w, col, alpha);
        break;
    }
    case Icon::motion: {  // three waves, drawn as one smooth line each so the joints don't show
        for (int k = 0; k < 3; ++k) {
            const float y0 = cy + (float(k) - 1.f) * s * 0.22f;
            float pts[17][2];
            for (int i = 0; i <= 16; ++i) {
                pts[i][0] = cx - s * 0.40f + s * 0.80f * float(i) / 16.f;
                pts[i][1] = y0 + std::sin(float(i) / 16.f * 2.f * kPi + float(k)) * s * 0.06f;
            }
            const Rect band{cx - s * 0.5f, y0 - s * 0.12f, s, s * 0.24f};
            stroke_sdf(
                c, band, w * 0.9f,
                [&](float x, float y) {
                    float d = 1e9f;
                    for (int i = 0; i < 16; ++i)
                        d = std::min(d, sd_segment(x, y, pts[i][0], pts[i][1], pts[i + 1][0], pts[i + 1][1]));
                    return d;
                },
                col, alpha * (k == 1 ? 1.f : 0.65f));
        }
        break;
    }
    }
}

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
    c.shade(
        r, [&](float x, float y) { return std::fabs(sd_round_rect(x, y, r, radius) + 0.5f) - 0.5f; },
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
// Each game's own colour, and how strongly it tints the room when picked.
static Color game_colour(const std::string& id, float* amount = nullptr) {
    float a = 0.f;
    Color col = rgb(232, 44, 50);
    if (id == "tm2") { col = rgb(255, 92, 26); a = 0.36f; }
    else if (id == "tm3") { col = rgb(190, 40, 190); a = 0.46f; }
    else if (id == "tm4") { col = rgb(255, 150, 36); a = 0.40f; }
    else if (id == "smallbrawl") { col = rgb(255, 60, 120); a = 0.34f; }
    if (amount) *amount = a;
    return col;
}

const Color kAmber = rgb(236, 160, 52);  // a disc that has gone missing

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
    fonts_.ui.draw(c, "TWISTED METAL  \xC2\xB7  RECOMPILED", 9 * u_, 48 * u_, 44 * u_ + 32 * u_ * 0.36f + 19 * u_,
                   kMuted, 0.9f * enter, 2.4f * u_);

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

// The part of the width the list has before the card about the picked row.
static constexpr float kCardLeft = 0.5f;

// The card's place; the open settings and pages take the same one.
static Rect card_place(float W, float H, float u) {
    return {W * kCardLeft + 12 * u, 158 * u, W * (1.f - kCardLeft) - 60 * u, H - 158 * u - 74 * u};
}

// What sets each game's vehicles apart on the Mods page.
struct GameLook {
    const char* year;
    Color colour, bright;
};
static const GameLook& look_of(int game) {
    static const GameLook looks[] = {{"1995", rgb(206, 92, 26), rgb(255, 170, 104)},
                                     {"1996", rgb(196, 20, 30), rgb(255, 150, 150)},
                                     {"1998", rgb(78, 142, 44), rgb(178, 226, 142)},
                                     {"1999", rgb(126, 66, 190), rgb(208, 172, 255)},
                                     {"2001", rgb(24, 128, 190), rgb(150, 214, 255)}};
    return looks[std::clamp(game, 0, 4)];
}

void Scene::draw_xmb(Canvas& c, const Model& m, const SceneState& s, float enter) {
    const float W = float(c.width()), H = float(c.height());
    const bool still = m.reduce_motion();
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
    const std::vector<Item> items = m.items(shown);
    const float at = m.item_at(shown);
    bool any_disc = false;
    for (const GameSlot& g : m.games()) any_disc = any_disc || !g.disc.empty();
    const float columnX = 96 * u_ + (float(shown) - catAt) * 60 * u_ + slide * 0.6f;
    const Rect place = card_place(W, H, u_);
    const float panelLeft = std::min(place.x, W - (400.f * u_ + 40.f * u_) * m.panel_open());
    // The list scrolls inside its own space, keeping the picked row in view.
    const std::vector<std::string> tabs = m.tabs(shown);
    const float listTop = 158 * u_, listH = H - 74 * u_ - listTop, step = 48 * u_, wide = 14 * u_;
    const float content = float(items.size()) * step + 2 * wide;
    const float scroll = std::clamp(at * step + wide + step * 0.5f - listH * 0.5f, 0.f, std::max(0.f, content - listH));
    const auto item_y = [&](float off) {
        return listTop - scroll + (off + at + 0.5f) * step + wide * (1.f + std::clamp(off, -1.f, 1.f));
    };
    // The tabs, over the list.
    if (!tabs.empty()) {
        float tx = 48 * u_;
        const float px = 13.5f * u_, th = 30 * u_, ty = 112 * u_;
        for (int t = 0; t < int(tabs.size()); ++t) {
            const bool open = t == m.tab(shown);
            const float tw = fonts_.ui.width(tabs[size_t(t)], px) + 26 * u_;
            const Rect r{tx, ty, tw, th};
            Hit hit{r, shown, -1, -1, false};
            hit.tab = t;
            add_hit(hit);
            const Color own = shown == Model::kMods ? look_of(t).colour : accent_;  // each game its own
            fill_round_rect(c, r, th * 0.5f, open ? own : rgb(40, 22, 24), columnAlpha * (open ? 0.85f : 0.7f));
            stroke_round_rect(c, r, th * 0.5f, std::max(1.f, u_), open ? rgb(255, 150, 150) : rgb(150, 120, 122),
                              columnAlpha * (open ? 0.7f : 0.35f));
            fonts_.ui.draw(c, tabs[size_t(t)], px, tx + 13 * u_, ty + th * 0.5f + fonts_.ui.ascent(px) * 0.36f, kInk,
                           columnAlpha * (open ? 1.f : 0.72f));
            tx += tw + 8 * u_;
        }
    } else {
        fonts_.title.draw(c, upper(cats[size_t(shown)].name), 26 * u_, 48 * u_, 136 * u_, kInk, columnAlpha * 0.9f, 0.8f * u_);
    }
    if (scroll > 1.f || content - listH - scroll > 1.f) {
        // How far down the list this is.
        const float len = listH * listH / content, y = listTop + scroll / content * listH;
        fill_round_rect(c, {28 * u_, y, 3 * u_, len}, 1.5f * u_, kInk, 0.22f * columnAlpha);
    }
    const Color usual = accent_;
    if (shown == Model::kMods) accent_ = look_of(m.tab(shown)).colour;  // its rows light up in its own colour
    const float listSpeed = still_ ? 0.f : std::clamp(m.item_speed(shown), -30.f, 30.f);
    for (int j = 0; j < int(items.size()); ++j) {
        const Item& it = items[size_t(j)];
        const float off0 = float(j) - at;
        const float focus = std::max(0.f, 1.f - std::fabs(off0));
        // Rows further from the selection lag a little behind a quick move,
        // so the list stretches as it goes and gathers up as it stops.
        const float off = off0 + listSpeed * 0.012f * std::min(std::fabs(off0), 4.f);
        // Left alone for a while, the picked row floats gently.
        const bool picked = j == m.item(shown);
        const float bob = (picked && float_ > 0.f) ? float_ * 2.4f * u_ * (breath(s.time, 0.2f, 23u) - 0.5f) : 0.f;
        const float cy = item_y(off) + bob;
        const float fade_far = clamp01((cy - listTop + 4 * u_) / (22 * u_)) * clamp01((listTop + listH - cy + 4 * u_) / (22 * u_));
        // Items deal in from the left one after another when a category opens.
        // Each row's delay varies a little, as if set down by hand, and each
        // runs just past its place before settling into it.
        const float delay = 0.025f * std::max(0.f, (cy - listTop) / step) +
                            0.018f * hash01(uint32_t(j) * 977u + uint32_t(shown) * 131u + moves_ * 7u);
        const float dealT = still_ ? 1.f : clamp01((float(s.time - category_moved_) - delay) / 0.26f);
        const float deal = ease(dealT);
        // While the menu rests, the rows other than the picked one dim back.
        const float resting = picked ? 1.f : 1.f - 0.4f * rest_;
        const float alpha = columnAlpha * (0.74f + 0.26f * focus) * fade_far * deal * resting;
        if (alpha < 0.02f) continue;
        const float dealX = (1.f - ease_back(dealT)) * -40.f * u_;
        const bool game = it.action == Action::play;
        const float tile = game ? (32.f + 30.f * focus) * u_ : (32.f + 10.f * focus) * u_;
        const float colX = columnX + dealX;
        const float rowLeft = colX - 48 * u_;
        const float rowRight = std::min(panelLeft - 24 * u_, colX + 600 * u_);
        const float rowH = std::max(tile, 46.f * u_) + 14 * u_ * focus;
        // The glass stretches along a quick move and springs back as it lands.
        const float stretch = std::min(1.f, std::fabs(listSpeed) * 0.12f) * focus;
        const float selH = rowH * (1.f + 0.16f * stretch);
        const float lean = std::clamp(listSpeed, -8.f, 8.f) * 0.9f * u_ * focus;
        const Rect selection{rowLeft, cy - selH * 0.5f + lean, std::max(0.f, rowRight - rowLeft), selH};
        if (alpha >= 0.14f) {
            const float hh = std::min(23.f * u_, rowH * 0.5f);
            add_hit({{rowLeft, cy - hh, std::max(0.f, rowRight - rowLeft), 2 * hh}, shown, j, -1, false});
        }
        const float highlight = focus * focus * (3 - 2 * focus) * columnAlpha;
        if (highlight > 0.01f) {
            const float moved = (still_ || j != m.item(shown)) ? 10.f : float(s.time - std::max(item_moved_, category_moved_)) - 0.05f;
            draw_selection(c, selection, highlight, s.time, still, moved < 0.f ? 10.f : moved, press_amount(false));
        }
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
            if (it.action == Action::add_disc && !any_disc && !still_) {
                // With no disc added yet, this row is where to start, so it
                // glows softly, like a light left on.
                const float b = breath(s.time, 0.22f, 77u);
                glow(c, colX, cy, iconSize * 1.3f, accent_, (0.18f + 0.22f * b) * iconAlpha);
            }
            float hop = 0.f;
            if (it.action == Action::surprise && j == m.item(shown) && !still_) {
                // The die gives a little hop as the selection lands on it, as if tossed.
                const float since = float(s.time - std::max(item_moved_, category_moved_));
                if (since >= 0.f && since < 0.55f) hop = std::sin(since / 0.55f * kPi) * 7.f * u_ * (1.f - since / 0.55f * 0.4f);
            }
            draw_icon(c, it.icon, colX, cy - hop, iconSize, kInk, iconAlpha);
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
            cascade_text(c, fonts_.title, title, tpx, textX, tb, tr, heat, a, kInk, rgb(208, 200, 200),
                         current ? since : 10.f);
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
            bool dot = false;
            if (it.action == Action::option) {
                value = it.detail.substr(0, cut);
                if (cut != std::string::npos) body = it.detail.substr(cut + 6);
                // A changed setting lights its chip, so changes stand out.
                lit = Model::changed(m.options()[size_t(it.arg)]);
                // Just after a change, the line under the name says what
                // happened in plain words, then goes back to its description.
                if (current && !still_ && s.time - value_changed_ < 2.4 && s.time >= value_changed_) {
                    std::string v = value;
                    for (size_t d; (d = v.find("  ")) != std::string::npos;) v.erase(d, 1);
                    body = std::string(it.title) + " is now " + v + ".";
                }
            } else if (game) {
                const GameSlot& g = m.games()[size_t(it.arg)];
                if (g.disc.empty()) { value = "Not added"; lit = false; }
                else if (!g.disc_found) { value = "Disc not found"; lit = false; body = "Choose the disc image again"; }
                else {
                    value = "Ready";
                    dot = true;
                    if (cut != std::string::npos) body = it.detail.substr(cut + 6);
                    body += "  \xC2\xB7  " + m.played_text(it.arg);
                }
            } else if (it.action == Action::reset_settings) {
                value = "Reset";
                lit = m.changed_count() > 0;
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
                const float dotW = dot ? 12.f * u_ : 0.f;
                const float titleMid = tb - fonts_.title.ascent(tpx) * 0.42f;
                const Rect chip{rowRight - 18.f * u_ - vw - 2 * padX - dotW, titleMid - chipH * 0.5f, vw + 2 * padX + dotW, chipH};
                if (chip.x > textX + fonts_.title.width(title, tpx, tr) + 20.f * u_) {
                    const float ca = a * focus * settle;
                    // Just after the setting changed: the chip flares and its
                    // new value rolls up into place.
                    const float vage = (current && it.action == Action::option && !still_)
                                           ? float(s.time - value_changed_) : 10.f;
                    const float flare = vage < 0.6f ? (1.f - vage / 0.6f) : 0.f;
                    const float roll = ease(clamp01(vage / 0.32f));
                    const Color rim = lit ? mix(accent_, rgb(255, 140, 140), 0.35f + 0.5f * flare) : rgb(120, 108, 110);
                    if (flare > 0.f) {
                        glow(c, chip.x + chip.w * 0.5f, chip.y + chipH * 0.5f, chip.w * 0.7f, accent_, 0.5f * flare * ca);
                        // A thin ring that grows out from the chip and fades.
                        const float grow = (1.f - flare) * 8.f * u_;
                        stroke_round_rect(c, {chip.x - grow, chip.y - grow, chip.w + 2 * grow, chip.h + 2 * grow},
                                          chipH * 0.5f + grow, 1.2f * u_, rgb(255, 120, 126), 0.8f * flare * ca);
                    }
                    fill_round_rect(c, chip, chipH * 0.5f, rgb(22, 8, 10), 0.55f * ca);
                    fill_round_rect(c, {chip.x, chip.y, chip.w, chip.h * 0.5f}, chipH * 0.5f, rgb(255, 255, 255), 0.04f * ca);
                    stroke_round_rect(c, chip, chipH * 0.5f, 1.f * u_, rim, 0.7f * ca);
                    if (dotW > 0.f) {
                        const float bx = chip.x + padX + 3.f * u_, by = chip.y + chipH * 0.5f;
                        const float pulse = still_ ? 1.f : 0.65f + 0.35f * breath(s.time, 0.26f, 5u);
                        glow(c, bx, by, 8.f * u_, accent_, 0.45f * pulse * ca);
                        fill_circle(c, bx, by, 3.f * u_, rgb(255, 110, 116), ca);
                    }
                    const float vb = chip.y + chipH * 0.5f + fonts_.body.ascent(vpx) * 0.36f + (1.f - roll) * 10.f * u_;
                    if (roll < 1.f) c.set_clip(chip);
                    fonts_.body.draw(c, value, vpx, chip.x + padX + dotW, vb, lit ? kInk : rgb(200, 190, 192),
                                     0.95f * ca * roll);
                    if (roll < 1.f) c.reset_clip();
                    if (it.action == Action::open_folder && Folder(it.arg) == Folder::memcards)
                        for (const GameSlot& g : m.games()) {
                            if (it.title != g.title) continue;
                            // The game's two memory cards beside the chip, lit
                            // for each one in use, dealt in one after the other.
                            for (int k = 0; k < 2; ++k) {
                                const float cw = 12.f * u_, chh = 16.f * u_;
                                const float in = still_ ? 1.f : ease_back(clamp01((since - 0.12f - 0.08f * float(k)) / 0.3f));
                                const Rect card{chip.x - 12.f * u_ - float(2 - k) * (cw + 4.f * u_) + 4.f * u_,
                                                chip.y + (chipH - chh) * 0.5f + (1.f - in) * 8.f * u_, cw, chh};
                                const bool used = k < g.cards;
                                const float aa = ca * clamp01(in);
                                if (used) {
                                    glow(c, card.x + cw * 0.5f, card.y + chh * 0.5f, cw, game_colour(g.id), 0.25f * aa);
                                    fill_round_rect(c, card, 2.f * u_, mix(game_colour(g.id), kInk, 0.2f), 0.8f * aa);
                                }
                                stroke_round_rect(c, card, 2.f * u_, std::max(1.f, 1.f * u_), used ? kInk : rgb(150, 140, 142),
                                                  (used ? 0.55f : 0.65f) * aa);
                                line(c, card.x + cw * 0.62f, card.y + 0.6f * u_, card.x + cw - 0.6f * u_, card.y + chh * 0.28f,
                                     std::max(1.f, 1.f * u_), rgb(0, 0, 0), 0.5f * aa);
                            }
                        }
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
            // Games still waiting for their disc sit back a little, so the
            // ready ones stand out.
            const bool waiting = game && m.games()[size_t(it.arg)].disc.empty();
            f.draw(c, title, ipx, textX, base, waiting ? rgb(176, 166, 168) : rgb(226, 220, 220), alpha * (waiting ? 0.8f : 1.f),
                   tr);
            // A setting shows its current choice at the right of its row, the
            // way the XMB does, and a game says when its disc is missing.
            std::string value;
            bool warm = false;
            // What sits just left of the value: a game's state as a small dot
            // in its own colour, or a game's two memory cards.
            int mark = 0;  // 1 game dot, 2 memory cards
            const GameSlot* slot = nullptr;
            if (game) { slot = &m.games()[size_t(it.arg)]; mark = 1; }
            else if (it.action == Action::open_folder && Folder(it.arg) == Folder::memcards)
                for (const GameSlot& g : m.games())
                    if (it.title == g.title) { slot = &g; mark = 2; }
            if (it.action == Action::option) {
                value = it.detail.substr(0, it.detail.find("  \xC2\xB7  "));
                warm = Model::changed(m.options()[size_t(it.arg)]);
            } else if (it.action == Action::reset_settings) {
                const int n = m.changed_count();
                if (n > 0) value = std::to_string(n) + " changed";
                warm = n > 0;
            } else if (it.action == Action::open_folder && Folder(it.arg) == Folder::memcards) {
                // A game's saves: when it last saved, or that it has none yet.
                const size_t at = it.detail.find("saved ");
                value = at != std::string::npos               ? it.detail.substr(at)
                        : it.detail.rfind("No saves", 0) == 0 ? std::string("No saves yet")
                                                              : std::string("Open folder");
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
                else value = g.last_played > 0 ? "Played " + Model::ago(m.now(), g.last_played) : "Not played yet";
            }
            if (!value.empty()) {
                const float vpx = 13.5f * u_;
                const float vx = rowRight - 22.f * u_ - fonts_.body.width(value, vpx, 0.f);
                if (vx > textX + f.width(title, ipx, tr) + 28.f * u_) {
                    const float vb = cy + fonts_.body.ascent(vpx) * 0.36f;
                    if (mark == 1 && slot) {
                        // Ready games wear their own colour; an empty slot is a
                        // hollow ring, and a lost disc is amber.
                        const float mx = vx - 10.f * u_, my = cy;
                        if (slot->disc.empty()) {
                            stroke_circle(c, mx, my, 3.f * u_, std::max(1.f, 1.f * u_), rgb(150, 140, 142), 0.7f * alpha);
                        } else {
                            const Color col = slot->disc_found ? game_colour(slot->id) : kAmber;
                            glow(c, mx, my, 7.f * u_, col, 0.3f * alpha);
                            fill_circle(c, mx, my, 2.8f * u_, mix(col, kInk, 0.25f), 0.9f * alpha);
                        }
                    } else if (mark == 2 && slot) {
                        // Two small memory cards, lit for each one in use.
                        for (int k = 0; k < 2; ++k) {
                            const float cw = 8.f * u_, ch = 11.f * u_;
                            const Rect card{vx - 12.f * u_ - float(2 - k) * (cw + 3.f * u_) + 3.f * u_, cy - ch * 0.5f, cw, ch};
                            const bool used = k < slot->cards;
                            if (used) fill_round_rect(c, card, 1.6f * u_, mix(game_colour(slot->id), kInk, 0.2f), 0.75f * alpha);
                            stroke_round_rect(c, card, 1.6f * u_, std::max(1.f, 0.9f * u_),
                                              used ? kInk : rgb(150, 140, 142), (used ? 0.5f : 0.6f) * alpha);
                            // The card's notched corner.
                            line(c, card.x + cw * 0.62f, card.y + 0.5f * u_, card.x + cw - 0.5f * u_, card.y + ch * 0.28f,
                                 std::max(1.f, 0.9f * u_), rgb(0, 0, 0), 0.5f * alpha);
                        }
                    }
                    fonts_.body.draw(c, value, vpx, vx, vb, warm ? rgb(236, 196, 198) : rgb(196, 182, 184),
                                     alpha * (warm ? 0.86f : 0.72f));
                }
            }
        }
    }
    accent_ = usual;
    if (s.vehicle && m.category() == Model::kMods) draw_vehicle(c, m, s, enter);
    else draw_detail(c, m, columnAlpha);
    draw_panel(c, m, s, enter);
}

// A controller face button: a dark round cap with its symbol in the colour the
// console gave it. kind: 1 cross, 2 circle, 3 square, 4 triangle.
static void pad_button(Canvas& c, int kind, float bx, float cy, float r, float u, float alpha) {
    fill_circle(c, bx, cy + 1.5f * u, r, rgb(0, 0, 0), 0.35f * alpha);
    c.shade(
        {bx - r - 1, cy - r - 1, 2 * r + 2, 2 * r + 2}, [&](float px, float py) { return sd_circle(px, py, bx, cy, r); },
        [&](float, float py, float& a) {
            const float v = clamp01((py - (cy - r)) / (2 * r));
            a *= alpha * 0.82f;
            return mix(rgb(62, 50, 52), rgb(22, 17, 18), v);
        });
    stroke_circle(c, bx, cy, r, std::max(1.f, 0.9f * u), rgb(236, 220, 222), 0.4f * alpha);
    const float k = r * 0.4f, lw = std::max(1.f, r * 0.17f);
    switch (kind) {
    case 1:
        line(c, bx - k, cy - k, bx + k, cy + k, lw, rgb(150, 190, 255), alpha);
        line(c, bx - k, cy + k, bx + k, cy - k, lw, rgb(150, 190, 255), alpha);
        break;
    case 2: stroke_circle(c, bx, cy, r * 0.44f, lw, rgb(255, 120, 120), alpha); break;
    case 3:
        stroke_round_rect(c, {bx - k, cy - k, 2 * k, 2 * k}, r * 0.06f, lw, rgb(240, 150, 210), alpha);
        break;
    default: {
        const float t = r * 0.5f;
        const float pts[6] = {bx, cy - t, bx + t * 0.87f, cy + t * 0.5f, bx - t * 0.87f, cy + t * 0.5f};
        for (int i = 0; i < 3; ++i) {
            const int j = (i + 1) % 3;
            line(c, pts[i * 2], pts[i * 2 + 1], pts[j * 2], pts[j * 2 + 1], lw, rgb(110, 230, 190), alpha);
        }
        break;
    }
    }
}

// The face button a line of a controls page is about, or 0.
static int pad_kind(const std::string& label) {
    if (label.rfind("Cross", 0) == 0) return 1;
    if (label.rfind("Circle", 0) == 0) return 2;
    if (label.rfind("Square", 0) == 0) return 3;
    if (label.rfind("Triangle", 0) == 0) return 4;
    return 0;
}

// A pane of dark glass with a soft shadow under it, a faint sheen across the
// top and a thin lit edge, shared by the side panel and the progress card.
static void glass_panel(Canvas& c, Rect panel, float radius, float u_, float alpha) {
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
}

// The panel that opens on the right for a setting's choices or an info page.
// What the picked row is about: a setting's choices, a game's disc and saves,
// how ranked play works. It gives way to the panel when that opens.
void Scene::draw_detail(Canvas& c, const Model& m, float shown) {
    const float alpha = shown * (1.f - clamp01(m.panel_open()));
    if (alpha <= 0.01f) return;
    const Model::Detail d = m.detail();
    if (d.title.empty()) return;
    Rect card = card_place(float(c.width()), float(c.height()), u_);
    const float pad = 24 * u_, x = card.x + pad, w = card.w - 2 * pad, end = card.y + card.h - 16 * u_;
    {
        // Only as tall as what it says.
        float need = 24 * u_ + fonts_.title.ascent(28 * u_) + 46 * u_ + 21 * u_ * float(wrap(fonts_.body, d.about, 15 * u_, w).size());
        need += 38 * u_ * float(d.choices.size());
        if (d.choices.empty())
            for (const InfoLine& l : d.lines)
                need += 11 * u_ + 20 * u_ * float(wrap(fonts_.ui, l.value, 14.5f * u_, w - (l.label.empty() ? 0.f : 112 * u_)).size());
        card.h = std::min(card.h, need + 22 * u_);
    }
    glass_panel(c, card, 14 * u_, u_, alpha * 0.9f);
    float y = card.y + 24 * u_ + fonts_.title.ascent(28 * u_);
    fonts_.title.draw(c, ellipsize(fonts_.title, upper(d.title), 28 * u_, w * 0.94f), 28 * u_, x, y, kInk, alpha, 0.6f * u_);
    y += 30 * u_;
    for (const std::string& l : wrap(fonts_.body, d.about, 15 * u_, w)) {
        fonts_.body.draw(c, l, 15 * u_, x, y, kWarm, alpha * 0.92f);
        y += 21 * u_;
    }
    if (d.choices.empty() && d.lines.empty()) return;
    y += 6 * u_;
    line(c, x, y, x + w, y, std::max(1.f, u_), rgb(220, 200, 204), 0.16f * alpha);
    y += 10 * u_;
    if (!d.choices.empty()) {
        const float rh = std::min(38 * u_, (end - y) / float(d.choices.size()));
        const float px = std::min(16 * u_, rh * 0.46f);
        for (int i = 0; i < int(d.choices.size()); ++i) {
            const bool on = i == d.current;
            const float cy = y + rh * 0.5f, base = cy + fonts_.ui.ascent(px) * 0.36f;
            if (on) fill_round_rect(c, {x - 10 * u_, y + 2 * u_, w + 20 * u_, rh - 4 * u_}, 8 * u_, accent_, 0.26f * alpha);
            stroke_circle(c, x + 7 * u_, cy, 6 * u_, std::max(1.f, 1.3f * u_), on ? kInk : rgb(150, 136, 138), 0.8f * alpha);
            if (on) fill_circle(c, x + 7 * u_, cy, 3 * u_, kInk, alpha);
            std::string text = d.choices[size_t(i)];
            for (size_t k; (k = text.find("  ")) != std::string::npos;) text.erase(k, 1);
            fonts_.ui.draw(c, ellipsize(fonts_.ui, text, px, w - 110 * u_), px, x + 26 * u_, base, kInk, alpha * (on ? 1.f : 0.72f));
            if (i == d.usual) {
                const float tw = fonts_.body.width("Default", 12.5f * u_);
                fonts_.body.draw(c, "Default", 12.5f * u_, x + w - tw, base, kWarm, alpha * 0.55f);
            }
            y += rh;
        }
        return;
    }
    const float px = 14.5f * u_, label = 112 * u_;
    for (const InfoLine& l : d.lines) {
        const float in = l.label.empty() ? 0.f : label;
        const std::vector<std::string> text = wrap(fonts_.ui, l.value, px, w - in);
        if (y + 24 * u_ > end) break;
        fonts_.body.draw(c, l.label, 13.5f * u_, x, y + 17 * u_, kWarm, alpha * 0.62f);
        for (const std::string& t : text) {
            if (y + 20 * u_ > end) break;
            fonts_.ui.draw(c, t, px, x + in, y + 17 * u_, kInk, alpha * 0.95f);
            y += 20 * u_;
        }
        y += 11 * u_;
    }
}

// The ground each game's vehicles stand on: a road, a city from above, a ring
// of light, a checkered floor, a playroom rug.
void Scene::draw_stage(Canvas& c, Rect f, int game, float time, float alpha) {
    const GameLook& look = look_of(game);
    const float cx = f.x + f.w * 0.5f, rx = f.w * 0.5f, ry = f.h * 0.5f, cy = f.y + ry;
    const float spin = still_ ? 0.f : time * 0.9f;
    for (int y = std::max(c.clip_y0(), int(f.y)); y < std::min(c.clip_y1(), int(f.y + f.h)); ++y)
        for (int x = std::max(c.clip_x0(), int(f.x)); x < std::min(c.clip_x1(), int(f.x + f.w)); ++x) {
            // Where this point is on a round floor seen from low down.
            const float px = (float(x) + 0.5f - cx) / rx, py = (float(y) + 0.5f - cy) / ry, d = std::sqrt(px * px + py * py);
            if (d >= 1.f) continue;
            const float u = px * std::cos(spin) + py * std::sin(spin), v = py * std::cos(spin) - px * std::sin(spin);
            const float edge = clamp01((1.f - d) * 5.f);
            float a = 0.10f, lit = 0;
            switch (game) {
            case 0: a = std::fabs(u) < 0.42f ? 0.26f : 0.08f;
                lit = std::fabs(u) < 0.03f && std::fmod(v + 2.f, 0.4f) < 0.24f ? 1.f : 0.f; break;
            case 1: lit = std::min(std::fmod(u + 2.f, 0.25f), std::fmod(v + 2.f, 0.25f)) < 0.03f ? 0.55f : 0.f; break;
            case 2: lit = std::fabs(d - 0.9f) < 0.035f || std::fabs(d - 0.62f) < 0.012f ? 0.9f : 0.f; break;
            case 3: lit = (int(std::floor(u * 5.f)) + int(std::floor(v * 5.f))) & 1 ? 0.34f : 0.f; break;
            default: {
                const float gx = std::fmod(u + 2.f, 0.25f) - 0.125f, gy = std::fmod(v + 2.f, 0.25f) - 0.125f;
                lit = gx * gx + gy * gy < 0.0022f ? 0.8f : 0.f;
            }
            }
            c.put(x, y, mix(look.colour, look.bright, lit), alpha * edge * std::max(a, lit * 0.5f));
        }
}

// How high a number is among the game's vehicles, drawn the way that game
// would: a bar, blocks, bullets, diamonds or beads.
void Scene::draw_meter(Canvas& c, Rect bar, int game, float share, bool changed, float alpha) {
    const GameLook& look = look_of(game);
    const Color on = changed ? rgb(255, 196, 84) : mix(look.colour, look.bright, 0.3f);
    if (game == 0) {
        fill_round_rect(c, bar, bar.h / 2, kInk, alpha * 0.13f);
        fill_round_rect(c, {bar.x, bar.y, std::max(bar.h, bar.w * share), bar.h}, bar.h / 2, on, alpha * 0.95f);
        return;
    }
    const int n = game == 1 ? 12 : game == 2 ? 20 : 14;
    const float step = bar.w / float(n), mid = bar.y + bar.h / 2;
    for (int i = 0; i < n; ++i) {
        const float fill = clamp01(share * float(n) - float(i)), x = bar.x + step * float(i);
        const Color ink = mix(kInk, on, fill > 0 ? 1.f : 0.f);
        const float a = alpha * (0.13f + 0.82f * fill);
        if (game == 1) {
            fill_round_rect(c, {x, bar.y, step - 2 * u_, bar.h}, 1.f * u_, ink, a);
        } else if (game == 2) {
            fill_round_rect(c, {x, mid - bar.h, step * 0.55f, bar.h * 2}, step * 0.27f, ink, a);
        } else {
            const float r = std::min(step * 0.4f, bar.h * 1.05f);
            if (game == 4) fill_circle(c, x + step / 2, mid, r, ink, a);
            else
                c.shade({x, mid - r, step, 2 * r},
                        [&](float px, float py) { return (std::fabs(px - x - step / 2) + std::fabs(py - mid) - r) * 0.7f; },
                        [&](float, float, float& k) { k *= a; return ink; });
        }
    }
}

void Scene::draw_vehicle(Canvas& c, const Model& m, const SceneState& s, float enter) {
    const VehicleCard& v = *s.vehicle;
    const float alpha = enter * clamp01(1.f - 2.f * std::fabs(m.category_at() - float(Model::kMods))) *
                        (1.f - clamp01(m.panel_open()));
    if (alpha <= 0.01f) return;
    const Rect card = card_place(float(c.width()), float(c.height()), u_);
    glass_panel(c, card, 14 * u_, u_, alpha * 0.9f);
    const float pad = 18 * u_, statW = std::min(232 * u_, card.w * 0.44f);
    const GameLook& look = look_of(v.game);
    if (!v.page) {
        fonts_.display.draw(c, ellipsize(fonts_.display, v.name, 28 * u_, card.w - statW - 3 * pad), 28 * u_, card.x + pad,
                            card.y + 40 * u_, kInk, alpha, 1.f * u_);
        // The game it is from, over its numbers.
        const std::string from = v.game >= 0 && v.game < int(m.games().size()) ? upper(m.tabs(Model::kMods)[size_t(v.game)]) : "";
        const Rect tag{card.x + card.w - pad - statW, card.y + 18 * u_, statW, 28 * u_};
        fill_round_rect(c, tag, 6 * u_, look.colour, alpha * 0.92f);
        const float px = 13 * u_, yw = fonts_.ui.width(look.year, px);
        fonts_.ui.draw(c, ellipsize(fonts_.ui, from, px, statW - yw - 30 * u_), px, tag.x + 10 * u_, tag.y + 18.5f * u_, kInk, alpha);
        fonts_.ui.draw(c, look.year, px, tag.x + tag.w - yw - 10 * u_, tag.y + 18.5f * u_, kInk, alpha * 0.75f);
    }
    // The picture, in what is left of the stats.
    const Rect pic = v.page ? Rect{card.x + 8 * u_, card.y + 8 * u_, card.w - 16 * u_, card.h - 16 * u_}
                            : Rect{card.x + pad, card.y + 48 * u_, card.w - statW - 3 * pad, card.h - 62 * u_};
    if (v.pixels.empty() || v.width <= 0 || v.height <= 0) {
        float y = pic.y + pic.h * 0.45f;
        for (const std::string& l : wrap(fonts_.body, v.note, 14 * u_, pic.w)) {
            fonts_.body.draw(c, l, 14 * u_, pic.x, y, kInk, alpha * 0.7f);
            y += 20 * u_;
        }
    } else {
        const float k = std::min(pic.w / float(v.width), pic.h / float(v.height));
        const float w = float(v.width) * k, h = float(v.height) * k, x0 = pic.x + (pic.w - w) / 2, y0 = pic.y + (pic.h - h) / 2;
        if (!v.page) {
            const float fh = w * 0.34f;
            draw_stage(c, {x0, y0 + h * 0.72f - fh / 2, w, fh}, v.game, float(std::fmod(s.time, 6283.0)), alpha);
        }
        for (int y = std::max(c.clip_y0(), int(y0)); y < std::min(c.clip_y1(), int(y0 + h)); ++y)
            for (int x = std::max(c.clip_x0(), int(x0)); x < std::min(c.clip_x1(), int(x0 + w)); ++x) {
                const int sx = std::clamp(int((float(x) + 0.5f - x0) / k), 0, v.width - 1),
                          sy = std::clamp(int((float(y) + 0.5f - y0) / k), 0, v.height - 1);
                const uint32_t p = v.pixels[size_t(sy) * size_t(v.width) + size_t(sx)];
                c.put(x, y, rgb(int(p & 255), int(p >> 8 & 255), int(p >> 16 & 255)), alpha * float(p >> 24) / 255.f);
            }
    }
    if (v.page) return;
    // Its numbers, down the right side.
    const float sx = card.x + card.w - pad - statW, room = card.h - 72 * u_;
    const float line_h = std::min(38 * u_, room / float(std::max<size_t>(1, v.stats.size())));
    float y = card.y + 62 * u_;
    if (v.stats.empty()) fonts_.body.draw(c, "No numbers for this one", 13.5f * u_, sx, y + 12 * u_, kInk, alpha * 0.7f);
    const int tuning = m.tune_row();
    if (tuning >= 0) {
        Hit whole{card, -1, -1, -1, true};
        add_hit(whole);
    }
    for (size_t row = 0; row < v.stats.size(); ++row) {
        const VehicleCard::Stat& t = v.stats[row];
        const Rect all{sx - 14 * u_, y - line_h * 0.12f, statW + 28 * u_, line_h * 0.98f};
        for (int side = 0; side < 2; ++side) {  // left half: less, right half: more
            Hit hit{{all.x + float(side) * all.w / 2, all.y, all.w / 2, all.h}, -1, -1, -1, false};
            hit.number = int(row);
            hit.steps = side ? 1 : -1;
            add_hit(hit);
        }
        if (int(row) == tuning) {
            fill_round_rect(c, all, 7 * u_, look.colour, alpha * 0.45f);
            stroke_round_rect(c, all, 7 * u_, std::max(1.f, u_), look.bright, alpha * 0.8f);
            for (int side = 0; side < 2; ++side) {
                const float ax = side ? all.x + all.w - 4.5f * u_ : all.x + 4.5f * u_, ay = all.y + all.h / 2, dir = side ? -1.f : 1.f;
                for (int i = -1; i <= 1; i += 2) line(c, ax, ay, ax + dir * 4 * u_, ay + float(i) * 5 * u_, 1.8f * u_, kInk, alpha);
            }
        }
        const float px = std::min(13.5f * u_, line_h * 0.44f);
        const Color ink = t.changed ? rgb(255, 196, 84) : kInk;
        const float vw = fonts_.ui.width(t.value, px);
        fonts_.body.draw(c, ellipsize(fonts_.body, t.label, px, statW - vw - 10 * u_), px, sx, y + px, kInk, alpha * 0.8f);
        fonts_.ui.draw(c, t.value, px, sx + statW - vw, y + px, ink, alpha);
        const Rect bar{sx, y + px + line_h * 0.17f, statW, std::max(2.f, line_h * 0.11f)};
        draw_meter(c, bar, v.game, t.share, t.changed, alpha);
        y += line_h;
    }
}

void Scene::draw_panel(Canvas& c, const Model& m, const SceneState& s, float enter) {
    const float open = m.panel_open();
    if (open <= 0.01f) return;
    const float W = float(c.width()), H = float(c.height());
    const Rect place = card_place(W, H, u_);
    const bool narrow = (m.panel() != Model::Panel::none ? m.panel() : last_panel_) == Model::Panel::menu;
    const float pw = narrow ? 400 * u_ : place.w;
    // The spring can carry the panel a little past its place as it lands.
    const float px = W - 48 * u_ - pw + (1.f - (open < 1.f ? ease(open) : open)) * 60.f * u_;
    const float alpha = ease(open) * enter;
    // While closing, keep drawing what was open.
    const Model::Panel kind = m.panel() != Model::Panel::none ? m.panel() : last_panel_;
    std::string title, about;
    std::vector<std::string> choices;
    std::vector<InfoLine> lines;
    int current = -1;
    const bool show_menu = kind == Model::Panel::menu;
    const bool show_options = kind == Model::Panel::options || show_menu;
    if (show_menu) {
        title = m.menu_title();
        for (const MenuEntry& e : m.menu()) choices.push_back(e.label);
    } else if (show_options) {
        const Option& o = m.options()[size_t(m.panel_option())];
        title = o.title;
        about = o.about;
        for (auto& ch : o.choices) choices.push_back(ch.first);
        current = o.value;
    } else {
        title = m.info_heading();
        lines = m.info(m.panel_info());
        if (m.panel_info() == InfoKind::keyboard)
            about = "Press a key to try it: it lights up here. Esc closes this page.";
        else if (m.panel_info() == InfoKind::gamepad)
            about = "Press a button to try it: it lights up here. Circle closes this page.";
        else if (m.panel_info() == InfoKind::lobby)
            about = "Each match opens the game; this page comes back after it. Back leaves the lobby.";
    }
    const float pad = 22 * u_;
    const float apx = 13.5f * u_, aline = 18 * u_;
    const std::vector<std::string> about_lines =
        about.empty() ? std::vector<std::string>{} : wrap(fonts_.body, about, apx, pw - 2 * pad);
    const float rowH = show_options ? 38 * u_ : 32 * u_;
    const int rows = show_options ? int(choices.size()) : int(lines.size());
    const float header = 54 * u_ + float(about_lines.size()) * aline;
    // Info values that don't fit run onto a second line rather than being cut.
    const float info_vpx = 14.5f * u_, info_line = 19.f * u_;
    std::vector<std::vector<std::string>> info_text(lines.size());
    float extra = 0.f;
    if (!show_options)
        for (size_t i = 0; i < lines.size(); ++i) {
            const bool plain = m.panel_info() != InfoKind::keyboard &&
                               !(m.panel_info() == InfoKind::about && lines[i].label == "Games");
            if (!plain) continue;
            // Online rows without a label use the label's column too.
            const float label_room = lines[i].label.empty() && online_page(m.panel_info()) ? 0.f : 104 * u_;
            const float room = pw - 2 * pad - label_room - (pad_kind(lines[i].label) ? 26.f * u_ : 0.f) - 14.f * u_;
            std::vector<std::string> w = wrap(fonts_.ui, lines[i].value, info_vpx, room);
            if (w.size() > 2) {
                std::string rest = w[1];
                for (size_t k = 2; k < w.size(); ++k) rest += " " + w[k];
                w.resize(2);
                w[1] = ellipsize(fonts_.ui, rest, info_vpx, room);
            }
            if (w.empty()) w.push_back(lines[i].value);
            extra += float(w.size() - 1) * info_line;
            info_text[i] = std::move(w);
        }
    float ph = header + float(rows) * rowH + extra + 18 * u_;
    const float maxH = place.h;
    ph = std::min(ph, maxH);
    const float py = place.y;
    const Rect panel{px, py, pw, ph};
    const float radius = 14 * u_;
    add_hit({panel, -1, -1, -1, true});
    // Shadow, glass and edge.
    glass_panel(c, panel, radius, u_, alpha);
    // A line of the menu's colour draws along the top edge as it opens.
    const float opened = still_ ? 10.f : float(s.time - panel_opened_);
    {
        const float grow = ease(clamp01((opened - 0.05f) / 0.45f));
        const float lw = (pw - 2 * radius) * grow;
        if (lw > 1.f) {
            const float ly = panel.y + 1.2f * u_;
            glow(c, panel.x + radius + lw, ly, 10.f * u_, accent_, 0.5f * alpha * (1.f - grow * 0.6f));
            fill_round_rect(c, {panel.x + radius, ly - 0.8f * u_, lw, 1.6f * u_}, 0.8f * u_,
                            mix(accent_, rgb(255, 150, 150), 0.3f), 0.8f * alpha);
        }
    }
    // Header, written in letter by letter.
    const float tx = panel.x + pad;
    const float tpx = 24 * u_;
    const std::string head = ellipsize(fonts_.title, upper(title), tpx, pw - 2 * pad);
    cascade_text(c, fonts_.title, head, tpx, tx, panel.y + 20 * u_ + fonts_.title.ascent(tpx), 0.6f * u_, 0, alpha, kInk,
                 rgb(208, 200, 200), opened - 0.06f);
    float y = panel.y + 52 * u_;
    for (const std::string& l : about_lines) {
        fonts_.body.draw(c, l, apx, tx, y + fonts_.body.ascent(apx) - 3 * u_, kWarm, alpha * 0.85f);
        y += aline;
    }
    line(c, tx, y + 4 * u_, panel.x + pw - pad, y + 4 * u_, 1.f * u_, rgb(220, 200, 204), 0.16f * alpha);
    y += 10 * u_;
    const float list_top = y, list_h = std::max(0.f, panel.y + panel.h - y - 8 * u_);
    // Long lists scroll to keep the choice in view.
    float scroll = 0;
    const float content = float(rows) * rowH;
    const float choice_at = show_menu ? m.menu_choice_at() : m.panel_choice_at();
    if (show_options && content > list_h + 0.5f)
        scroll = std::clamp(choice_at * rowH - (list_h - rowH) * 0.5f, 0.f, content - list_h);
    c.set_clip({panel.x, list_top, panel.w, list_h});
    y -= scroll;
    if (show_options) {
        const float sel_y = y + choice_at * rowH;
        draw_selection(c, {panel.x + 8 * u_, sel_y + 3 * u_, pw - 22 * u_, rowH - 6 * u_}, alpha, s.time,
                       m.reduce_motion(), 10.f, press_amount(true));
        for (int i = 0; i < rows; ++i) {
            const float ry = y + float(i) * rowH;
            if (ry + rowH > list_top && ry < list_top + list_h) {
                const float t0 = std::max(ry, list_top), t1 = std::min(ry + rowH, list_top + list_h);
                add_hit({{panel.x, t0, pw, t1 - t0}, -1, -1, i, true});
            }
            const float focus = std::max(0.f, 1.f - std::fabs(float(i) - choice_at));
            // Rows deal in from the right, one after another, as the panel opens.
            const float dealT = still_ ? 1.f
                                       : clamp01((float(s.time - panel_opened_) - 0.08f - 0.045f * float(i) -
                                                  0.016f * hash01(uint32_t(i) * 613u + moves_)) / 0.28f);
            const float deal = ease(dealT);
            const float rx = (1.f - ease_back(dealT)) * 26.f * u_;
            if (show_menu) {
                // An options menu line: its icon, then what it does, in the
                // menu's lighter face. Lines that remove or reset are red.
                const MenuEntry& e = m.menu()[size_t(i)];
                const Color col = e.danger ? rgb(255, 150, 152) : kInk;
                const float la = alpha * deal * (0.66f + 0.34f * focus);
                draw_icon(c, e.icon, tx + 20 * u_ + rx, ry + rowH * 0.5f, 20 * u_, col, la);
                const float lpx = 15.5f * u_;
                const std::string text = ellipsize(fonts_.ui, e.label, lpx, pw - 2 * pad - 50 * u_);
                fonts_.ui.draw(c, text, lpx, tx + 44 * u_ + rx, ry + rowH * 0.5f + fonts_.ui.ascent(lpx) * 0.36f, col, la,
                               0.2f * u_);
                continue;
            }
            const Font& f = fonts_.display;
            const float ipx = 20 * u_;
            const std::string text = ellipsize(f, choices[size_t(i)], ipx, pw - 2 * pad - 30 * u_);
            f.draw(c, text, ipx, tx + 10 * u_ + rx, ry + rowH * 0.5f + f.ascent(ipx) * 0.36f, kInk,
                   alpha * deal * (0.72f + 0.28f * focus), 0.5f * u_);
            if (i == current) {
                // A check mark for the value in use, drawn as if by pen: the
                // short stroke, then the long one.
                const float mx = panel.x + pw - pad - 8 * u_ + rx, my = ry + rowH * 0.5f;
                const float since = still_ ? 10.f : float(s.time - std::max(panel_opened_, value_changed_)) - 0.25f;
                const float k1 = ease(clamp01(since / 0.09f)), k2 = ease(clamp01((since - 0.09f) / 0.16f));
                if (k1 > 0.f)
                    line(c, mx - 6 * u_, my, mx - 6 * u_ + 4 * u_ * k1, my + 4 * u_ * k1, 1.8f * u_, kHot, alpha * deal);
                if (k2 > 0.f)
                    line(c, mx - 2 * u_, my + 4 * u_, mx - 2 * u_ + 8 * u_ * k2, my + 4 * u_ - 9 * u_ * k2, 1.8f * u_, kHot,
                         alpha * deal);
                if (k2 > 0.f && k2 < 1.f) glow(c, mx - 2 * u_ + 8 * u_ * k2, my + 4 * u_ - 9 * u_ * k2, 7 * u_, accent_, 0.6f * alpha);
            }
        }
    } else {
        const float label_w = 104 * u_, lpx = 13.5f * u_, vpx = 14.5f * u_;
        const InfoKind info = m.panel_info();
        // Key caps on the keyboard page take turns to be pressed: one every
        // second or so, working down the page and round again.
        int cap_index = 0;
        int caps_total = 0;
        if (info == InfoKind::keyboard)
            for (const InfoLine& l : lines) {
                if (l.value == "Arrow keys") { caps_total += 4; continue; }
                caps_total += 1;
                for (size_t a = 0; (a = l.value.find("  /  ", a)) != std::string::npos; a += 5) ++caps_total;
            }
        auto lit_of = [&](unsigned bit) {
            for (int b = 0; b < 16; ++b)
                if (bit == (1u << b)) return button_lit_[b];
            return 0.f;
        };
        auto tap = [&](double t, int idx) {
            if (caps_total <= 0 || t < 0.0) return 0.f;
            const double beat = 0.85;
            const double ph = std::fmod(t / beat, double(caps_total));
            const float d = float(ph - double(idx));
            if (d < 0.f || d > 1.f) return 0.f;
            return d < 0.15f ? d / 0.15f : std::max(0.f, 1.f - (d - 0.15f) / 0.45f);
        };
        float row_y = y;
        for (int i = 0; i < rows; ++i) {
            const float ry = row_y;
            const float rh = rowH + (info_text[size_t(i)].empty() ? 0.f : float(info_text[size_t(i)].size() - 1) * info_line);
            row_y += rh;
            const float base = ry + rowH * 0.5f + fonts_.ui.ascent(vpx) * 0.36f;
            const float dealT = still_ ? 1.f
                                       : clamp01((float(s.time - panel_opened_) - 0.08f - 0.035f * float(i) -
                                                  0.016f * hash01(uint32_t(i) * 613u + moves_)) / 0.28f);
            const float deal = ease(dealT);
            const float rx = (1.f - ease_back(dealT)) * 26.f * u_, ra = alpha * deal;
            float lx = tx + rx;
            // A key or button the player is trying lights its whole row.
            float row_lit = 0.f;
            const bool trying = info == InfoKind::keyboard || info == InfoKind::gamepad;
            if (trying)
                for (unsigned b : line_buttons(lines[size_t(i)].label)) row_lit = std::max(row_lit, lit_of(b));
            // Once every key on the row has been tried, a tick is drawn at its
            // end, as if by pen.
            {
                const std::vector<unsigned> bits = !trying ? std::vector<unsigned>{}
                                                           : line_buttons(lines[size_t(i)].label);
                double done = bits.empty() ? -1 : 0;
                for (unsigned b : bits)
                    for (int q = 0; q < 16; ++q)
                        if (b == (1u << q)) done = first_tried_[q] < 0 || done < 0 ? -1 : std::max(done, first_tried_[q]);
                if (done >= 0) {
                    const float mx = panel.x + pw - pad - 8 * u_ + rx, my = ry + rowH * 0.5f;
                    const float since = still_ ? 10.f : float(s.time - done) - 0.12f;
                    const float k1 = ease(clamp01(since / 0.09f)), k2 = ease(clamp01((since - 0.09f) / 0.16f));
                    if (k1 > 0.f)
                        line(c, mx - 6 * u_, my, mx - 6 * u_ + 4 * u_ * k1, my + 4 * u_ * k1, 1.8f * u_, kHot, ra);
                    if (k2 > 0.f)
                        line(c, mx - 2 * u_, my + 4 * u_, mx - 2 * u_ + 8 * u_ * k2, my + 4 * u_ - 9 * u_ * k2, 1.8f * u_,
                             kHot, ra);
                    if (k2 > 0.f && k2 < 1.f)
                        glow(c, mx - 2 * u_ + 8 * u_ * k2, my + 4 * u_ - 9 * u_ * k2, 7 * u_, accent_, 0.6f * ra);
                }
            }
            if (row_lit > 0.01f) {
                const Rect band{tx - 10 * u_ + rx, ry + 3 * u_, panel.x + pw - pad + 10 * u_ - tx, rh - 6 * u_};
                fill_round_rect(c, band, 8 * u_, accent_, 0.24f * row_lit * ra, Blend::screen);
                stroke_round_rect(c, band, 8 * u_, std::max(1.f, 1.f * u_), rgb(255, 140, 140), 0.35f * row_lit * ra);
                if (pad_kind(lines[size_t(i)].label))
                    glow(c, tx + 8 * u_ + rx, ry + rowH * 0.5f, 16 * u_, accent_, 0.7f * row_lit * ra);
            }
            if (const int k = pad_kind(lines[size_t(i)].label)) {
                pad_button(c, k, tx + 8 * u_ + rx, ry + rowH * 0.5f, 8 * u_, u_, ra);
                lx += 22 * u_;
            }
            fonts_.body.draw(c, ellipsize(fonts_.body, lines[size_t(i)].label, lpx, label_w - 8 * u_ - (lx - tx - rx)),
                             lpx, lx, base, kMuted, ra);
            const std::string& value = lines[size_t(i)].value;
            const float vx = tx + (value.size() && lines[size_t(i)].label.empty() && online_page(info) ? 0.f : label_w) + rx;
            if (info == InfoKind::keyboard) {
                // Keys drawn as keys. Every so often one sinks and lights, in
                // turn down the page, as if someone were trying them out.
                std::vector<std::string> keys;
                for (size_t a = 0;;) {
                    const size_t b = value.find("  /  ", a);
                    keys.push_back(value.substr(a, b == std::string::npos ? std::string::npos : b - a));
                    if (b == std::string::npos) break;
                    a = b + 5;
                }
                const bool arrows = value == "Arrow keys";
                const int count = arrows ? 4 : int(keys.size());
                const std::vector<unsigned> keys_of = line_buttons(lines[size_t(i)].label);
                const float ch = 22.f * u_, kpx = 12.5f * u_, cyy = ry + rowH * 0.5f;
                float kx = vx;
                for (int k = 0; k < count; ++k) {
                    const int idx = cap_index++;
                    // Starting from the first key, a moment after the page opens.
                    const bool demo = !still_ && s.time - tried_at_ > 6.0;
                    float pressed = demo ? tap(double(opened) - 0.9, idx) : 0.f;
                    if (size_t(k) < keys_of.size()) pressed = std::max(pressed, lit_of(keys_of[size_t(k)]));
                    const std::string name = arrows ? std::string() : keys[size_t(k)];
                    const float cw = arrows ? ch : std::max(ch, fonts_.ui.width(name, kpx, 0.2f * u_) + 14.f * u_);
                    const Rect cap{kx, cyy - ch * 0.5f + pressed * 1.6f * u_, cw, ch};
                    if (pressed > 0.f) glow(c, cap.x + cw * 0.5f, cap.y + ch * 0.5f, cw * 0.8f, accent_, 0.45f * pressed * ra);
                    key_cap(c, cap, u_, ra);
                    if (pressed > 0.f) {
                        const float r = std::min(cap.h * 0.5f, 6.f * u_);
                        fill_round_rect(c, cap, r, accent_, 0.35f * pressed * ra, Blend::screen);
                        stroke_round_rect(c, cap, r, std::max(1.f, 1.f * u_), rgb(255, 140, 140), 0.7f * pressed * ra);
                    }
                    const Color ink = mix(kInk, rgb(255, 150, 150), pressed);
                    if (arrows) {
                        // Left, up, down, right.
                        static const float dir[4][2] = {{-1, 0}, {0, -1}, {0, 1}, {1, 0}};
                        const float mx = cap.x + cw * 0.5f, my = cap.y + ch * 0.5f, l = 4.5f * u_, lw = 1.4f * u_;
                        const float dx = dir[k][0], dy = dir[k][1];
                        line(c, mx - dx * l, my - dy * l, mx + dx * l, my + dy * l, lw, ink, ra);
                        line(c, mx + dx * l, my + dy * l, mx + dx * l * 0.2f - dy * l * 0.6f, my + dy * l * 0.2f + dx * l * 0.6f,
                             lw, ink, ra);
                        line(c, mx + dx * l, my + dy * l, mx + dx * l * 0.2f + dy * l * 0.6f, my + dy * l * 0.2f - dx * l * 0.6f,
                             lw, ink, ra);
                    } else {
                        fonts_.ui.draw(c, name, kpx, cap.x + (cw - fonts_.ui.width(name, kpx, 0.2f * u_)) * 0.5f,
                                       cap.y + ch * 0.5f + fonts_.ui.ascent(kpx) * 0.38f, ink, ra, 0.2f * u_);
                    }
                    kx += cw + (arrows ? 4.f * u_ : 0.f);
                    if (!arrows && k + 1 < count) {
                        const float sw = fonts_.body.width("/", lpx, 0.f);
                        fonts_.body.draw(c, "/", lpx, kx + 7.f * u_, base, kMuted, ra);
                        kx += sw + 14.f * u_;
                    }
                }
            } else if (info == InfoKind::gamepad && pad_kind(lines[size_t(i)].label)) {
                // Where the button sits on the pad: four dots in a diamond,
                // with this one lit in its colour.
                const int k = pad_kind(lines[size_t(i)].label);
                static const float spot[5][2] = {{0, 0}, {0, 1}, {1, 0}, {-1, 0}, {0, -1}};
                static const Color tint[5] = {rgb(0, 0, 0), rgb(150, 190, 255), rgb(255, 120, 120), rgb(240, 150, 210),
                                              rgb(110, 230, 190)};
                const float dcx = vx + 9.f * u_, dcy = ry + rowH * 0.5f, d = 6.f * u_;
                const float pulse = still_ ? 1.f : 0.7f + 0.3f * breath(s.time, 0.3f, uint32_t(k) * 17u);
                for (int q = 1; q <= 4; ++q) {
                    const float qx = dcx + spot[q][0] * d, qy = dcy + spot[q][1] * d;
                    if (q == k) {
                        glow(c, qx, qy, 7.f * u_, tint[q], 0.5f * pulse * ra);
                        fill_circle(c, qx, qy, 2.6f * u_, tint[q], ra);
                    } else {
                        stroke_circle(c, qx, qy, 2.2f * u_, std::max(1.f, 0.8f * u_), rgb(150, 140, 142), 0.6f * ra);
                    }
                }
                for (size_t q = 0; q < info_text[size_t(i)].size(); ++q)
                    fonts_.ui.draw(c, info_text[size_t(i)][q], vpx, vx + 26.f * u_, base + float(q) * info_line, kInk, ra,
                                   0.3f * u_);
            } else if (info == InfoKind::about && lines[size_t(i)].label == "Games") {
                // The games as their own small tags, each in its colour once its
                // disc is ready, popping in one after another.
                float gx = vx;
                const float th = 20.f * u_, gpx = 11.5f * u_;
                int n = 0;
                for (const GameSlot& g : m.games()) {
                    const float pop = still_ ? 1.f : ease_back(clamp01((opened - 0.3f - 0.06f * float(n++)) / 0.3f));
                    const std::string mark = g.badge;
                    const float tw = std::max(th, fonts_.ui.width(mark, gpx) + 12.f * u_);
                    const float w2 = tw * pop, h2 = th * pop;
                    if (pop > 0.02f) {
                        const Rect tag{gx + (tw - w2) * 0.5f, ry + (rowH - h2) * 0.5f, w2, h2};
                        const Color col = g.disc_found ? scale(game_colour(g.id), 0.75f) : rgb(70, 64, 66);
                        fill_round_rect(c, tag, h2 * 0.5f, col, ra);
                        if (pop > 0.6f)
                            fonts_.ui.draw(c, mark, gpx, gx + (tw - fonts_.ui.width(mark, gpx)) * 0.5f,
                                           ry + rowH * 0.5f + fonts_.ui.ascent(gpx) * 0.38f, kInk, ra);
                    }
                    gx += tw + 5.f * u_;
                }
                fonts_.body.draw(c, "USA", lpx, gx + 3.f * u_, base, kMuted, ra);
            } else {
                for (size_t q = 0; q < info_text[size_t(i)].size(); ++q)
                    fonts_.ui.draw(c, info_text[size_t(i)][q], vpx, vx, base + float(q) * info_line, kInk, ra, 0.3f * u_);
            }
            if (i + 1 < rows)
                line(c, tx, ry + rh, panel.x + pw - pad, ry + rh, 1.f * u_, rgb(236, 220, 222), 0.06f * alpha);
        }
    }
    c.reset_clip();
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
            case Action::info: act = "View"; break;
            case Action::open_folder: act = "Open"; break;
            case Action::self_test: act = "Run"; break;
            case Action::quit: act = "Quit"; break;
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
    const float hpx = 14 * u_;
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
    const bool menu = !panel && m.has_menu();
    if (s.pad_hints) {
        if (m.panel() == Model::Panel::info) hints = {{2, "", "Close"}};
        else if (m.tune_row() >= 0) hints = {{3, "", "Change"}, {0, "L1  R1", "By ten"}, {4, "", "As on the disc"}, {2, "", "Done"}};
        else hints = {{1, "", panel ? "Choose" : act}, {2, "", "Back"}};
        if (menu) hints.insert(hints.begin() + 1, {4, "", "Options"});
        if (!panel && !m.tabs(m.category()).empty()) hints.insert(hints.end() - 1, {0, "L1  R1", "Tab"});
    } else {
        if (m.panel() == Model::Panel::info) hints = {{0, "Esc", "Close"}};
        else if (m.tune_row() >= 0) hints = {{3, "", "Change"}, {0, "Q  W", "By ten"}, {0, "Tab", "As on the disc"}, {0, "Esc", "Done"}};
        else hints = {{0, "Enter", panel ? "Choose" : act}, {0, "Esc", "Back"}};
        if (!panel) hints.insert(hints.begin() + 1, {3, "", "Section"});
        if (!panel && !m.tabs(m.category()).empty()) hints.insert(hints.begin() + 1, {0, "Q  W", "Tab"});
        if (menu) hints.insert(hints.begin() + 1, {0, "Tab", "Options"});
    }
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
    if (s.status.empty() || (s.busy && !s.busy_title.empty())) return;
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
    glass_panel(c, card, 16 * u_, u_, a);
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
        const Color col = game_colour(m.games()[size_t(picked_game)].id, &a);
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
    // The footer's main word, noted here so its roll is timed once a frame.
    const std::string act = m.panel() == Model::Panel::info ? "Close"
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
    glass_panel(c, card, 14.f * u_, u_, a);
    // A line of the game's colour draws itself along the top edge.
    const GameSlot& g = m.games()[size_t(std::max(0, m.last_session_game()))];
    const Color col = game_colour(g.id, nullptr);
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
    prepare(m, s);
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
