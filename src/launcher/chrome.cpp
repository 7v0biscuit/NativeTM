#include "chrome.h"

#include <algorithm>
#include <cmath>

#include "scene.h"

namespace nativetm::launcher {

namespace {

// The largest value within r pixels, as a square: two passes of a running max.
std::vector<float> dilate(const Mask& m, int r) {
    if (r <= 0) return m.a;
    std::vector<float> tmp(m.a.size()), out(m.a.size());
    for (int y = 0; y < m.h; ++y) {
        const float* src = m.a.data() + size_t(y) * size_t(m.w);
        float* dst = tmp.data() + size_t(y) * size_t(m.w);
        for (int x = 0; x < m.w; ++x) {
            float v = 0;
            for (int k = std::max(0, x - r); k <= std::min(m.w - 1, x + r); ++k) v = std::max(v, src[k]);
            dst[x] = v;
        }
    }
    for (int x = 0; x < m.w; ++x)
        for (int y = 0; y < m.h; ++y) {
            float v = 0;
            for (int k = std::max(0, y - r); k <= std::min(m.h - 1, y + r); ++k)
                v = std::max(v, tmp[size_t(k) * size_t(m.w) + size_t(x)]);
            out[size_t(y) * size_t(m.w) + size_t(x)] = v;
        }
    return out;
}

// Three box blurs, roughly a Gaussian of radius r.
std::vector<float> blur(std::vector<float> v, int w, int h, int r) {
    std::vector<float> t(v.size());
    const int b = std::max(1, r / 2);
    const float inv = 1.f / float(2 * b + 1);
    for (int pass = 0; pass < 3; ++pass) {
        for (int y = 0; y < h; ++y) {
            float sum = 0;
            const float* src = v.data() + size_t(y) * size_t(w);
            float* dst = t.data() + size_t(y) * size_t(w);
            for (int x = -b; x < w + b; ++x) {
                if (x + b < w) sum += src[x + b];
                if (x - b - 1 >= 0) sum -= src[x - b - 1];
                if (x >= 0 && x < w) dst[x] = sum * inv;
            }
        }
        for (int x = 0; x < w; ++x) {
            float sum = 0;
            for (int y = -b; y < h + b; ++y) {
                if (y + b < h) sum += t[size_t(y + b) * size_t(w) + size_t(x)];
                if (y - b - 1 >= 0) sum -= t[size_t(y - b - 1) * size_t(w) + size_t(x)];
                if (y >= 0 && y < h) v[size_t(y) * size_t(w) + size_t(x)] = sum * inv;
            }
        }
    }
    return v;
}

Color lerp3(Color a, Color b, float t) { return mix(a, b, clamp01(t)); }

}  // namespace

Color chrome_colour(float v) {
    v = clamp01(v);
    // Pale sky, darkening towards a hard horizon, then the fire it reflects.
    if (v < 0.44f) return lerp3(rgb(255, 252, 246), rgb(150, 146, 152), v / 0.44f);
    if (v < 0.50f) return lerp3(rgb(150, 146, 152), rgb(40, 20, 18), (v - 0.44f) / 0.06f);
    if (v < 0.58f) return lerp3(rgb(40, 20, 18), rgb(150, 52, 14), (v - 0.50f) / 0.08f);
    if (v < 0.82f) return lerp3(rgb(150, 52, 14), rgb(255, 150, 46), (v - 0.58f) / 0.24f);
    return lerp3(rgb(255, 150, 46), rgb(255, 230, 170), (v - 0.82f) / 0.18f);
}

Mask text_mask(const Font& f, const std::string& text, float px, float x, float y, float tracking, int pad) {
    Mask m;
    const float w = f.width(text, px, tracking);
    m.x0 = int(std::floor(x)) - pad - 2;
    m.y0 = int(std::floor(y - f.ascent(px))) - pad - 2;
    m.w = int(std::ceil(w)) + 2 * pad + 6;
    m.h = int(std::ceil(f.ascent(px) - f.descent(px))) + 2 * pad + 6;
    if (m.w <= 0 || m.h <= 0) return {};
    m.a.assign(size_t(m.w) * size_t(m.h), 0.f);
    f.mask(text, px, x, y, tracking, [&](int px_, int py_, float cov) {
        const int mx = px_ - m.x0, my = py_ - m.y0;
        if (mx >= 0 && my >= 0 && mx < m.w && my < m.h) m.a[size_t(my) * size_t(m.w) + size_t(mx)] = cov;
    });
    return m;
}

Mask icon_mask(Icon icon, float cx, float cy, float size, int pad) {
    Mask m;
    m.x0 = int(std::floor(cx - size * 0.5f)) - pad - 2;
    m.y0 = int(std::floor(cy - size * 0.5f)) - pad - 2;
    m.w = int(std::ceil(size)) + 2 * pad + 6;
    m.h = m.w;
    Canvas tmp(m.w, m.h);
    draw_icon(tmp, icon, cx - float(m.x0), cy - float(m.y0), size, rgb(255, 255, 255), 1.f);
    m.a.resize(size_t(m.w) * size_t(m.h));
    for (int y = 0; y < m.h; ++y)
        for (int x = 0; x < m.w; ++x) m.a[size_t(y) * size_t(m.w) + size_t(x)] = tmp.get(x, y).r;
    return m;
}

void draw_chrome(Canvas& c, const Mask& m, const ChromeStyle& st) {
    if (m.a.empty() || st.alpha <= 0.01f) return;
    // Rows of this mask the canvas can draw (it may be one band of the screen).
    const int ry0 = std::max(c.clip_y0(), m.y0), ry1 = std::min(c.clip_y1(), m.y0 + m.h);
    const int rx0 = std::max(c.clip_x0(), m.x0), rx1 = std::min(c.clip_x1(), m.x0 + m.w);
    if (ry0 >= ry1 || rx0 >= rx1) return;

    const int ro = std::max(0, int(std::lround(st.outline)));
    Mask edge = m;
    edge.a = dilate(m, ro);
    const int sh = int(std::lround(st.shadow));
    const float alpha = st.alpha;

    if (st.glow > 0) {
        const int r = std::max(2, int(std::lround(st.outline * 3 + 4)));
        const std::vector<float> soft = blur(edge.a, m.w, m.h, r);
        for (int y = ry0; y < ry1; ++y)
            for (int x = rx0; x < rx1; ++x) {
                const float g = soft[size_t(y - m.y0) * size_t(m.w) + size_t(x - m.x0)];
                if (g > 0.003f) c.put(x, y, rgb(255, 96, 24), std::min(1.f, g * st.glow * alpha), Blend::screen);
            }
    }
    // Shadow, then the dark outline the metal sits in.
    for (int y = ry0; y < ry1; ++y)
        for (int x = rx0; x < rx1; ++x) {
            const float s = edge.at(x - sh, y - sh);
            if (s > 0) c.put(x, y, rgb(0, 0, 0), s * 0.6f * alpha);
            const float o = edge.at(x, y);
            if (o > 0) {
                // A faint hot rim on the outline's outer edge, like heated steel.
                const float rim = clamp01(o - m.at(x, y)) * (1.f - clamp01(o * 1.6f - 0.6f));
                c.put(x, y, mix(rgb(16, 8, 7), rgb(120, 40, 12), rim * 0.6f), o * alpha);
            }
        }
    // The metal.
    const int b = std::max(1, int(std::lround(st.bevel)));
    const float span = std::max(1.f, st.bottom - st.top);
    const float wspan = float(std::max(1, m.w - 2 * ro));
    for (int y = ry0; y < ry1; ++y) {
        const float v = (float(y) + 0.5f - st.top) / span;
        const Color base = chrome_colour(v);
        const Color hot = mix(rgb(255, 252, 238), rgb(255, 176, 84), clamp01(v));
        for (int x = rx0; x < rx1; ++x) {
            const float a = m.at(x, y);
            if (a <= 0.f) continue;
            Color col = base;
            const float hi = clamp01(a - m.at(x - b, y - b));
            const float lo = clamp01(a - m.at(x + b, y + b));
            col = mix(col, rgb(255, 255, 255), hi * 0.8f);
            col = scale(col, 1.f - lo * 0.55f);
            if (st.heat > 0) col = mix(col, hot, clamp01(st.heat));
            if (st.glint >= -0.5f) {
                const float u = (float(x - m.x0 - ro)) / wspan - (v - 0.5f) * 0.18f;
                const float d = (u - st.glint) / 0.07f;
                col = mix(col, rgb(255, 255, 255), 0.85f * std::exp(-d * d));
            }
            c.put(x, y, col, a * alpha);
        }
    }
}

}  // namespace nativetm::launcher
