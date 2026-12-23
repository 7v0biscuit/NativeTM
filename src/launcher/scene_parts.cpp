// The pieces every page is made of (see scene_parts.h).
#include "scene_parts.h"

namespace nativetm::launcher {

const GameLook& look_of(int game) {
    static const GameLook looks[] = {{"1995", rgb(206, 92, 26), rgb(255, 170, 104), 0.40f},
                                     {"1996", rgb(196, 20, 30), rgb(255, 150, 150), 0.16f},
                                     {"1998", rgb(78, 142, 44), rgb(178, 226, 142), 0.52f},
                                     {"1999", rgb(126, 66, 190), rgb(208, 172, 255), 0.56f},
                                     {"2001", rgb(24, 128, 190), rgb(150, 214, 255), 0.56f}};
    return looks[std::clamp(game, 0, 4)];
}

int game_index(const std::string& id) {
    return id == "tm2" ? 1 : id == "tm3" ? 2 : id == "tm4" ? 3 : id == "smallbrawl" ? 4 : 0;
}

Rect stage_place(float w, float h, float u, bool wide) {
    const float left = w * (wide ? 0.385f : 0.455f) + 14 * u;
    return {left, 152 * u, w - 56 * u - left, h - 152 * u - 72 * u};
}

// A key on the keyboard as a small glass cap, like the rest of the menu.
void key_cap(Canvas& c, Rect cap, float u, float alpha) {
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

// A controller face button: a dark round cap with its symbol in the colour the
// console gave it. kind: 1 cross, 2 circle, 3 square, 4 triangle.
void pad_button(Canvas& c, int kind, float bx, float cy, float r, float u, float alpha) {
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
int pad_kind(const std::string& label) {
    if (label.rfind("Cross", 0) == 0) return 1;
    if (label.rfind("Circle", 0) == 0) return 2;
    if (label.rfind("Square", 0) == 0) return 3;
    if (label.rfind("Triangle", 0) == 0) return 4;
    return 0;
}

// A pane of dark glass with a soft shadow under it, a faint sheen across the
// top and a thin lit edge, shared by the side panel and the progress card.
void glass_panel(Canvas& c, Rect panel, float radius, float u_, float alpha, Color edge) {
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
    c.shade_edge(
        panel, radius + 2 * u_ + 2, [&](float x, float y) { return std::fabs(sd_round_rect(x, y, panel, radius) + 0.5f * u_) - 0.55f * u_; },
        [&](float x, float y, float& a) {
            const float k = clamp01(((x - panel.x) / panel.w + (y - panel.y) / panel.h) * 0.6f);
            a *= alpha * (0.7f - 0.55f * k);
            return mix(edge, rgb(236, 220, 222), k);
        });
}

}  // namespace nativetm::launcher
