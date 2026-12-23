// The launcher's drawing surface: an RGB image in memory that every shape is
// drawn into with anti-aliased edges. Shapes are signed distance functions, so
// circles stay round and edges stay soft at any size, on every system, without
// depending on what the graphics driver offers.
#pragma once
#include <algorithm>
#include <functional>
#include <cmath>
#include <cstdint>
#include <vector>

namespace nativetm::launcher {

struct Color {
    float r = 0, g = 0, b = 0;  // 0..1
};

inline Color rgb(int r, int g, int b) { return {r / 255.f, g / 255.f, b / 255.f}; }
inline Color mix(Color a, Color b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}
inline Color scale(Color c, float k) { return {c.r * k, c.g * k, c.b * k}; }

inline float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
inline float smoothstep(float a, float b, float x) {
    float t = clamp01((x - a) / (b - a));
    return t * t * (3 - 2 * t);
}
// Coverage of a pixel by a shape whose signed distance at its centre is d.
inline float coverage(float d) { return clamp01(0.5f - d); }

enum class Blend {
    over,    // paint on top
    screen,  // light: brightens what is under it, never past white
};

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

class Canvas {
public:
    Canvas() { resize(1, 1); }
    Canvas(int w, int h) { resize(w, h); }
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;
    Canvas(Canvas&&) = default;
    Canvas& operator=(Canvas&&) = default;
    void resize(int w, int h) {
        w_ = std::max(1, w);
        h_ = std::max(1, h);
        px_.assign(size_t(w_) * size_t(h_) * 3, 0.f);
        buf_ = px_.data();
        base_x0_ = base_y0_ = 0;
        base_x1_ = w_;
        base_y1_ = h_;
        reset_clip();
    }
    // The same pixels, drawn only in rows y0 to y1. Views of separate rows can
    // be drawn from separate threads at once.
    Canvas view(int y0, int y1) {
        Canvas v(*this, 0);
        v.base_y0_ = v.clip_y0_ = std::max(clip_y0_, y0);
        v.base_y1_ = v.clip_y1_ = std::max(v.clip_y0_, std::min(clip_y1_, y1));
        return v;
    }
    // Copies the pixels of a canvas of the same size into this one's clip rows.
    void copy_rows(const Canvas& from) {
        if (from.w_ != w_ || from.h_ != h_) return;
        for (int y = clip_y0_; y < clip_y1_; ++y) std::copy(from.row(y), from.row(y) + size_t(w_) * 3, row(y));
    }
    int width() const { return w_; }
    int height() const { return h_; }
    float* row(int y) { return buf_ + size_t(y) * size_t(w_) * 3; }
    const float* row(int y) const { return buf_ + size_t(y) * size_t(w_) * 3; }

    void put(int x, int y, Color c, float a, Blend mode = Blend::over) {
        if (a <= 0.f || x < clip_x0_ || y < clip_y0_ || x >= clip_x1_ || y >= clip_y1_) return;
        a = std::min(a, 1.f);
        float* p = row(y) + size_t(x) * 3;
        if (mode == Blend::over) {
            p[0] += (c.r - p[0]) * a;
            p[1] += (c.g - p[1]) * a;
            p[2] += (c.b - p[2]) * a;
        } else {
            p[0] = 1 - (1 - p[0]) * (1 - clamp01(c.r * a));
            p[1] = 1 - (1 - p[1]) * (1 - clamp01(c.g * a));
            p[2] = 1 - (1 - p[2]) * (1 - clamp01(c.b * a));
        }
    }
    Color get(int x, int y) const {
        x = std::clamp(x, 0, w_ - 1);
        y = std::clamp(y, 0, h_ - 1);
        const float* p = row(y) + size_t(x) * 3;
        return {p[0], p[1], p[2]};
    }

    // Visits every pixel of the box (clipped to the canvas and the clip box),
    // asking sdf(x, y) for the signed distance and paint(x, y, cover) for the
    // colour and opacity. Pixels with no coverage are skipped.
    template <class Sdf, class Paint>
    void shade(Rect box, Sdf&& sdf, Paint&& paint, Blend mode = Blend::over) {
        shade_edge(box, 1e9f, sdf, paint, mode);
    }

    // The same, for a shape that only covers the box this close to its sides.
    template <class Sdf, class Paint>
    void shade_edge(Rect box, float deep, Sdf&& sdf, Paint&& paint, Blend mode = Blend::over) {
        int x0 = std::max<int>(clip_x0_, int(std::floor(box.x)) - 1);
        int y0 = std::max<int>(clip_y0_, int(std::floor(box.y)) - 1);
        int x1 = std::min<int>(clip_x1_, int(std::ceil(box.x + box.w)) + 1);
        int y1 = std::min<int>(clip_y1_, int(std::ceil(box.y + box.h)) + 1);
        for (int y = y0; y < y1; ++y) {
            const float fy = y + 0.5f;
            const bool sides = fy > box.y + deep && fy < box.y + box.h - deep;
            const int from = sides ? int(std::ceil(box.x + deep)) : x1, to = sides ? int(std::floor(box.x + box.w - deep)) : x1;
            for (int x = x0; x < x1; ++x) {
                if (x >= from && x < to) x = to;
                if (x >= x1) break;
                const float fx = x + 0.5f;
                const float cover = coverage(sdf(fx, fy));
                if (cover <= 0.f) continue;
                float alpha = cover;
                const Color c = paint(fx, fy, alpha);
                put(x, y, c, alpha, mode);
            }
        }
    }

    void set_clip(Rect r) {
        clip_x0_ = std::max(base_x0_, int(std::floor(r.x)));
        clip_y0_ = std::max(base_y0_, int(std::floor(r.y)));
        clip_x1_ = std::min(base_x1_, int(std::ceil(r.x + r.w)));
        clip_y1_ = std::min(base_y1_, int(std::ceil(r.y + r.h)));
    }
    void reset_clip() {
        clip_x0_ = base_x0_;
        clip_y0_ = base_y0_;
        clip_x1_ = base_x1_;
        clip_y1_ = base_y1_;
    }
    int clip_x0() const { return clip_x0_; }
    int clip_x1() const { return clip_x1_; }
    int clip_y0() const { return clip_y0_; }
    int clip_y1() const { return clip_y1_; }

    // 0xAARRGGBB, opaque, with a little ordered dither so gradients don't band.
    // Converts rows y0 to y1 only, so the work can be split between threads.
    void to_argb(uint32_t* out, int pitch_pixels) const { to_argb(out, pitch_pixels, 0, h_); }
    void to_argb(uint32_t* out, int pitch_pixels, int y0, int y1) const;

private:
    Canvas(Canvas& parent, int) : w_(parent.w_), h_(parent.h_), buf_(parent.buf_) {
        base_x0_ = clip_x0_ = parent.clip_x0_;
        base_x1_ = clip_x1_ = parent.clip_x1_;
        base_y0_ = 0;
        base_y1_ = h_;
        clip_y0_ = parent.clip_y0_;
        clip_y1_ = parent.clip_y1_;
    }
    int w_ = 1, h_ = 1;
    // The clip box reset_clip() returns to: the whole canvas, or a view's rows.
    int base_x0_ = 0, base_y0_ = 0, base_x1_ = 1, base_y1_ = 1;
    int clip_x0_ = 0, clip_y0_ = 0, clip_x1_ = 1, clip_y1_ = 1;
    std::vector<float> px_;
    float* buf_ = nullptr;
};

// Runs fn(y0, y1) over bands of rows 0..h, on several threads when it pays.
void parallel_rows(int h, const std::function<void(int, int)>& fn);

// Signed distances (negative inside).
inline float sd_circle(float x, float y, float cx, float cy, float r) {
    return std::sqrt((x - cx) * (x - cx) + (y - cy) * (y - cy)) - r;
}
inline float sd_round_rect(float x, float y, Rect r, float radius) {
    radius = std::min(radius, std::min(r.w, r.h) * 0.5f);
    const float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
    const float qx = std::fabs(x - cx) - (r.w * 0.5f - radius);
    const float qy = std::fabs(y - cy) - (r.h * 0.5f - radius);
    if (qx <= 0.f || qy <= 0.f) return std::max(qx, qy) - radius;
    return std::sqrt(qx * qx + qy * qy) - radius;
}
inline float sd_segment(float x, float y, float ax, float ay, float bx, float by) {
    const float pax = x - ax, pay = y - ay, bax = bx - ax, bay = by - ay;
    const float len2 = bax * bax + bay * bay;
    const float h = len2 > 0 ? clamp01((pax * bax + pay * bay) / len2) : 0.f;
    return std::hypot(pax - bax * h, pay - bay * h);
}
// A convex polygon with its points in either winding order.
float sd_convex(float x, float y, const float* pts, int n);

// Shapes in one colour.
void fill_rect(Canvas& c, Rect r, Color col, float alpha = 1, Blend mode = Blend::over);
void fill_round_rect(Canvas& c, Rect r, float radius, Color col, float alpha = 1, Blend mode = Blend::over);
void stroke_round_rect(Canvas& c, Rect r, float radius, float width, Color col, float alpha = 1,
                       Blend mode = Blend::over);
void fill_circle(Canvas& c, float cx, float cy, float r, Color col, float alpha = 1, Blend mode = Blend::over);
void stroke_circle(Canvas& c, float cx, float cy, float r, float width, Color col, float alpha = 1,
                   Blend mode = Blend::over);
// An arc of a ring from angle a0 to a1 (radians, clockwise from +x on screen),
// with rounded ends.
void stroke_arc(Canvas& c, float cx, float cy, float r, float width, float a0, float a1, Color col,
                float alpha = 1, Blend mode = Blend::over);
void line(Canvas& c, float x0, float y0, float x1, float y1, float width, Color col, float alpha = 1,
          Blend mode = Blend::over);
void fill_convex(Canvas& c, const float* pts, int n, Color col, float alpha = 1, Blend mode = Blend::over);
// Soft light that fades smoothly to nothing at radius r (screen blend).
void glow(Canvas& c, float cx, float cy, float r, Color col, float strength);
// Soft light along a line.
void glow_line(Canvas& c, float x0, float y0, float x1, float y1, float r, Color col, float strength);

}  // namespace nativetm::launcher
