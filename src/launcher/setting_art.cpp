// A small moving picture of what a setting does, drawn above its choices.
#include "scene.h"
#include "scene_parts.h"

#include <cstdio>

namespace nativetm::launcher {

bool has_setting_art(const std::string& key) { return key != "rebuild" && key != "updates"; }

namespace {

// A car's wheel, as a shape to show pixels with: 1 inside, 0 outside.
float wheel(float x, float y, float turn) {
    const float d = std::sqrt(x * x + y * y);
    if (d > 1.f) return 0.f;
    if (d > 0.74f) return 1.f;
    if (d < 0.2f) return 1.f;
    float a = std::fmod(std::atan2(y, x) + turn + 12.566f, 1.2566f);
    if (a > 0.6283f) a = 1.2566f - a;
    return d * std::sin(a) < 0.09f ? 1.f : 0.f;
}

// The wheel as the console would sample it, blocks of `block` pixels wide.
void draw_blocks(Canvas& c, float cx, float cy, float r, float block, bool smooth, float turn, Color ink, float alpha) {
    block = std::max(1.f, block);
    const auto at = [&](float bx, float by) { return wheel(((bx + 0.5f) * block) / r, ((by + 0.5f) * block) / r, turn); };
    c.shade(
        {cx - r - block, cy - r - block, 2 * (r + block), 2 * (r + block)}, [](float, float) { return -1.f; },
        [&](float x, float y, float& a) {
            const float bx = (x - cx) / block, by = (y - cy) / block;
            float v;
            if (!smooth) {
                v = at(std::floor(bx), std::floor(by));
            } else {
                const float fx = bx - 0.5f, fy = by - 0.5f, ix = std::floor(fx), iy = std::floor(fy), tx = fx - ix, ty = fy - iy;
                v = (at(ix, iy) * (1 - tx) + at(ix + 1, iy) * tx) * (1 - ty) + (at(ix, iy + 1) * (1 - tx) + at(ix + 1, iy + 1) * tx) * ty;
            }
            a *= v * alpha;
            return ink;
        });
}

void block_car(Canvas& c, float x, float y, float w, Color col, float alpha) {
    const float h = w * 0.34f;
    fill_round_rect(c, {x - w * 0.27f, y - h * 1.5f, w * 0.5f, h}, h * 0.35f, scale(col, 0.7f), alpha);
    fill_round_rect(c, {x - w * 0.5f, y - h, w, h * 0.72f}, h * 0.25f, col, alpha);
    for (float s : {-0.28f, 0.28f}) fill_circle(c, x + s * w, y - h * 0.24f, h * 0.34f, rgb(20, 16, 18), alpha);
}

}  // namespace

// at: the choice shown, sliding from one to the next as it changes.
void Scene::draw_setting_art(Canvas& c, Rect r, const Option& o, float at, double time, float alpha) {
    if (alpha <= 0.01f || r.h < 40 * u_) return;
    const std::string key = o.key;
    const int choice = std::clamp(int(std::lround(at)), 0, int(o.choices.size()) - 1);
    const std::string& value = o.choices[size_t(choice)].second;
    const float t = still_ ? 1.3f : float(std::fmod(time, 6283.0));
    const float mx = r.x + r.w * 0.5f, my = r.y + r.h * 0.5f, line_w = std::max(1.f, 1.3f * u_);
    fill_round_rect(c, r, 10 * u_, rgb(6, 5, 6), 0.62f * alpha);
    stroke_round_rect(c, r, 10 * u_, std::max(1.f, u_), rgb(236, 220, 222), 0.12f * alpha);
    const auto caption = [&](const std::string& s, float x, float y, float a, Color col = kWarm) {
        fonts_.body.draw(c, s, 13 * u_, x - fonts_.body.width(s, 13 * u_) * 0.5f, y, col, a * alpha);
    };
    const auto big = [&](const std::string& s, float x, float y, float px, float a) {
        fonts_.title.draw(c, s, px, x - fonts_.title.width(s, px) * 0.5f, y + fonts_.title.ascent(px) * 0.36f, kInk, a * alpha);
    };
    if (key == "widescreen") {
        // The arena, with cars at the sides that only the wide view reaches.
        const float h = r.h * 0.8f, wide = h * 16 / 9, narrow = h * 4 / 3, k = clamp01(at);
        const Rect view{mx - (narrow + (wide - narrow) * k) * 0.5f, my - h * 0.5f, narrow + (wide - narrow) * k, h};
        fill_round_rect(c, view, 4 * u_, rgb(36, 12, 14), alpha);
        for (int i = -7; i <= 7; ++i) {
            const float x0 = std::clamp(mx + float(i) * wide * 0.05f, view.x, view.x + view.w);
            float x1 = mx + float(i) * wide * 0.16f, y1 = view.y + h;
            const float edge = x1 < view.x ? view.x : x1 > view.x + view.w ? view.x + view.w : x1;
            if (edge != x1) y1 = my + (y1 - my) * (edge - x0) / (x1 - x0), x1 = edge;
            if (y1 > my) line(c, x0, my, x1, y1, line_w, kAccent, 0.55f * alpha);
        }
        for (int i = 0; i < 4; ++i) {
            const float y = my + h * 0.5f * float(i * i) / 9.f;
            line(c, view.x, y, view.x + view.w, y, line_w, kAccent, 0.5f * alpha);
        }
        const float sway = std::sin(t * 0.8f) * 4 * u_;
        block_car(c, mx + sway, view.y + h * 0.86f, h * 0.44f, rgb(236, 226, 224), alpha);
        for (float s : {-1.f, 1.f}) block_car(c, mx + s * wide * 0.425f, view.y + h * 0.72f, h * 0.24f, rgb(255, 150, 90), alpha * clamp01(k * 2.f - 1.f));
        stroke_round_rect(c, view, 4 * u_, 2 * u_, kInk, 0.8f * alpha);
        caption(k > 0.5f ? "16:9" : "4:3", r.x + 30 * u_, r.y + r.h - 12 * u_, 0.9f);
    } else if (key == "scale" || key == "filter") {
        const bool scaling = key == "scale";
        const float n = scaling ? std::max(1.f, at + 1.f) : 1.f, R = r.h * 0.4f, turn = t * 0.25f;
        const float block = 2 * R / (18.f * n);
        const float left = r.x + r.w * 0.27f, right = r.x + r.w * 0.73f;
        draw_blocks(c, left, my, R, 2 * R / 18.f, false, turn, rgb(178, 168, 168), 0.75f * alpha);
        draw_blocks(c, right, my, R, block, !scaling && choice == 1, turn, kInk, alpha);
        for (int i = 0; i < 3; ++i) {
            const float x = mx - 7 * u_ + float(i) * 7 * u_;
            line(c, x - 3 * u_, my - 5 * u_, x + 2 * u_, my, 2 * u_, kEmber, alpha * (still_ ? 0.8f : 0.35f + 0.6f * clamp01(1.f - std::fabs(std::fmod(t * 2.f, 4.f) - float(i)))));
            line(c, x + 2 * u_, my, x - 3 * u_, my + 5 * u_, 2 * u_, kEmber, alpha * 0.8f);
        }
    } else if (key == "true-colour") {
        // The console's 32 steps above, the chosen way below.
        const bool full = value != "off";
        const Rect in{r.x + 14 * u_, r.y + 14 * u_, r.w - 28 * u_, r.h - 28 * u_};
        c.shade(in, [&](float x, float y) { return sd_round_rect(x, y, in, 6 * u_); }, [&](float x, float y, float& a) {
            const float k = (x - in.x) / in.w, half = (y - in.y) / in.h;
            const bool steps = half < 0.5f || !full;
            Color col = mix(rgb(28, 6, 30), rgb(255, 120, 60), k);
            col = scale(col, 0.75f + 0.25f * std::sin(half * 3.f));
            if (steps) col = {std::floor(col.r * 11.f) / 11.f, std::floor(col.g * 11.f) / 11.f, std::floor(col.b * 11.f) / 11.f};
            a *= alpha;
            return col;
        });
        line(c, in.x, in.y + in.h * 0.5f, in.x + in.w, in.y + in.h * 0.5f, line_w, rgb(0, 0, 0), 0.6f * alpha);
        fonts_.ui.draw(c, "Console", 12.5f * u_, in.x + 10 * u_, in.y + 20 * u_, kInk, 0.9f * alpha);
        fonts_.ui.draw(c, full ? "Full colour" : "Same as the console", 12.5f * u_, in.x + 10 * u_, in.y + in.h - 10 * u_, kInk, 0.9f * alpha);
    } else if (key == "precise-vertices") {
        // A turning crate whose corners jump from step to step, or don't.
        const bool exact = value != "off";
        const float R = r.h * 0.33f, grid = exact ? 0.f : 9 * u_;
        float p[8][2];
        for (int i = 0; i < 8; ++i) {
            const float a = t * 0.35f + float(i & 3) * 1.5708f, x = std::cos(a), z = std::sin(a), y = i < 4 ? -0.7f : 0.7f;
            const float depth = 3.2f + z, k = 3.1f / depth;
            float px = mx + x * R * k * 1.15f, py = my + (y - z * 0.34f) * R * k;
            if (grid > 0) px = std::round(px / grid) * grid, py = std::round(py / grid) * grid;
            p[i][0] = px;
            p[i][1] = py;
        }
        for (int i = 0; i < 4; ++i) {
            const int j = (i + 1) & 3;
            const float face[8] = {p[i][0], p[i][1], p[j][0], p[j][1], p[j + 4][0], p[j + 4][1], p[i + 4][0], p[i + 4][1]};
            const float turn = (face[2] - face[0]) * (face[5] - face[3]) - (face[3] - face[1]) * (face[4] - face[2]);
            if (turn < 0) {
                const float rev[8] = {face[6], face[7], face[4], face[5], face[2], face[3], face[0], face[1]};
                fill_convex(c, rev, 4, kEmber, 0.10f * alpha);
            } else {
                fill_convex(c, face, 4, i & 1 ? kEmber : kAccent, 0.42f * alpha);
            }
        }
        const float lid[8] = {p[0][0], p[0][1], p[1][0], p[1][1], p[2][0], p[2][1], p[3][0], p[3][1]};
        fill_convex(c, lid, 4, kHot, 0.5f * alpha);
        for (int i = 0; i < 4; ++i) {
            const int j = (i + 1) & 3;
            line(c, p[i][0], p[i][1], p[j][0], p[j][1], 1.6f * u_, kInk, 0.85f * alpha);
            line(c, p[i + 4][0], p[i + 4][1], p[j + 4][0], p[j + 4][1], 1.6f * u_, kInk, 0.85f * alpha);
            line(c, p[i][0], p[i][1], p[i + 4][0], p[i + 4][1], 1.6f * u_, kInk, 0.85f * alpha);
        }
        caption(exact ? "Steady" : "Wobbles", r.x + 42 * u_, r.y + r.h - 12 * u_, 0.9f);
    } else if (key == "true-textures") {
        // Two triangles of chequered road. Spread evenly over the screen, the
        // pattern breaks along the line where they meet.
        const bool flat = value != "off";
        const float top = r.y + 18 * u_, bottom = r.y + r.h - 34 * u_, far_w = 34 * u_, near_w = r.w * 0.40f;
        const float roll = still_ ? 0.3f : std::fmod(t * 0.5f, 2.f);
        const Rect box{mx - near_w, top, near_w * 2, bottom - top};
        c.shade(box, [&](float x, float y) {
            const float half = far_w + (near_w - far_w) * (y - top) / (bottom - top);
            return std::max((std::fabs(x - mx) - half) * 0.9f, std::max(top - y, y - bottom));
        }, [&](float x, float y, float& a) {
            const float down = std::clamp((y - top) / (bottom - top), 0.f, 1.f), half = far_w + (near_w - far_w) * down;
            float across = (x - mx) / half * 0.5f + 0.5f, along = down * near_w / half;  // 0 far away, 1 near
            if (!flat) {
                // The corners are far left, far right, near left and near right.
                const float px = x - mx, k = down;
                if (px > far_w - (far_w + near_w) * k) across = 1 - (far_w + (near_w - far_w) * k - px) / (2 * near_w), along = down;
                else across = (px + far_w + (near_w - far_w) * k) / (2 * far_w), along = down;
            }
            const int tile = int(std::floor(across * 4)) + int(std::floor(along * 6 - roll + 8));
            Color col = tile & 1 ? kEmber : rgb(70, 26, 44);
            col = scale(col, 0.55f + 0.45f * down);
            a *= alpha;
            return col;
        });
        caption(flat ? "Lies flat" : "Bends", r.x + 42 * u_, r.y + r.h - 12 * u_, 0.9f);
    } else if (key == "smoothing") {
        // The same drive twice: the game's own steps above, the chosen way below.
        const float span = r.w - 120 * u_, x0 = r.x + 60 * u_;
        const float go = still_ ? 0.55f : std::fmod(t * 0.28f, 1.f);
        const float stepped = std::floor(go * 26.f) / 26.f;
        for (int row = 0; row < 2; ++row) {
            const float y = r.y + r.h * (row ? 0.86f : 0.42f), k = row && choice == 0 ? go : stepped;
            line(c, x0 - 40 * u_, y, x0 + span + 40 * u_, y, line_w, kInk, 0.18f * alpha);
            for (int g = 1; g < 5; ++g)
                block_car(c, x0 + span * (k - float(g) * (row && choice == 0 ? 0.008f : 0.0385f)), y, 50 * u_, row ? kEmber : rgb(150, 140, 140), 0.10f * alpha);
            block_car(c, x0 + span * k, y, 50 * u_, row ? rgb(236, 90, 80) : rgb(170, 160, 160), alpha);
            fonts_.body.draw(c, row ? (choice == 0 ? "On your screen" : "On your screen: the same") : "The game's own steps", 12.5f * u_, r.x + 14 * u_,
                             y - r.h * 0.3f, kWarm, 0.8f * alpha);
        }
    } else if (key == "vsync") {
        // A picture with a post in it: cut and shifted without, whole with.
        const float w = 150 * u_, h = r.h * 0.62f, x = mx - w * 0.5f, y = r.y + 14 * u_;
        const float slide = still_ ? 0.45f : 0.15f + 0.6f * std::fmod(t * 0.3f, 1.f), gap = choice == 1 ? 0.f : 22 * u_;
        stroke_round_rect(c, {x, y, w, h}, 5 * u_, 1.6f * u_, kInk, 0.7f * alpha);
        line(c, x + w * slide, y + 4 * u_, x + w * slide, y + h * 0.5f, 7 * u_, kEmber, alpha);
        line(c, x + w * slide - gap, y + h * 0.5f, x + w * slide - gap, y + h - 4 * u_, 7 * u_, kEmber, alpha);
        big(choice == 1 ? "WHOLE" : "CAN TEAR", mx, r.y + r.h - 16 * u_, 20 * u_, 1.f);
    } else if (key == "picture-rate") {
        // A second as a row of strokes, one for each picture (every fourth shown).
        static const int rates[] = {0, 30, 60, 120, 144, 165, 240};
        const int hz = rates[std::clamp(choice, 0, 6)], n = (hz ? hz : 240) / 4;
        const float x0 = r.x + 60 * u_, span = r.w - 120 * u_, y = r.y + r.h * 0.4f;
        const float go = still_ ? 0.6f : std::fmod(t * 0.25f, 1.f);
        for (int i = 0; i < n; ++i) {
            const float at_x = (float(i) + 0.5f) / float(n);
            const bool past = at_x < go;
            line(c, x0 + span * at_x, y - 16 * u_, x0 + span * at_x, y + 16 * u_, 1.6f * u_, past ? kEmber : kInk, (past ? 0.9f : 0.25f) * alpha);
        }
        big(hz ? std::to_string(hz) + " A SECOND" : std::string("AS FAST AS YOUR SCREEN"), mx, r.y + r.h - 20 * u_, 22 * u_, 1.f);
    } else if (key == "frame-limit") {
        const bool on = choice == 0;
        const float R = r.h * 0.38f, cy = r.y + r.h * 0.66f;
        for (int i = 0; i <= 24; ++i) {
            const float a = kPi * (1.f - float(i) / 24.f), len = i % 6 ? 6 * u_ : 11 * u_;
            line(c, mx + std::cos(a) * R, cy - std::sin(a) * R, mx + std::cos(a) * (R - len), cy - std::sin(a) * (R - len), 1.6f * u_, i > 6 ? kEmber : kInk, 0.7f * alpha);
        }
        const float to = on ? 0.25f + 0.004f * std::sin(t * 9.f) : 0.82f + 0.07f * std::sin(t * 5.f) + 0.03f * std::sin(t * 13.f), a = kPi * (1.f - to);
        line(c, mx, cy, mx + std::cos(a) * R * 0.86f, cy - std::sin(a) * R * 0.86f, 3 * u_, kHot, alpha);
        fill_circle(c, mx, cy, 5 * u_, kInk, alpha);
        big(on ? "60 A SECOND" : "NO LIMIT", mx, r.y + r.h - 20 * u_, 22 * u_, 1.f);
    } else if (key == "late-input") {
        // From the press to the picture, as measured at 60 Hz.
        const float ms[2] = {6.6f, 16.7f}, now = ms[0] + (ms[1] - ms[0]) * clamp01(at);
        const float x0 = r.x + 90 * u_, span = r.w - 190 * u_, y = my, end = x0 + span * now / 16.7f;
        line(c, x0, y, x0 + span, y, 3 * u_, kInk, 0.14f * alpha);
        line(c, x0, y, end, y, 5 * u_, kEmber, alpha);
        if (!still_) {
            const float run = std::fmod(t * 0.7f, 1.f);
            glow(c, x0 + (end - x0) * run, y, 14 * u_, kHot, 0.9f * alpha * (1.f - run * 0.5f));
        }
        pad_button(c, 1, x0 - 22 * u_, y, 15 * u_, u_, alpha);
        stroke_round_rect(c, {end + 10 * u_, y - 13 * u_, 40 * u_, 26 * u_}, 4 * u_, 2 * u_, kInk, alpha);
        caption("Press", x0 - 22 * u_, y + 38 * u_, 0.85f);
        caption("Picture", end + 30 * u_, y + 38 * u_, 0.85f);
        char text[40];
        std::snprintf(text, sizeof text, "ABOUT %d MS", int(std::lround(now)));
        big(text, (x0 + end) * 0.5f, y - 26 * u_, 21 * u_, 1.f);
    } else if (key == "cpu-speed") {
        const float n = at + 1.f, bw = (r.w - 80 * u_) / 8.f;
        for (int i = 0; i < 8; ++i) {
            const float h = (0.22f + 0.07f * float(i)) * r.h, k = clamp01(n - float(i));
            const Rect bar{r.x + 40 * u_ + bw * float(i) + 4 * u_, r.y + r.h - 22 * u_ - h, bw - 8 * u_, h};
            fill_round_rect(c, bar, 4 * u_, kInk, 0.1f * alpha);
            if (k > 0) fill_round_rect(c, bar, 4 * u_, mix(kEmber, kHot, float(i) / 12.f), k * alpha * (still_ ? 0.95f : 0.8f + 0.15f * std::sin(t * 5.f + float(i))));
        }
    } else if (key == "game-logic") {
        // One second of updates as ticks along a line: 20 at the original
        // pace, 60 at the faster one, with a dot running along them.
        const int n = value == "60" ? 60 : 20;
        const float x0 = r.x + 40 * u_, x1 = r.x + r.w - 40 * u_, w = (x1 - x0) / float(n);
        line(c, x0, my, x1, my, 1.6f * u_, kInk, 0.35f * alpha);
        const float run = still_ ? 0.4f : std::fmod(t * 0.5f, 1.f);
        for (int i = 0; i < n; ++i) {
            const float x = x0 + w * (float(i) + 0.5f), lit = float(i) <= run * float(n) ? 1.f : 0.f;
            line(c, x, my - 12 * u_, x, my + 12 * u_, (n == 60 ? 1.6f : 3.f) * u_, lit > 0 ? kHot : kInk, (0.3f + 0.6f * lit) * alpha);
        }
        caption(n == 60 ? "60 updates a second" : "20 updates a second", mx, my + 46 * u_, 0.8f);
    } else if (key == "renderer") {
        // What gets tried, in order.
        std::vector<std::string> chain;
        for (size_t i = 1; i < o.choices.size(); ++i)
            if (choice == 0 || int(i) == choice) chain.push_back(o.choices[i].first);
        const float gap = 34 * u_, px = 16 * u_;
        float total = -gap;
        for (const std::string& s : chain) total += fonts_.ui.width(s, px) + 32 * u_ + gap;
        float x = mx - total * 0.5f;
        for (size_t i = 0; i < chain.size(); ++i) {
            const float w = fonts_.ui.width(chain[i], px) + 32 * u_;
            const Rect chip{x, my - 20 * u_, w, 40 * u_};
            fill_round_rect(c, chip, 8 * u_, i ? rgb(60, 48, 50) : kAccent, (i ? 0.7f : 0.85f) * alpha);
            fonts_.ui.draw(c, chain[i], px, x + 16 * u_, my + fonts_.ui.ascent(px) * 0.36f, kInk, (i ? 0.75f : 1.f) * alpha);
            x += w + gap;
            if (i + 1 < chain.size()) {
                line(c, x - gap + 9 * u_, my, x - 10 * u_, my, 2 * u_, kInk, 0.4f * alpha);
                line(c, x - 16 * u_, my - 5 * u_, x - 10 * u_, my, 2 * u_, kInk, 0.4f * alpha);
                line(c, x - 16 * u_, my + 5 * u_, x - 10 * u_, my, 2 * u_, kInk, 0.4f * alpha);
            }
        }
        if (choice == 0) caption("The first that works", mx, my + 46 * u_, 0.8f);
    } else if (key == "fullscreen") {
        const float h = r.h * 0.66f, w = h * 1.6f, k = clamp01(at);
        const Rect screen{mx - w * 0.5f, r.y + r.h * 0.1f, w, h};
        line(c, mx, screen.y + h, mx, screen.y + h + 14 * u_, 6 * u_, rgb(120, 112, 114), alpha);
        line(c, mx - 26 * u_, screen.y + h + 15 * u_, mx + 26 * u_, screen.y + h + 15 * u_, 4 * u_, rgb(120, 112, 114), alpha);
        fill_round_rect(c, screen, 5 * u_, rgb(26, 22, 24), alpha);
        const float g = (0.24f * w) * (1 - k), v = (0.2f * h) * (1 - k);
        const Rect win{screen.x + g, screen.y + v, w - 2 * g, h - 2 * v};
        fill_round_rect(c, win, 4 * u_, kAccent, 0.85f * alpha);
        fill_round_rect(c, {win.x, win.y, win.w, 9 * u_ * (1 - k)}, 3 * u_, rgb(236, 226, 224), 0.8f * alpha * (1 - k));
        block_car(c, win.x + win.w * 0.5f, win.y + win.h * 0.82f, win.w * 0.3f, kInk, alpha);
        stroke_round_rect(c, screen, 5 * u_, 2.5f * u_, rgb(180, 170, 172), alpha);
    } else if (key == "motion") {
        const float move = choice == 0 ? t : 1.3f;
        for (int k = 0; k < 3; ++k) {
            float px = 0, py = 0;
            for (int i = 0; i <= 40; ++i) {
                const float f = float(i) / 40.f, x = r.x + 10 * u_ + (r.w - 20 * u_) * f;
                const float y = my + r.h * 0.24f * std::sin(f * (5.f + float(k)) + move * (0.7f + 0.2f * float(k)) + float(k) * 1.4f) * std::sin(f * kPi);
                if (i) line(c, px, py, x, y, (2.4f - 0.5f * float(k)) * u_, k ? kAccent : kHot, (0.85f - 0.2f * float(k)) * alpha);
                px = x;
                py = y;
            }
        }
    }
}

}  // namespace nativetm::launcher
