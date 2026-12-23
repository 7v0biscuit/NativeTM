#include "canvas.h"

#include <cstdlib>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

namespace nativetm::launcher {

namespace {

constexpr float kPi = 3.14159265358979f;

// A 4x4 ordered dither, in fractions of one 8-bit step.
constexpr float kDither[4][4] = {
    {0.f / 16, 8.f / 16, 2.f / 16, 10.f / 16},
    {12.f / 16, 4.f / 16, 14.f / 16, 6.f / 16},
    {3.f / 16, 11.f / 16, 1.f / 16, 9.f / 16},
    {15.f / 16, 7.f / 16, 13.f / 16, 5.f / 16},
};

Color solid_paint(Color col, float alpha, float& a) {
    a *= alpha;
    return col;
}

}  // namespace

void Canvas::to_argb(uint32_t* out, int pitch_pixels, int y0, int y1) const {
    for (int y = std::max(0, y0); y < std::min(h_, y1); ++y) {
        const float* p = row(y);
        uint32_t* o = out + size_t(y) * size_t(pitch_pixels);
        const float* d = kDither[y & 3];
        // Four pixels at a time with the dither row's four steps, which the
        // compiler turns into wide instructions; the rest one by one.
        int x = 0;
        for (; x + 4 <= w_; x += 4, p += 12) {
            uint32_t q[4];
            for (int i = 0; i < 4; ++i) {
                const float k = d[i];
                const float r = std::min(255.f, std::max(0.f, p[3 * i] * 255.f + k));
                const float g = std::min(255.f, std::max(0.f, p[3 * i + 1] * 255.f + k));
                const float b = std::min(255.f, std::max(0.f, p[3 * i + 2] * 255.f + k));
                q[i] = 0xFF000000u | uint32_t(int(r)) << 16 | uint32_t(int(g)) << 8 | uint32_t(int(b));
            }
            o[x] = q[0];
            o[x + 1] = q[1];
            o[x + 2] = q[2];
            o[x + 3] = q[3];
        }
        for (; x < w_; ++x, p += 3) {
            const float k = d[x & 3];
            const float r = std::min(255.f, std::max(0.f, p[0] * 255.f + k));
            const float g = std::min(255.f, std::max(0.f, p[1] * 255.f + k));
            const float b = std::min(255.f, std::max(0.f, p[2] * 255.f + k));
            o[x] = 0xFF000000u | uint32_t(int(r)) << 16 | uint32_t(int(g)) << 8 | uint32_t(int(b));
        }
    }
}

namespace {

// A few threads kept waiting for work, so a frame does not pay for starting
// them. Each thread draws one band of rows. The bands are not equal: after each
// frame, the time each band took moves the edges so that busy rows, like the
// menu, are shared out and every thread finishes at about the same moment.
class RowPool {
public:
    explicit RowPool(int threads) : n_(threads), took_(size_t(threads), 0.0) {
        for (int i = 1; i < threads; ++i) workers_.emplace_back([this, i] { loop(i); });
    }
    ~RowPool() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            quit_ = true;
        }
        wake_.notify_all();
        for (std::thread& t : workers_) t.join();
    }
    int threads() const { return n_; }

    void run(int h, const std::function<void(int, int)>& fn) {
        std::unique_lock<std::mutex> lock(call_);  // one frame at a time
        if (h != h_) {
            h_ = h;
            edges_.assign(size_t(n_) + 1, 0);
            for (int i = 0; i <= n_; ++i) edges_[size_t(i)] = h * i / n_;
        } else {
            rebalance();
        }
        {
            std::lock_guard<std::mutex> l(mutex_);
            fn_ = &fn;
            left_ = n_ - 1;
            ++job_;
        }
        wake_.notify_all();
        band(0);
        std::unique_lock<std::mutex> l(mutex_);
        done_.wait(l, [this] { return left_ == 0; });
        fn_ = nullptr;
    }

private:
    void band(int i) {
        const auto t0 = std::chrono::steady_clock::now();
        const int y0 = edges_[size_t(i)], y1 = edges_[size_t(i) + 1];
        if (y1 > y0) (*fn_)(y0, y1);
        took_[size_t(i)] = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    }
    // Spreads last frame's cost of each band evenly over its rows, then picks
    // new edges that give each thread an equal share, moving halfway there so
    // one slow frame does not throw the split around.
    void rebalance() {
        double total = 0;
        for (double t : took_) total += t;
        if (total <= 0) return;
        std::vector<int> next(size_t(n_) + 1, 0);
        next[size_t(n_)] = h_;
        int band = 0;
        double before = 0;  // cost of the bands wholly above the current one
        for (int k = 1; k < n_; ++k) {
            const double want = total * k / n_;
            while (band < n_ - 1 && before + took_[size_t(band)] < want) before += took_[size_t(band++)];
            const int y0 = edges_[size_t(band)], y1 = edges_[size_t(band) + 1];
            const double part = took_[size_t(band)] > 0 ? (want - before) / took_[size_t(band)] : 0.5;
            next[size_t(k)] = y0 + int(std::lround(std::clamp(part, 0.0, 1.0) * (y1 - y0)));
        }
        const int least = std::max(8, h_ / (n_ * 8));  // no band gets too thin
        for (int k = 1; k < n_; ++k) {
            int e = (edges_[size_t(k)] + next[size_t(k)]) / 2;
            e = std::max(e, edges_[size_t(k) - 1] + least);
            edges_[size_t(k)] = std::min(e, h_ - least * (n_ - k));
        }
    }
    void loop(int i) {
        long seen = 0;
        for (;;) {
            {
                std::unique_lock<std::mutex> l(mutex_);
                wake_.wait(l, [&] { return quit_ || job_ != seen; });
                if (quit_) return;
                seen = job_;
            }
            band(i);
            std::lock_guard<std::mutex> l(mutex_);
            if (--left_ == 0) done_.notify_all();
        }
    }

    const int n_;
    std::vector<std::thread> workers_;
    std::mutex mutex_, call_;
    std::condition_variable wake_, done_;
    const std::function<void(int, int)>* fn_ = nullptr;
    int h_ = 0, left_ = 0;
    std::vector<int> edges_;
    std::vector<double> took_;
    long job_ = 0;
    bool quit_ = false;
};

}  // namespace

void parallel_rows(int h, const std::function<void(int, int)>& fn) {
    static RowPool pool([] {
        if (const char* env = std::getenv("NATIVETM_LAUNCHER_THREADS")) return std::clamp(std::atoi(env), 1, 16);
        return std::clamp(int(std::thread::hardware_concurrency()), 1, 8);
    }());
    const int n = pool.threads();
    if (h < 128 || n == 1) {
        fn(0, h);
        return;
    }
    pool.run(h, fn);
}

float sd_convex(float x, float y, const float* pts, int n) {
    // Area sign tells the winding, so the inside is negative either way.
    float area = 0;
    for (int i = 0; i < n; ++i) {
        const int j = (i + 1) % n;
        area += pts[2 * i] * pts[2 * j + 1] - pts[2 * j] * pts[2 * i + 1];
    }
    const float sign = area >= 0 ? 1.f : -1.f;
    float inside = -1e9f;
    float outside = 1e9f;
    bool out = false;
    for (int i = 0; i < n; ++i) {
        const int j = (i + 1) % n;
        const float ax = pts[2 * i], ay = pts[2 * i + 1], bx = pts[2 * j], by = pts[2 * j + 1];
        const float ex = bx - ax, ey = by - ay;
        const float len = std::hypot(ex, ey);
        if (len <= 0) continue;
        // Outward normal for this winding.
        const float nx = sign * ey / len, ny = -sign * ex / len;
        const float dist = (x - ax) * nx + (y - ay) * ny;
        inside = std::max(inside, dist);
        if (dist > 0) out = true;
        outside = std::min(outside, sd_segment(x, y, ax, ay, bx, by));
    }
    return out ? outside : inside;
}

static Rect bounds_of(const float* pts, int n) {
    float x0 = pts[0], y0 = pts[1], x1 = pts[0], y1 = pts[1];
    for (int i = 1; i < n; ++i) {
        x0 = std::min(x0, pts[2 * i]);
        x1 = std::max(x1, pts[2 * i]);
        y0 = std::min(y0, pts[2 * i + 1]);
        y1 = std::max(y1, pts[2 * i + 1]);
    }
    return {x0, y0, x1 - x0, y1 - y0};
}

void fill_rect(Canvas& c, Rect r, Color col, float alpha, Blend mode) {
    c.shade(
        r,
        [&](float x, float y) {
            const float dx = std::max(r.x - x, x - (r.x + r.w));
            const float dy = std::max(r.y - y, y - (r.y + r.h));
            return std::max(dx, dy);
        },
        [&](float, float, float& a) { return solid_paint(col, alpha, a); }, mode);
}

void fill_round_rect(Canvas& c, Rect r, float radius, Color col, float alpha, Blend mode) {
    c.shade(
        r, [&](float x, float y) { return sd_round_rect(x, y, r, radius); },
        [&](float, float, float& a) { return solid_paint(col, alpha, a); }, mode);
}

void stroke_round_rect(Canvas& c, Rect r, float radius, float width, Color col, float alpha, Blend mode) {
    const float half = width * 0.5f;
    const Rect box{r.x - half, r.y - half, r.w + width, r.h + width};
    c.shade_edge(
        box, radius + width + 2, [&](float x, float y) { return std::fabs(sd_round_rect(x, y, r, radius)) - half; },
        [&](float, float, float& a) { return solid_paint(col, alpha, a); }, mode);
}

void fill_circle(Canvas& c, float cx, float cy, float r, Color col, float alpha, Blend mode) {
    c.shade(
        {cx - r, cy - r, 2 * r, 2 * r}, [&](float x, float y) { return sd_circle(x, y, cx, cy, r); },
        [&](float, float, float& a) { return solid_paint(col, alpha, a); }, mode);
}

void stroke_circle(Canvas& c, float cx, float cy, float r, float width, Color col, float alpha, Blend mode) {
    const float half = width * 0.5f, e = r + half;
    c.shade(
        {cx - e, cy - e, 2 * e, 2 * e},
        [&](float x, float y) { return std::fabs(sd_circle(x, y, cx, cy, r)) - half; },
        [&](float, float, float& a) { return solid_paint(col, alpha, a); }, mode);
}

void stroke_arc(Canvas& c, float cx, float cy, float r, float width, float a0, float a1, Color col, float alpha,
                Blend mode) {
    if (a1 < a0) std::swap(a0, a1);
    const float half = width * 0.5f, e = r + half;
    const float mid = (a0 + a1) * 0.5f, span = (a1 - a0) * 0.5f;
    const float ex0 = cx + std::cos(a0) * r, ey0 = cy + std::sin(a0) * r;
    const float ex1 = cx + std::cos(a1) * r, ey1 = cy + std::sin(a1) * r;
    c.shade(
        {cx - e, cy - e, 2 * e, 2 * e},
        [&](float x, float y) {
            float ang = std::atan2(y - cy, x - cx) - mid;
            while (ang > kPi) ang -= 2 * kPi;
            while (ang < -kPi) ang += 2 * kPi;
            if (std::fabs(ang) <= span) return std::fabs(sd_circle(x, y, cx, cy, r)) - half;
            return std::min(std::hypot(x - ex0, y - ey0), std::hypot(x - ex1, y - ey1)) - half;
        },
        [&](float, float, float& a) { return solid_paint(col, alpha, a); }, mode);
}

void line(Canvas& c, float x0, float y0, float x1, float y1, float width, Color col, float alpha, Blend mode) {
    const float half = width * 0.5f;
    const Rect box{std::min(x0, x1) - half, std::min(y0, y1) - half, std::fabs(x1 - x0) + width,
                   std::fabs(y1 - y0) + width};
    // Hairlines fade instead of thinning below a pixel, so they don't shimmer.
    const float fade = width < 1.f ? width : 1.f;
    const float body = std::max(half, 0.5f);
    c.shade(
        box, [&](float x, float y) { return sd_segment(x, y, x0, y0, x1, y1) - body; },
        [&](float, float, float& a) { return solid_paint(col, alpha * fade, a); }, mode);
}

void fill_convex(Canvas& c, const float* pts, int n, Color col, float alpha, Blend mode) {
    c.shade(
        bounds_of(pts, n), [&](float x, float y) { return sd_convex(x, y, pts, n); },
        [&](float, float, float& a) { return solid_paint(col, alpha, a); }, mode);
}

void glow(Canvas& c, float cx, float cy, float r, Color col, float strength) {
    if (r <= 0 || strength <= 0) return;
    const float inv = 1.f / r;
    c.shade(
        {cx - r, cy - r, 2 * r, 2 * r}, [&](float x, float y) { return sd_circle(x, y, cx, cy, r) - 0.5f; },
        [&](float x, float y, float& a) {
            const float t = clamp01(1.f - std::hypot(x - cx, y - cy) * inv);
            a = strength * t * t * t;  // smooth, no visible edge
            return col;
        },
        Blend::screen);
}

void glow_line(Canvas& c, float x0, float y0, float x1, float y1, float r, Color col, float strength) {
    if (r <= 0 || strength <= 0) return;
    const float inv = 1.f / r;
    const Rect box{std::min(x0, x1) - r, std::min(y0, y1) - r, std::fabs(x1 - x0) + 2 * r, std::fabs(y1 - y0) + 2 * r};
    c.shade(
        box, [&](float x, float y) { return sd_segment(x, y, x0, y0, x1, y1) - r - 0.5f; },
        [&](float x, float y, float& a) {
            const float t = clamp01(1.f - sd_segment(x, y, x0, y0, x1, y1) * inv);
            a = strength * t * t * t;
            return col;
        },
        Blend::screen);
}

}  // namespace nativetm::launcher
