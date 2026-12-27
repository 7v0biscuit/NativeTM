// The launcher's icons: solid shapes cut from sheet metal. Each is drawn in
// its own space, -1 to 1 both ways, from a few simple shapes put together and
// cut out of one another; a second, quieter tone gives them depth.
#include <algorithm>
#include <cmath>

#include "scene.h"

namespace nativetm::launcher {

namespace {

constexpr float kPi = 3.14159265f;

// Shapes, as distances from their edge (inside is below 0).
float disc(float x, float y, float cx, float cy, float r) { return std::hypot(x - cx, y - cy) - r; }
float ring(float x, float y, float cx, float cy, float r, float half) { return std::fabs(std::hypot(x - cx, y - cy) - r) - half; }
float slab(float x, float y, float cx, float cy, float hw, float hh, float r = 0.06f) {
    return sd_round_rect(x, y, {cx - hw, cy - hh, hw * 2, hh * 2}, r);
}
float bar(float x, float y, float ax, float ay, float bx, float by, float half) { return sd_segment(x, y, ax, ay, bx, by) - half; }
template <int N>
float poly(float x, float y, const float (&p)[N]) {
    return sd_convex(x, y, p, N / 2);
}
float cut(float a, float b) { return std::max(a, -b); }
// Turned about the middle.
void turned(float x, float y, float a, float& u, float& v) {
    u = x * std::cos(a) + y * std::sin(a);
    v = y * std::cos(a) - x * std::sin(a);
}
// Folded into one of n slices round the middle, so one tooth draws them all.
void sliced(float x, float y, int n, float from, float& u, float& v) {
    const float step = 2 * kPi / float(n);
    float a = std::atan2(y, x) - from;
    a -= step * std::round(a / step);
    const float r = std::hypot(x, y);
    u = r * std::cos(a);
    v = r * std::sin(a);
}
// An arc's band, from a0 to a1, with an arrowhead at its end.
float arrow_arc(float x, float y, float r, float half, float a0, float a1) {
    float a = std::atan2(y, x);
    while (a < a0) a += 2 * kPi;
    float d = 1e3f;
    if (a <= a1) d = std::fabs(std::hypot(x, y) - r) - half;
    const float ex = std::cos(a1) * r, ey = std::sin(a1) * r, tx = -std::sin(a1), ty = std::cos(a1), h = half * 2.4f;
    const float tip[6] = {ex + std::cos(a1) * h, ey + std::sin(a1) * h, ex + tx * h * 1.5f, ey + ty * h * 1.5f, ex - std::cos(a1) * h, ey - std::sin(a1) * h};
    return std::min(d, poly(x, y, tip));
}

struct Pen {
    Canvas& c;
    float cx, cy, k;
    Color col;
    float alpha;
    // Fills where the distance is below 0: lighter at the top, as metal is.
    template <class F>
    void fill(F&& shape, float tone = 1.f) const {
        c.shade({cx - k * 1.06f, cy - k * 1.06f, k * 2.12f, k * 2.12f}, [&](float px, float py) { return shape((px - cx) / k, (py - cy) / k) * k; },
                [&](float, float py, float& a) {
                    a *= alpha * tone;
                    const float v = (py - cy) / k;
                    return scale(col, 1.f - 0.13f * (v + 0.8f));
                });
    }
};

}  // namespace

void draw_icon(Canvas& c, Icon icon, float cx, float cy, float s, Color col, float alpha) {
    if (alpha <= 0.01f || s < 2) return;
    const Pen pen{c, cx, cy, s * 0.5f, col, alpha};
    const float low = 0.42f;  // the quieter tone
    switch (icon) {
    case Icon::wheel:  // a tyre with teeth, and its spokes
        pen.fill([](float x, float y) {
            float u, v;
            sliced(x, y, 10, 0.f, u, v);
            const float tyre = std::min(disc(x, y, 0, 0, 0.78f), slab(u, v, 0.80f, 0, 0.13f, 0.11f, 0.03f));
            return cut(tyre, disc(x, y, 0, 0, 0.55f));
        });
        pen.fill([](float x, float y) {
            float u, v;
            sliced(x, y, 5, -kPi / 2, u, v);
            return cut(std::min(disc(x, y, 0, 0, 0.24f), slab(u, v, 0.32f, 0, 0.27f, 0.075f, 0.02f)), disc(x, y, 0, 0, 0.09f));
        }, 0.75f);
        break;
    case Icon::car:  // an armoured car, head on
        pen.fill([](float x, float y) {
            static const float cab[8] = {-0.42f, -0.62f, 0.42f, -0.62f, 0.60f, -0.12f, -0.60f, -0.12f};
            static const float glass[8] = {-0.32f, -0.48f, 0.32f, -0.48f, 0.42f, -0.16f, -0.42f, -0.16f};
            const float ax = std::fabs(x);
            float d = std::min(cut(poly(x, y, cab), poly(x, y, glass)), slab(x, y, 0, 0.14f, 0.84f, 0.29f, 0.12f));
            d = cut(d, disc(ax, y, 0.58f, 0.08f, 0.13f));
            return cut(d, slab(x, y, 0, 0.18f, 0.30f, 0.05f, 0.02f));
        });
        pen.fill([](float x, float y) {
            const float ax = std::fabs(x);
            static const float gun[8] = {0.70f, -0.42f, 0.86f, -0.42f, 0.86f, -0.14f, 0.70f, -0.14f};
            return std::min(slab(ax, y, 0.60f, 0.58f, 0.17f, 0.17f, 0.05f), poly(ax, y, gun));
        }, 0.6f);
        break;
    case Icon::sliders:
        for (int i = 0; i < 3; ++i) {
            const float at[3] = {-0.34f, 0.36f, -0.04f}, y0 = -0.52f + 0.52f * float(i), k = at[i];
            pen.fill([=](float x, float y) { return cut(bar(x, y, -0.78f, y0, 0.78f, y0, 0.065f), disc(x, y, k, y0, 0.25f)); }, 0.6f);
            pen.fill([=](float x, float y) { return slab(x, y, k, y0, 0.12f, 0.21f, 0.06f); });
        }
        break;
    case Icon::stats:  // bars, one of them raised
        for (int i = 0; i < 4; ++i) {
            const float tall[4] = {0.30f, 0.52f, 0.42f, 0.74f}, x0 = -0.63f + 0.42f * float(i), h = tall[i];
            pen.fill([=](float x, float y) { return slab(x, y, x0, 0.74f - h, 0.145f, h, 0.04f); }, i == 3 ? 1.f : 0.62f);
        }
        break;
    case Icon::gamepad:
        pen.fill([](float x, float y) {
            const float ax = std::fabs(x);
            float d = std::min(slab(x, y, 0, -0.12f, 0.70f, 0.32f, 0.26f), bar(ax, y, 0.58f, 0.0f, 0.70f, 0.40f, 0.21f));
            d = cut(d, std::min(slab(x, y, -0.42f, -0.12f, 0.19f, 0.06f, 0.02f), slab(x, y, -0.42f, -0.12f, 0.06f, 0.19f, 0.02f)));
            return cut(d, std::min(disc(x, y, 0.32f, -0.03f, 0.085f), disc(x, y, 0.52f, -0.21f, 0.085f)));
        });
        break;
    case Icon::memcard: {
        pen.fill([](float x, float y) {
            static const float body[10] = {-0.56f, -0.80f, 0.26f, -0.80f, 0.56f, -0.50f, 0.56f, 0.80f, -0.56f, 0.80f};
            float d = poly(x, y, body);
            for (int i = 0; i < 4; ++i) d = cut(d, slab(x, y, -0.36f + 0.24f * float(i), 0.52f, 0.055f, 0.15f, 0.02f));
            return cut(d, slab(x, y, 0, -0.16f, 0.36f, 0.27f, 0.05f));
        });
        pen.fill([](float x, float y) { return slab(x, y, 0, -0.16f, 0.25f, 0.16f, 0.03f); }, low);
        break;
    }
    case Icon::gear:
        pen.fill([](float x, float y) {
            float u, v;
            sliced(x, y, 8, 0.f, u, v);
            const float tooth[8] = {0.5f, -0.20f, 0.88f, -0.12f, 0.88f, 0.12f, 0.5f, 0.20f};
            return cut(std::min(disc(x, y, 0, 0, 0.64f), poly(u, v, tooth)), disc(x, y, 0, 0, 0.36f));
        });
        pen.fill([](float x, float y) { return disc(x, y, 0, 0, 0.18f); }, 0.7f);
        break;
    case Icon::tools:  // a spanner over a screwdriver
        pen.fill([](float x, float y) {
            float u, v;
            turned(x, y, kPi / 4, u, v);
            const float blade = std::min(slab(u, v, -0.42f, 0, 0.36f, 0.055f, 0.02f), slab(u, v, 0.44f, 0, 0.36f, 0.15f, 0.08f));
            float p, q;
            turned(x, y, -kPi / 4, p, q);
            return cut(blade, slab(p, q, 0, 0, 0.9f, 0.20f, 0.02f));
        }, 0.6f);
        pen.fill([](float x, float y) {
            float u, v;
            turned(x, y, -kPi / 4, u, v);
            const float body = std::min({slab(u, v, 0, 0, 0.60f, 0.115f, 0.05f), disc(u, v, 0.60f, 0, 0.29f), disc(u, v, -0.62f, 0, 0.22f)});
            return cut(cut(body, slab(u, v, 0.80f, 0, 0.24f, 0.115f, 0.02f)), disc(u, v, -0.62f, 0, 0.09f));
        });
        break;
    case Icon::play:
        pen.fill([](float x, float y) {
            static const float tri[6] = {-0.46f, -0.66f, 0.74f, 0, -0.46f, 0.66f};
            return poly(x, y, tri) - 0.05f;
        });
        break;
    case Icon::disc:
        pen.fill([](float x, float y) {
            float d = cut(disc(x, y, 0, 0, 0.84f), disc(x, y, 0, 0, 0.32f));
            const float a = std::atan2(y, x), r = std::hypot(x, y);
            if ((a > -2.75f && a < -1.95f) || (a > 0.39f && a < 1.19f)) d = cut(d, std::fabs(r - 0.60f) - 0.075f);
            return d;
        });
        pen.fill([](float x, float y) { return ring(x, y, 0, 0, 0.18f, 0.055f); }, 0.7f);
        break;
    case Icon::keyboard:
        pen.fill([](float x, float y) {
            float d = slab(x, y, 0, 0, 0.88f, 0.54f, 0.10f);
            for (int row = 0; row < 2; ++row)
                for (int i = 0; i < 5; ++i) d = cut(d, slab(x, y, -0.60f + 0.30f * float(i), -0.28f + 0.27f * float(row), 0.09f, 0.08f, 0.02f));
            return cut(d, slab(x, y, 0, 0.29f, 0.42f, 0.08f, 0.02f));
        });
        break;
    case Icon::folder:
        pen.fill([](float x, float y) {
            static const float tab[8] = {-0.82f, -0.60f, -0.20f, -0.60f, -0.02f, -0.36f, -0.82f, -0.36f};
            return std::min(poly(x, y, tab), slab(x, y, 0, -0.30f, 0.82f, 0.12f, 0.03f));
        }, 0.6f);
        pen.fill([](float x, float y) {
            static const float front[8] = {-0.82f, -0.10f, 0.92f, -0.10f, 0.74f, 0.66f, -0.82f, 0.66f};
            return poly(x, y, front);
        });
        break;
    case Icon::files:  // two sheets, the front one with a picture
        pen.fill([](float x, float y) {
            return cut(slab(x, y, 0.20f, -0.20f, 0.52f, 0.60f, 0.06f), slab(x, y, -0.20f, 0.18f, 0.62f, 0.70f, 0.06f));
        }, 0.55f);
        pen.fill([](float x, float y) {
            static const float hill[6] = {-0.60f, 0.62f, -0.24f, 0.10f, 0.20f, 0.62f};
            const float d = cut(slab(x, y, -0.20f, 0.18f, 0.52f, 0.60f, 0.06f), poly(x, y, hill));
            return cut(d, disc(x, y, 0.06f, -0.14f, 0.13f));
        });
        break;
    case Icon::code:
        pen.fill([](float x, float y) {
            const float ax = std::fabs(x);
            return std::min(bar(ax, y, 0.44f, -0.44f, 0.84f, 0, 0.105f), bar(ax, y, 0.84f, 0, 0.44f, 0.44f, 0.105f));
        });
        pen.fill([](float x, float y) { return bar(x, y, 0.16f, -0.62f, -0.16f, 0.62f, 0.085f); }, 0.6f);
        break;
    case Icon::import:  // an arrow into a tray
        pen.fill([](float x, float y) {
            static const float head[6] = {-0.42f, -0.10f, 0.42f, -0.10f, 0, 0.36f};
            return std::min(slab(x, y, 0, -0.46f, 0.14f, 0.40f, 0.03f), poly(x, y, head));
        });
        pen.fill([](float x, float y) {
            return cut(slab(x, y, 0, 0.44f, 0.80f, 0.38f, 0.08f), slab(x, y, 0, 0.26f, 0.60f, 0.36f, 0.04f));
        }, 0.65f);
        break;
    case Icon::save:  // out of the game, into a file
        pen.fill([](float x, float y) {
            static const float head[6] = {-0.42f, -0.36f, 0.42f, -0.36f, 0, -0.84f};
            return std::min(slab(x, y, 0, -0.08f, 0.14f, 0.36f, 0.03f), poly(x, y, head));
        });
        pen.fill([](float x, float y) {
            return cut(slab(x, y, 0, 0.44f, 0.80f, 0.38f, 0.08f), slab(x, y, 0, 0.26f, 0.60f, 0.36f, 0.04f));
        }, 0.65f);
        break;
    case Icon::card:  // a driver's card
        pen.fill([](float x, float y) {
            float d = slab(x, y, 0, 0, 0.86f, 0.62f, 0.10f);
            d = cut(d, std::min(disc(x, y, -0.42f, -0.14f, 0.17f), cut(disc(x, y, -0.42f, 0.42f, 0.30f), slab(x, y, -0.42f, 0.62f, 0.4f, 0.22f, 0.01f))));
            for (int i = 0; i < 3; ++i) d = cut(d, slab(x, y, i == 2 ? 0.28f : 0.38f, -0.26f + 0.26f * float(i), i == 2 ? 0.20f : 0.30f, 0.055f, 0.02f));
            return d;
        });
        break;
    case Icon::sound:
        pen.fill([](float x, float y) {
            static const float cone[8] = {-0.44f, -0.22f, 0.02f, -0.66f, 0.02f, 0.66f, -0.44f, 0.22f};
            return std::min(poly(x, y, cone), slab(x, y, -0.62f, 0, 0.22f, 0.22f, 0.04f));
        });
        for (int i = 0; i < 2; ++i)
            pen.fill([i](float x, float y) {
                const float a = std::fabs(std::atan2(y, x));
                return a < 0.85f ? ring(x, y, 0, 0, 0.44f + 0.30f * float(i), 0.075f) : 1.f;
            }, i ? 0.45f : 0.75f);
        break;
    case Icon::burst:  // a special weapon going off
        pen.fill([](float x, float y) {
            float u, v;
            sliced(x, y, 8, 0.2f, u, v);
            const float r = (int(std::floor((std::atan2(y, x) - 0.2f + 4 * kPi) / (kPi / 4) + 0.5f)) & 1) ? 0.92f : 0.66f;
            const float spike[6] = {0.12f, -0.26f, r, 0, 0.12f, 0.26f};
            return cut(std::min(disc(x, y, 0, 0, 0.38f), poly(u, v, spike)), disc(x, y, 0, 0, 0.22f));
        });
        pen.fill([](float x, float y) { return disc(x, y, 0, 0, 0.12f); }, 0.7f);
        break;
    case Icon::pencil:
        pen.fill([](float x, float y) {
            float u, v;
            turned(x, y, -kPi / 4, u, v);
            static const float tip[6] = {-0.92f, 0, -0.56f, -0.20f, -0.56f, 0.20f};
            return std::min(poly(u, v, tip), slab(u, v, 0.02f, 0, 0.48f, 0.20f, 0.02f));
        });
        pen.fill([](float x, float y) {
            float u, v;
            turned(x, y, -kPi / 4, u, v);
            return slab(u, v, 0.74f, 0, 0.16f, 0.20f, 0.05f);
        }, 0.6f);
        break;
    case Icon::info:
        pen.fill([](float x, float y) {
            float d = disc(x, y, 0, 0, 0.84f);
            d = cut(d, disc(x, y, 0, -0.42f, 0.125f));
            return cut(d, slab(x, y, 0, 0.16f, 0.10f, 0.34f, 0.03f));
        });
        break;
    case Icon::wrench:  // built again
        pen.fill([](float x, float y) {
            const float d = std::min(arrow_arc(x, y, 0.62f, 0.10f, -2.7f, -0.45f), arrow_arc(-x, -y, 0.62f, 0.10f, -2.7f, -0.45f));
            return d;
        });
        pen.fill([](float x, float y) { return slab(x, y, 0, 0, 0.18f, 0.18f, 0.04f); }, 0.6f);
        break;
    case Icon::reset:
        pen.fill([](float x, float y) { return arrow_arc(-x, y, 0.60f, 0.11f, -kPi * 1.15f, 0.55f); });
        pen.fill([](float x, float y) { return disc(x, y, 0, 0, 0.14f); }, 0.6f);
        break;
    case Icon::power:
        pen.fill([](float x, float y) {
            const float a = std::fabs(std::atan2(x, -y));
            return a > 0.62f ? ring(x, y, 0, 0.06f, 0.64f, 0.105f) : 1.f;
        }, 0.75f);
        pen.fill([](float x, float y) { return slab(x, y, 0, -0.42f, 0.105f, 0.42f, 0.04f); });
        break;
    case Icon::monitor:
        pen.fill([](float x, float y) {
            return cut(slab(x, y, 0, -0.16f, 0.86f, 0.58f, 0.08f), slab(x, y, 0, -0.18f, 0.70f, 0.42f, 0.03f));
        });
        pen.fill([](float x, float y) {
            static const float shine[8] = {-0.54f, -0.46f, -0.06f, -0.46f, -0.36f, 0.12f, -0.54f, 0.12f};
            return std::min({slab(x, y, 0, 0.54f, 0.12f, 0.14f, 0.01f), slab(x, y, 0, 0.72f, 0.40f, 0.075f, 0.03f), poly(x, y, shine)});
        }, 0.55f);
        break;
    case Icon::chip:
        pen.fill([](float x, float y) {
            const float d = cut(slab(x, y, 0, 0, 0.54f, 0.54f, 0.08f), slab(x, y, 0, 0, 0.30f, 0.30f, 0.04f));
            return std::min(d, slab(x, y, 0, 0, 0.18f, 0.18f, 0.03f));
        });
        pen.fill([](float x, float y) {
            const float ax = std::fabs(x), ay = std::fabs(y);
            float d = 1.f;
            for (float o : {0.f, 0.32f}) d = std::min({d, slab(ax, ay, o, 0.74f, 0.065f, 0.14f, 0.02f), slab(ax, ay, 0.74f, o, 0.14f, 0.065f, 0.02f)});
            return d;
        }, 0.65f);
        break;
    case Icon::resolution:  // coarse to fine
        pen.fill([](float x, float y) {
            return std::min(slab(x, y, -0.44f, -0.44f, 0.38f, 0.38f, 0.03f), slab(x, y, 0.44f, -0.44f, 0.38f, 0.38f, 0.03f)) + (x > 0 && std::fmod(x + 2.f, 0.29f) < 0.07f ? 1.f : 0.f);
        }, 0.45f);
        pen.fill([](float x, float y) {
            const float d = slab(x, y, 0, 0.44f, 0.82f, 0.38f, 0.03f), step = 0.205f;
            const float gx = std::fabs(std::fmod(x + 0.82f + step * 4, step) - step / 2), gy = std::fabs(std::fmod(y + 4 * step - 0.06f, step) - step / 2);
            return std::max(d, std::max(gx, gy) - 0.075f);
        });
        break;
    case Icon::widescreen:
        pen.fill([](float x, float y) {
            return cut(slab(x, y, 0, 0, 0.92f, 0.52f, 0.08f), slab(x, y, 0, 0, 0.77f, 0.37f, 0.03f));
        });
        pen.fill([](float x, float y) {
            const float ax = std::fabs(x);
            static const float tip[6] = {0.62f, 0, 0.36f, -0.20f, 0.36f, 0.20f};
            return std::min(poly(ax, y, tip), slab(x, y, 0, 0, 0.36f, 0.06f, 0.01f));
        }, 0.7f);
        break;
    case Icon::pixels:
        for (int i = 0; i < 9; ++i) {
            const float x0 = -0.56f + 0.56f * float(i % 3), y0 = -0.56f + 0.56f * float(i / 3);
            const bool lit = i == 0 || i == 2 || i == 4 || i == 7;
            pen.fill([=](float x, float y) { return slab(x, y, x0, y0, 0.235f, 0.235f, 0.04f); }, lit ? 1.f : 0.32f);
        }
        break;
    case Icon::fullscreen:
        pen.fill([](float x, float y) {
            const float ax = std::fabs(x), ay = std::fabs(y);
            return std::min(slab(ax, ay, 0.58f, 0.74f, 0.24f, 0.10f, 0.02f), slab(ax, ay, 0.74f, 0.58f, 0.10f, 0.24f, 0.02f));
        });
        pen.fill([](float x, float y) { return slab(x, y, 0, 0, 0.38f, 0.28f, 0.05f); }, 0.5f);
        break;
    case Icon::option:
    case Icon::gauge:
        pen.fill([](float x, float y) {
            const float a = std::fabs(std::atan2(x, -(y - 0.16f)));
            return a < 2.05f ? ring(x, y, 0, 0.16f, 0.72f, 0.11f) : 1.f;
        }, 0.6f);
        pen.fill([](float x, float y) {
            static const float hand[8] = {-0.09f, 0.06f, 0.46f, -0.44f, 0.52f, -0.38f, 0.10f, 0.26f};
            return std::min(disc(x, y, 0, 0.16f, 0.17f), poly(x, y, hand));
        });
        break;
    case Icon::bolt:
        pen.fill([](float x, float y) {
            static const float up[6] = {0.22f, -0.92f, -0.56f, 0.12f, 0.10f, 0.12f}, down[6] = {-0.22f, 0.92f, 0.56f, -0.12f, -0.10f, -0.12f};
            return std::min(poly(x, y, up), poly(x, y, down));
        });
        break;
    case Icon::colour:  // light, mixed
        for (int i = 0; i < 3; ++i) {
            const float a = -kPi / 2 + float(i) * 2 * kPi / 3, x0 = std::cos(a) * 0.32f, y0 = std::sin(a) * 0.32f + 0.05f;
            pen.fill([=](float x, float y) { return disc(x, y, x0, y0, 0.46f); }, 0.45f);
        }
        break;
    case Icon::vertices:
        pen.fill([](float x, float y) {
            static const float tri[6] = {0, -0.62f, 0.66f, 0.54f, -0.66f, 0.54f};
            return poly(x, y, tri);
        }, 0.36f);
        pen.fill([](float x, float y) {
            const float d = std::min(bar(x, y, 0, -0.62f, 0.66f, 0.54f, 0.06f), std::min(bar(x, y, 0.66f, 0.54f, -0.66f, 0.54f, 0.06f), bar(x, y, -0.66f, 0.54f, 0, -0.62f, 0.06f)));
            return std::min(d, std::min(disc(x, y, 0, -0.62f, 0.19f), disc(std::fabs(x), y, 0.66f, 0.54f, 0.19f)));
        });
        break;
    case Icon::floor:  // tiles running into the distance
        pen.fill([](float x, float y) {
            static const float ground[8] = {-0.34f, -0.50f, 0.34f, -0.50f, 0.92f, 0.58f, -0.92f, 0.58f};
            return poly(x, y, ground);
        }, 0.30f);
        pen.fill([](float x, float y) {
            float d = 1e3f;
            for (int i = 0; i < 4; ++i) {
                const float k = float(i) / 1.5f - 1.f;
                d = std::min(d, bar(x, y, 0.34f * k, -0.50f, 0.92f * k, 0.58f, 0.055f));
            }
            for (const float v : {-0.50f, -0.24f, 0.58f}) {
                const float w = 0.34f + 0.58f * (v + 0.50f) / 1.08f;
                d = std::min(d, bar(x, y, -w, v, w, v, 0.055f));
            }
            return d;
        });
        break;
    case Icon::remove:
        pen.fill([](float x, float y) {
            const float ax = std::fabs(x), ay = std::fabs(y);
            return cut(disc(x, y, 0, 0, 0.80f), bar(ax, ay, 0, 0, 0.32f, 0.32f, 0.105f));
        });
        break;
    case Icon::dice:
        pen.fill([](float x, float y) {
            float u, v;
            turned(x, y, -0.2f, u, v);
            float d = slab(u, v, 0, 0, 0.66f, 0.66f, 0.16f);
            d = cut(d, disc(u, v, 0, 0, 0.12f));
            return cut(d, disc(std::fabs(u), std::fabs(v), 0.36f, 0.36f, 0.12f));
        });
        break;
    case Icon::more:
        pen.fill([](float x, float y) { return std::min(disc(x, y, 0, 0, 0.17f), disc(std::fabs(x), y, 0.56f, 0, 0.17f)); });
        break;
    case Icon::back:
        pen.fill([](float x, float y) {
            static const float tip[6] = {-0.82f, 0, -0.18f, -0.54f, -0.18f, 0.54f};
            return std::min(poly(x, y, tip), slab(x, y, 0.28f, 0, 0.50f, 0.17f, 0.03f));
        });
        break;
    case Icon::motion:
        for (int i = 0; i < 3; ++i)
            pen.fill([i](float x, float y) {
                const float y0 = -0.46f + 0.46f * float(i), w = y0 + 0.14f * std::sin(x * 3.6f + float(i) * 0.9f);
                return std::max(std::fabs(y - w) * 0.9f - 0.095f, std::fabs(x) - 0.84f);
            }, i == 1 ? 1.f : 0.6f);
        break;
    case Icon::globe:
        pen.fill([](float x, float y) {
            float d = disc(x, y, 0, 0, 0.84f);
            const float e = std::hypot(x / 0.42f, y / 0.84f) - 1.f;
            d = cut(d, std::fabs(e) * 0.36f - 0.045f);
            d = cut(d, std::fabs(x) - 0.045f);
            return cut(d, std::fabs(std::fabs(y) - 0.32f) - 0.045f);
        });
        break;
    case Icon::trophy:
        pen.fill([](float x, float y) {
            static const float cup[8] = {-0.46f, -0.80f, 0.46f, -0.80f, 0.34f, -0.10f, -0.34f, -0.10f};
            return std::min({poly(x, y, cup), disc(x, y, 0, -0.10f, 0.33f), slab(x, y, 0, 0.32f, 0.09f, 0.24f, 0.01f), slab(x, y, 0, 0.68f, 0.44f, 0.12f, 0.03f)});
        });
        pen.fill([](float x, float y) {
            return cut(ring(std::fabs(x), y, 0.48f, -0.46f, 0.25f, 0.07f), slab(x, y, 0, -0.45f, 0.44f, 0.40f, 0.01f));
        }, 0.6f);
        break;
    case Icon::person:
        pen.fill([](float x, float y) { return disc(x, y, 0, -0.38f, 0.34f); });
        pen.fill([](float x, float y) { return cut(slab(x, y, 0, 0.56f, 0.68f, 0.46f, 0.40f), slab(x, y, 0, 0.98f, 1.f, 0.20f, 0.f)); }, 0.7f);
        break;
    case Icon::search:
        pen.fill([](float x, float y) { return std::min(ring(x, y, -0.18f, -0.18f, 0.48f, 0.12f), bar(x, y, 0.22f, 0.22f, 0.72f, 0.72f, 0.14f)); });
        break;
    case Icon::chat:
        pen.fill([](float x, float y) {
            static const float tail[6] = {-0.44f, 0.30f, -0.02f, 0.30f, -0.46f, 0.80f};
            float d = std::min(slab(x, y, 0, -0.12f, 0.84f, 0.54f, 0.22f), poly(x, y, tail));
            for (int i = 0; i < 3; ++i) d = cut(d, disc(x, y, -0.40f + 0.40f * float(i), -0.12f, 0.11f));
            return d;
        });
        break;
    case Icon::picture:
        pen.fill([](float x, float y) { return std::fabs(slab(x, y, 0, 0, 0.76f, 0.62f, 0.10f)) - 0.09f; });
        pen.fill([](float x, float y) {
            static const float hill[6] = {-0.56f, 0.42f, -0.12f, -0.14f, 0.30f, 0.42f}, far_hill[6] = {0.02f, 0.42f, 0.32f, 0.04f, 0.58f, 0.42f};
            return std::min(disc(x, y, 0.32f, -0.26f, 0.13f), std::min(poly(x, y, hill), poly(x, y, far_hill)));
        }, 0.75f);
        break;
    case Icon::no_entry:
        pen.fill([](float x, float y) { return std::min(ring(x, y, 0, 0, 0.68f, 0.11f), bar(x, y, -0.46f, -0.46f, 0.46f, 0.46f, 0.10f)); });
        break;
    case Icon::target:  // find a match
        pen.fill([](float x, float y) {
            const float ax = std::fabs(x), ay = std::fabs(y);
            const float cross = std::min(slab(ax, ay, 0.70f, 0, 0.24f, 0.08f, 0.02f), slab(ax, ay, 0, 0.70f, 0.08f, 0.24f, 0.02f));
            return std::min(cut(ring(x, y, 0, 0, 0.60f, 0.095f), std::min(ax, ay) - 0.15f), cross);
        });
        pen.fill([](float x, float y) { return disc(x, y, 0, 0, 0.17f); }, 0.8f);
        break;
    }
}

}  // namespace nativetm::launcher
