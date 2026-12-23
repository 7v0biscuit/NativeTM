#include "mr.h"
#include "painted.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>

namespace nativetm::vehicles {
namespace {

constexpr size_t kMaxParts = 240, kFarParts = 60, kFarFaces = 110;
constexpr int kPage = 256;  // texels across a page in 16 colours

Vec3 less(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 plus(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 times(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
Vec3 unit(Vec3 a) {
    const float n = std::sqrt(dot(a, a));
    return n > 0 ? times(a, 1 / n) : Vec3{};
}

// A face on its way: corners in the order around it, in the new game's size.
struct Shape {
    std::vector<Vec3> at;                       // 3 or 4, going round
    std::vector<std::array<float, 2>> uv;
    int texture = -1;
    std::array<uint8_t, 3> colour{128, 128, 128};
    bool one_sided = false;
    int wheel = -1;
    Vec3 normal, middle;                        // normal points at whoever sees its front
    float area = 0;
    int box = -1;
    void measure() {
        middle = {};
        for (const Vec3& p : at) middle = plus(middle, times(p, 1.f / float(at.size())));
        Vec3 n;
        for (size_t i = 0; i < at.size(); ++i) n = plus(n, cross(less(at[i], middle), less(at[(i + 1) % at.size()], middle)));
        area = std::sqrt(dot(n, n)) / 2;
        normal = unit(n);
    }
};

bool same(Vec3 a, Vec3 b) { return std::fabs(a.x - b.x) < 0.51f && std::fabs(a.y - b.y) < 0.51f && std::fabs(a.z - b.z) < 0.51f; }

// `middle`: the point of the car that goes to the middle.
std::vector<Shape> shapes_of(const Vehicle& car, float scale, Vec3 middle) {
    // The four wheels at the corners; a car with others keeps them still.
    std::array<int, 4> wheel{-1, -1, -1, -1};
    const Vec3 centre{(car.low.x + car.high.x) / 2, (car.low.y + car.high.y) / 2, 0};
    const auto middle_of = [](const Part& p) {
        Vec3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
        for (const Vec3& v : p.vertices) {
            const Vec3 q = p.place.apply(v);
            lo = {std::min(lo.x, q.x), std::min(lo.y, q.y), std::min(lo.z, q.z)};
            hi = {std::max(hi.x, q.x), std::max(hi.y, q.y), std::max(hi.z, q.z)};
        }
        return times(plus(lo, hi), 0.5f);
    };
    std::map<size_t, int> corner;
    int wheels = 0;
    for (size_t i = 0; i < car.parts.size(); ++i) {
        if (!car.parts[i].wheel || car.parts[i].light) continue;
        ++wheels;
        const Vec3 m = middle_of(car.parts[i]);
        const int k = (m.y < centre.y ? 2 : 0) + (m.x > centre.x ? 1 : 0);
        if (wheel[size_t(k)] < 0) wheel[size_t(k)] = int(i), corner[i] = k;
    }
    if (wheels != 4 || corner.size() != 4) corner.clear();
    const Vec3 origin{middle.x, middle.y, car.low.z};
    std::vector<Shape> out;
    for (size_t p = 0; p < car.parts.size(); ++p) {
        const Part& part = car.parts[p];
        if (part.light) continue;
        const bool turns = corner.count(p) != 0;
        const Vec3 hub = times(less(middle_of(part), origin), scale);
        for (const Face& f : part.faces) {
            if (f.blend == Blend::add || f.blend == Blend::subtract) continue;
            Shape s;
            static constexpr int round[4] = {0, 1, 3, 2};
            std::array<int, 3> colour{};
            for (int c = 0; c < f.corners; ++c) {
                const size_t k = size_t(f.corners == 4 ? round[c] : c);
                const Vec3 q = times(less(part.place.apply(part.vertices[f.vertex[k]]), origin), scale);
                for (size_t i = 0; i < 3; ++i) colour[i] += f.colour[k][i];
                if (!s.at.empty() && (same(q, s.at.back()) || same(q, s.at.front()))) continue;
                s.at.push_back(q);
                s.uv.push_back(f.uv[k]);
            }
            if (s.at.size() < 3) continue;
            for (size_t i = 0; i < 3; ++i) s.colour[i] = uint8_t(colour[i] / f.corners);
            s.texture = f.texture;
            s.one_sided = f.one_sided;
            s.measure();
            if (s.area < 0.25f) continue;
            if (turns) {
                // A wheel is painted as one piece, so its far side must not show.
                s.wheel = corner[p];
                Vec3 out_from = less(s.middle, hub);
                if (std::fabs(s.normal.x) > 0.7f) out_from = {out_from.x, 0, 0};
                if (dot(s.normal, out_from) < 0) {
                    std::reverse(s.at.begin(), s.at.end());
                    std::reverse(s.uv.begin(), s.uv.end());
                    s.measure();
                }
                s.one_sided = true;
            }
            out.push_back(std::move(s));
        }
    }
    return out;
}

// Strips of triangles become four-cornered faces again where they were one.
void join_triangles(std::vector<Shape>& all) {
    std::vector<uint8_t> gone(all.size(), 0);
    for (size_t i = 0; i < all.size(); ++i) {
        if (gone[i] || all[i].at.size() != 3) continue;
        for (size_t j = i + 1; j < std::min(all.size(), i + 6); ++j) {
            const Shape &a = all[i], &b = all[j];
            if (gone[j] || b.at.size() != 3 || b.texture != a.texture || b.wheel != a.wheel || b.one_sided != a.one_sided) continue;
            if (std::fabs(int(a.colour[0]) - int(b.colour[0])) > 12 || std::fabs(int(a.colour[1]) - int(b.colour[1])) > 12) continue;
            // The corner of each that the other doesn't have.
            int own = -1, other = -1, shared = 0;
            for (int k = 0; k < 3; ++k) {
                bool here = false;
                for (int l = 0; l < 3; ++l)
                    if (same(a.at[size_t(k)], b.at[size_t(l)]) && std::fabs(a.uv[size_t(k)][0] - b.uv[size_t(l)][0]) < 1.5f &&
                        std::fabs(a.uv[size_t(k)][1] - b.uv[size_t(l)][1]) < 1.5f)
                        here = true;
                here ? ++shared : own = k;
            }
            for (int l = 0; l < 3; ++l) {
                bool here = false;
                for (int k = 0; k < 3; ++k) here = here || same(a.at[size_t(k)], b.at[size_t(l)]);
                if (!here) other = l;
            }
            if (shared != 2 || own < 0 || other < 0) continue;
            const float lean = dot(a.normal, b.normal);
            if (a.one_sided ? lean < 0.985f : std::fabs(lean) < 0.985f) continue;
            Shape q = a;
            q.at = {a.at[size_t(own)], a.at[size_t((own + 1) % 3)], b.at[size_t(other)], a.at[size_t((own + 2) % 3)]};
            q.uv = {a.uv[size_t(own)], a.uv[size_t((own + 1) % 3)], b.uv[size_t(other)], a.uv[size_t((own + 2) % 3)]};
            bool convex = true;
            for (size_t k = 0; k < 4; ++k)
                convex = convex && dot(cross(less(q.at[(k + 1) % 4], q.at[k]), less(q.at[(k + 2) % 4], q.at[(k + 1) % 4])), a.normal) > 0;
            if (!convex) continue;
            q.measure();
            all[i] = q;
            gone[j] = 1;
            break;
        }
    }
    size_t n = 0;
    for (size_t i = 0; i < all.size(); ++i)
        if (!gone[i]) {
            if (n != i) all[n] = std::move(all[i]);
            ++n;
        }
    all.resize(n);
}

// ---- The picture ----------------------------------------------------------

struct Box {
    int texture = -1, x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    std::array<uint8_t, 3> colour{};
    int at_x = 0, at_y = 0, w = 1, h = 1;  // texels
    int palette = 0;
    int width() const { return x1 - x0 + 1; }
    int height() const { return y1 - y0 + 1; }
};

uint16_t pixel_of(const Vehicle& car, const Box& b, int x, int y) {
    uint32_t c = 0xFFFFFFFFu;
    float gain = 1;
    if (b.texture >= 0) {
        const Texture& t = car.textures[size_t(b.texture)];
        const int u = std::clamp(b.x0 + (x * 2 + 1) * b.width() / (b.w * 2), 0, t.width - 1);
        const int v = std::clamp(b.y0 + (y * 2 + 1) * b.height() / (b.h * 2), 0, t.height - 1);
        c = t.pixels[size_t(v * t.width + u)];
        if (c >> 24 < 128) return 0;
        gain = 1.f / 128;
    } else {
        gain = 1.f / 255;
    }
    uint16_t out = 0;
    for (int k = 0; k < 3; ++k) {
        const float v = float(c >> (8 * k) & 255) * float(b.colour[size_t(k)]) * gain;
        out = uint16_t(out | uint16_t(std::clamp(int(v / 8), 0, 31)) << (5 * k));
    }
    return out ? out : 1;
}

struct Group {  // boxes that share a palette
    std::map<uint16_t, int> count;
    std::vector<uint16_t> colours;  // up to 15, after the clear one
    std::array<float, 3> mean() const {
        std::array<float, 3> m{};
        float n = 0;
        for (const auto& [c, k] : count) {
            for (size_t i = 0; i < 3; ++i) m[i] += float(c >> (5 * i) & 31) * float(k);
            n += float(k);
        }
        for (float& v : m) v /= std::max(1.f, n);
        return m;
    }
};

void choose_colours(Group& g) {
    std::vector<std::vector<std::pair<uint16_t, int>>> sets(1);
    for (const auto& c : g.count) sets[0].push_back(c);
    const auto widest = [](const std::vector<std::pair<uint16_t, int>>& s) {
        std::pair<int, int> best{0, 0};
        for (int k = 0; k < 3; ++k) {
            int lo = 31, hi = 0;
            for (const auto& c : s) lo = std::min(lo, c.first >> (5 * k) & 31), hi = std::max(hi, c.first >> (5 * k) & 31);
            if (hi - lo > best.first) best = {hi - lo, k};
        }
        return best;
    };
    while (sets.size() < 15) {
        size_t pick = sets.size();
        int best = 0;
        for (size_t i = 0; i < sets.size(); ++i)
            if (const int w = widest(sets[i]).first; w > best) best = w, pick = i;
        if (pick == sets.size()) break;
        auto& s = sets[pick];
        const int k = widest(s).second;
        std::stable_sort(s.begin(), s.end(), [k](auto a, auto b) { return (a.first >> (5 * k) & 31) < (b.first >> (5 * k) & 31); });
        long total = 0, run = 0;
        for (const auto& c : s) total += c.second;
        size_t cut = 1;
        for (size_t i = 0; i + 1 < s.size(); ++i) {
            run += s[i].second;
            cut = i + 1;
            if (run * 2 >= total) break;
        }
        std::vector<std::pair<uint16_t, int>> rest(s.begin() + long(cut), s.end());
        s.resize(cut);
        sets.push_back(std::move(rest));
    }
    for (const auto& s : sets) {
        long n = 0, sum[3] = {0, 0, 0};
        for (const auto& c : s) {
            n += c.second;
            for (int k = 0; k < 3; ++k) sum[k] += long(c.first >> (5 * k) & 31) * c.second;
        }
        if (!n) continue;
        const uint16_t mean = uint16_t((sum[0] + n / 2) / n | (sum[1] + n / 2) / n << 5 | (sum[2] + n / 2) / n << 10);
        g.colours.push_back(mean ? mean : 1);
    }
}

int nearest(const std::vector<uint16_t>& list, uint16_t c) {
    int best = 1 << 30, at = 0;
    for (size_t i = 0; i < list.size(); ++i) {
        int d = 0;
        for (int k = 0; k < 3; ++k) {
            const int e = (list[i] >> (5 * k) & 31) - (c >> (5 * k) & 31);
            d += e * e;
        }
        if (d < best) best = d, at = int(i);
    }
    return at + 1;
}

constexpr int kShadow = 32;

// The vehicle seen from above, soft at the edges, its front at the top.
std::vector<uint8_t> shadow_of(const std::vector<Shape>& shapes, const Vec3& half) {
    constexpr int kFine = 4, n = kShadow * kFine, edge = 2 * kFine;
    std::vector<uint8_t> under(size_t(n * n));
    const auto across = [&](const Vec3& p) { return std::array<float, 2>{float(edge) + (p.x / half.x + 1) / 2 * float(n - 2 * edge), float(edge) + (1 - p.y / half.y) / 2 * float(n - 2 * edge)}; };
    for (const Shape& s : shapes)
        for (size_t t = 2; t < s.at.size(); ++t) {
            const auto a = across(s.at[0]), b = across(s.at[t - 1]), c = across(s.at[t]);
            const float all = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
            if (std::fabs(all) < 0.01f) continue;
            const auto from = [&](size_t k) { return std::max(0, int(std::floor(std::min({a[k], b[k], c[k]})))); };
            const auto to = [&](size_t k) { return std::min(n - 1, int(std::ceil(std::max({a[k], b[k], c[k]})))); };
            for (int y = from(1); y <= to(1); ++y)
                for (int x = from(0); x <= to(0); ++x) {
                    const float px = float(x) + 0.5f, py = float(y) + 0.5f;
                    const float u = ((px - a[0]) * (c[1] - a[1]) - (py - a[1]) * (c[0] - a[0])) / all;
                    const float v = ((b[0] - a[0]) * (py - a[1]) - (b[1] - a[1]) * (px - a[0])) / all;
                    if (u >= 0 && v >= 0 && u + v <= 1) under[size_t(y * n + x)] = 1;
                }
        }
    std::vector<uint8_t> out(size_t(kShadow * kShadow));
    for (int y = 0; y < kShadow; ++y)
        for (int x = 0; x < kShadow; ++x) {
            int dark = 0, seen = 0;
            for (int j = y * kFine - kFine; j < y * kFine + 2 * kFine; ++j)
                for (int i = x * kFine - kFine; i < x * kFine + 2 * kFine; ++i, ++seen)
                    if (i >= 0 && j >= 0 && i < n && j < n) dark += under[size_t(j * n + i)];
            out[size_t(y * kShadow + x)] = uint8_t(dark * 15 / seen);
        }
    return out;
}

class Picture {
public:
    // `shadow`: how dark each of its 32 x 32 texels is, 0 to 15; empty for none.
    Picture(const Vehicle& car, PaintedCar& out, std::vector<uint8_t> shadow, int most_palettes)
        : car_(car), out_(out), shadow_(std::move(shadow)), most_(most_palettes) {}

    int box(const Shape& s) {
        Box b;
        b.texture = s.texture;
        for (size_t k = 0; k < 3; ++k) b.colour[k] = uint8_t(std::min(255, (s.colour[k] + 8) / 16 * 16));
        if (s.texture >= 0) {
            b.x0 = b.y0 = 1 << 20, b.x1 = b.y1 = -1;
            for (const auto& uv : s.uv) {
                b.x0 = std::min(b.x0, int(uv[0])), b.x1 = std::max(b.x1, int(uv[0]));
                b.y0 = std::min(b.y0, int(uv[1])), b.y1 = std::max(b.y1, int(uv[1]));
            }
        }
        for (size_t i = 0; i < boxes.size(); ++i) {
            Box& o = boxes[i];
            if (o.texture != b.texture || o.colour != b.colour || b.x0 > o.x1 || o.x0 > b.x1 || b.y0 > o.y1 || o.y0 > b.y1) continue;
            o.x0 = std::min(o.x0, b.x0), o.y0 = std::min(o.y0, b.y0);
            o.x1 = std::max(o.x1, b.x1), o.y1 = std::max(o.y1, b.y1);
            return int(i);
        }
        boxes.push_back(b);
        return int(boxes.size()) - 1;
    }

    // Palettes go in the bottom rows, 16 words each; the rest is texels.
    bool draw() {
        const int across = out_.width / 16;
        const int rows = std::clamp((int(boxes.size()) + kept() + across - 1) / across, 1, std::max(1, most_ ? most_ / across : out_.height / 6));
        const int texel_rows = out_.height - rows;
        std::vector<size_t> order(boxes.size());
        std::iota(order.begin(), order.end(), size_t(0));
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return boxes[a].height() > boxes[b].height(); });
        float share = 1;
        while (!place(order, share, texel_rows))
            if ((share *= 0.95f) < 0.02f) return false;
        std::vector<Group> groups;
        for (Box& b : boxes) {
            Group g;
            for (int y = 0; y < b.h; ++y)
                for (int x = 0; x < b.w; ++x)
                    if (const uint16_t c = pixel_of(car_, b, x, y)) ++g.count[c];
            b.palette = int(groups.size());
            groups.push_back(std::move(g));
        }
        while (int(groups.size()) > rows * across - kept()) join(groups);
        for (Group& g : groups) choose_colours(g);
        out_.picture.assign(size_t(out_.width * out_.height), 0);
        for (size_t i = 0; i < groups.size(); ++i)
            for (size_t c = 0; c < groups[i].colours.size(); ++c)
                word(int(i) % across * 16 + int(c) + 1, texel_rows + int(i) / across) = groups[i].colours[c];
        for (const Box& b : boxes)
            for (int y = 0; y < b.h; ++y)
                for (int x = 0; x < b.w; ++x) {
                    const uint16_t c = pixel_of(car_, b, x, y);
                    const int n = c ? nearest(groups[size_t(b.palette)].colours, c) : 0;
                    uint16_t& w = word((b.at_x + x) / 4, b.at_y + y);
                    w = uint16_t(w | n << ((b.at_x + x) % 4 * 4));
                }
        texel_rows_ = texel_rows;
        if (kept()) draw_shadow(rows * across - 1);
        return true;
    }

    PaintedFace face(const Shape& s) const {
        const Box& b = boxes[size_t(s.box)];
        const int across = out_.width / 16;
        PaintedFace f;
        f.corners = int(s.at.size());
        f.one_sided = s.one_sided;
        f.clut = uint16_t((out_.x + b.palette % across * 16) / 16 | (out_.y + texel_rows_ + b.palette / across) << 6);
        f.page = uint16_t((out_.x / 64 + b.at_x / kPage) | (out_.y >= 256 ? 16 : 0));
        for (size_t c = 0; c < s.at.size(); ++c) {
            static constexpr size_t strip[4] = {0, 1, 3, 2};
            const size_t k = s.at.size() == 4 ? strip[c] : c;
            const auto on = [](float t, int from, int width, int w) {
                return width > 1 ? std::clamp(int(std::lround((t - float(from)) * float(w - 1) / float(width - 1))), 0, w - 1) : 0;
            };
            const int u = s.texture < 0 ? 0 : on(s.uv[k][0], b.x0, b.width(), b.w), v = s.texture < 0 ? 0 : on(s.uv[k][1], b.y0, b.height(), b.h);
            f.uv[c] = {uint8_t(b.at_x % kPage + u), uint8_t((out_.y & 255) + b.at_y + v)};
        }
        return f;
    }

    std::vector<Box> boxes;

private:
    int kept() const { return shadow_.empty() ? 0 : 1; }  // palettes

    // In the picture's first corner, with the last palette. The game takes
    // its colours away from the ground's.
    void draw_shadow(int palette) {
        for (int y = 0; y < kShadow; ++y)
            for (int x = 0; x < kShadow; ++x) {
                uint16_t& w = word(x / 4, y);
                w = uint16_t(w | (shadow_[size_t(y * kShadow + x)] & 15) << (x % 4 * 4));
            }
        const int across = out_.width / 16, at_x = palette % across * 16, at_y = texel_rows_ + palette / across;
        for (int i = 1; i < 16; ++i) word(at_x + i, at_y) = uint16_t(0x8000 | (i * 10 + 7) / 15 * 0x421);
        out_.shadow.u0 = 0, out_.shadow.u1 = kShadow - 1;
        out_.shadow.v0 = uint8_t(out_.y & 255), out_.shadow.v1 = uint8_t((out_.y & 255) + kShadow - 1);
        out_.shadow.clut = uint16_t((out_.x + at_x) / 16 | (out_.y + at_y) << 6);
        out_.shadow.page = uint16_t(out_.x / 64 | (out_.y >= 256 ? 16 : 0));
    }

    uint16_t& word(int x, int y) { return out_.picture[size_t(y * out_.width + x)]; }

    bool place(const std::vector<size_t>& order, float share, int rows) {
        const int across = out_.width * 4;
        int x = kept() * kShadow, y = 0, row = x;
        if (row > rows) return false;
        for (size_t i : order) {
            Box& b = boxes[i];
            b.w = b.texture < 0 ? 2 : std::clamp(int(std::ceil(float(b.width()) * share)), 1, kPage);
            b.h = b.texture < 0 ? 2 : std::max(1, int(std::ceil(float(b.height()) * share)));
            if (x / kPage != (x + b.w - 1) / kPage) x = (x / kPage + 1) * kPage;  // a face stays on one page
            if (x + b.w > across) x = 0, y += row, row = 0;
            if (y + b.h > rows) return false;
            b.at_x = x, b.at_y = y;
            x += b.w;
            row = std::max(row, b.h);
        }
        return true;
    }

    void join(std::vector<Group>& groups) {  // the two nearest in colour
        float best = 1e9f;
        size_t a = 0, b = 1;
        std::vector<std::array<float, 3>> means;
        for (const Group& g : groups) means.push_back(g.mean());
        for (size_t i = 0; i < groups.size(); ++i)
            for (size_t j = i + 1; j < groups.size(); ++j) {
                float d = 0;
                for (size_t k = 0; k < 3; ++k) d += (means[i][k] - means[j][k]) * (means[i][k] - means[j][k]);
                if (d < best) best = d, a = i, b = j;
            }
        for (const auto& c : groups[b].count) groups[a].count[c.first] += c.second;
        for (Box& x : boxes) {
            if (x.palette == int(b)) x.palette = int(a);
            else if (x.palette > int(b)) --x.palette;
        }
        groups.erase(groups.begin() + long(b));
    }

    const Vehicle& car_;
    PaintedCar& out_;
    std::vector<uint8_t> shadow_;
    int most_ = 0;
    int texel_rows_ = 0;
};

// ---- Parts and the order they are painted in ------------------------------

struct Piece {
    std::vector<const Shape*> shapes;
    std::vector<Vec3> points;
    Vec3 middle, normal;
    bool flat = false;  // one plane: a side to tell others by
    int wheel = -1;
    void measure() {
        points.clear();
        middle = normal = {};
        float area = 0;
        for (const Shape* s : shapes) {
            points.insert(points.end(), s->at.begin(), s->at.end());
            middle = plus(middle, times(s->middle, s->area));
            const float side = dot(normal, s->normal) < 0 && !s->one_sided ? -1.f : 1.f;
            normal = plus(normal, times(s->normal, s->area * side));
            area += s->area;
        }
        middle = times(middle, 1 / std::max(0.001f, area));
        normal = unit(normal);
        flat = wheel < 0;
    }
};

// Neighbours that lean the same way can be painted in any order, so they
// share a part. The flattest pairs go first.
std::vector<Piece> pieces_of(const std::vector<Shape>& shapes, size_t most) {
    std::vector<Piece> all;
    std::array<int, 4> wheel{-1, -1, -1, -1};
    for (const Shape& s : shapes) {
        if (s.wheel >= 0) {
            int& at = wheel[size_t(s.wheel)];
            if (at < 0) at = int(all.size()), all.emplace_back(), all.back().wheel = s.wheel;
            all[size_t(at)].shapes.push_back(&s);
        } else {
            all.emplace_back();
            all.back().shapes.push_back(&s);
        }
    }
    for (Piece& p : all) p.measure();
    struct Pair {
        float bend;
        size_t a, b;
    };
    std::vector<Pair> pairs;
    for (size_t i = 0; i < all.size(); ++i)
        for (size_t j = i + 1; j < all.size(); ++j) {
            if (all[i].wheel >= 0 || all[j].wheel >= 0) continue;
            int shared = 0;
            for (const Vec3& p : all[i].points)
                for (const Vec3& q : all[j].points) shared += same(p, q);
            if (shared < 2) continue;
            const float lean = dot(all[i].normal, all[j].normal);
            pairs.push_back({1 - std::fabs(lean), i, j});
        }
    std::stable_sort(pairs.begin(), pairs.end(), [](const Pair& a, const Pair& b) { return a.bend < b.bend; });
    std::vector<size_t> root(all.size());
    std::iota(root.begin(), root.end(), size_t(0));
    const auto find = [&](size_t i) {
        while (root[i] != i) i = root[i] = root[root[i]];
        return i;
    };
    size_t left = all.size();
    const auto merge = [&](size_t a, size_t b) {
        all[a].shapes.insert(all[a].shapes.end(), all[b].shapes.begin(), all[b].shapes.end());
        all[b].shapes.clear();
        root[b] = a;
        all[a].measure();
        --left;
    };
    for (const Pair& p : pairs) {
        if (left <= most && p.bend > 0.002f) break;
        const size_t a = find(p.a), b = find(p.b);
        if (a == b || all[a].shapes.size() + all[b].shapes.size() > 12) continue;
        if (p.bend > 0.002f && std::fabs(dot(all[a].normal, all[b].normal)) < 0.5f) continue;
        merge(a, b);
    }
    // Still too many loose bits: the nearest ones together.
    while (left > most) {
        float best = 1e30f;
        size_t a = 0, b = 0;
        for (size_t i = 0; i < all.size(); ++i)
            for (size_t j = i + 1; j < all.size(); ++j) {
                if (all[i].shapes.empty() || all[j].shapes.empty() || all[i].wheel >= 0 || all[j].wheel >= 0) continue;
                const Vec3 d = less(all[i].middle, all[j].middle);
                const float n = dot(d, d) * float(all[i].shapes.size() + all[j].shapes.size());
                if (n < best) best = n, a = i, b = j;
            }
        if (a == b) break;
        merge(a, b);
    }
    std::vector<Piece> out;
    for (Piece& p : all)
        if (!p.shapes.empty()) out.push_back(std::move(p));
    return out;
}

// Where the car is seen from, by the games' four bits: 1: from the right; 8:
// from above; 2: more along the car than across it; 4: from the front, not from
// behind. From how high matters most: the game's own camera sits behind the
// car, a little above it.
struct Eye {
    Vec3 at;
    int weight;
};
std::vector<Eye> viewers(int view, float length) {
    std::vector<Eye> out;
    const float side = view & 1 ? 1.f : -1.f, up = view & 8 ? 1.f : -1.f, along = view & 4 ? 1.f : -1.f;
    static constexpr float ends[3] = {0.60f, 0.85f, 0.98f}, sides[3] = {0.08f, 0.25f, 0.42f};
    static constexpr float heights[3] = {0.10f, 0.35f, 0.70f};
    for (float y : view & 2 ? ends : sides)
        for (float h : heights) {
            const float flat = std::sqrt(1 - h * h), x = std::sqrt(1 - std::min(1.f, y * y));
            Vec3 d{side * x * flat, along * y * (view & 2 ? std::max(flat, 0.55f / y) : flat), up * h};
            d = unit(d);
            for (float far : {1.4f, 4.f}) out.push_back({times(d, far * length), h == 0.35f && view & 8 ? 3 : h < 0.5f ? 2 : 1});
        }
    return out;
}

// How the pieces cover one another from where a view can be: over[i * n + j]
// counts the pixels where i is what should be seen and j is behind it.
struct Cover {
    size_t n = 0;
    std::vector<int> over;
    long seen = 0;  // pixels with anything on them
};

constexpr int kEyePixels = 72;

Cover cover_from(const std::vector<Piece>& all, int view, float length, float middle_height) {
    Cover out;
    out.n = all.size();
    out.over.assign(out.n * out.n, 0);
    struct Hit {
        float z;
        int piece;
    };
    std::vector<std::vector<Hit>> hits(size_t(kEyePixels * kEyePixels));
    for (const Eye& eye : viewers(view, length)) {
        const Vec3 at = plus(eye.at, {0, 0, middle_height});
        const Vec3 look = unit(times(eye.at, -1)), right = unit(cross(look, {0, 0, 1})), up = cross(right, look);
        const float zoom = float(kEyePixels) * 0.80f * std::sqrt(dot(eye.at, eye.at)) / length;
        for (auto& h : hits) h.clear();
        for (size_t i = 0; i < out.n; ++i)
            for (const Shape* s : all[i].shapes) {
                if (s->one_sided && dot(s->normal, less(at, s->middle)) <= 0) continue;
                std::array<Vec3, 4> p;
                bool front = true;
                for (size_t c = 0; c < s->at.size(); ++c) {
                    const Vec3 d = less(s->at[c], at);
                    const float z = dot(d, look);
                    front = front && z > length * 0.02f;
                    p[c] = {dot(d, right) / z * zoom + kEyePixels / 2.f, dot(d, up) / z * zoom + kEyePixels / 2.f, 1 / z};
                }
                if (!front) continue;
                for (size_t t = 2; t < s->at.size(); ++t) {
                    const Vec3 &a = p[0], &b = p[t - 1], &c = p[t];
                    const float twice = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
                    if (std::fabs(twice) < 0.01f) continue;
                    const int x0 = std::max(0, int(std::floor(std::min({a.x, b.x, c.x})))), x1 = std::min(kEyePixels - 1, int(std::max({a.x, b.x, c.x})));
                    const int y0 = std::max(0, int(std::floor(std::min({a.y, b.y, c.y})))), y1 = std::min(kEyePixels - 1, int(std::max({a.y, b.y, c.y})));
                    for (int y = y0; y <= y1; ++y)
                        for (int x = x0; x <= x1; ++x) {
                            const float px = float(x) + 0.5f, py = float(y) + 0.5f;
                            const float v = ((px - a.x) * (c.y - a.y) - (c.x - a.x) * (py - a.y)) / twice;
                            const float w = ((b.x - a.x) * (py - a.y) - (px - a.x) * (b.y - a.y)) / twice;
                            if (v < 0 || w < 0 || v + w > 1) continue;
                            hits[size_t(y * kEyePixels + x)].push_back({1 / (a.z + v * (b.z - a.z) + w * (c.z - a.z)), int(i)});
                        }
                }
            }
        for (const auto& h : hits) {
            if (h.empty()) continue;
            out.seen += eye.weight;
            Hit best = h[0];
            for (const Hit& k : h)
                if (k.z < best.z) best = k;
            for (const Hit& k : h)
                if (k.piece != best.piece && k.z > best.z + length * 0.004f) out.over[size_t(best.piece) * out.n + size_t(k.piece)] += eye.weight;
        }
    }
    return out;
}

// The order, farthest first, that gets the fewest pixels wrong.
std::vector<uint8_t> order_from(const Cover& c, long& wrong) {
    const size_t n = c.n;
    // Whatever covers the least of what is left goes first.
    std::vector<long> score(n, 0);
    for (size_t i = 0; i < n; ++i)
        for (size_t j = 0; j < n; ++j) score[i] += c.over[i * n + j] - c.over[j * n + i];
    std::vector<uint8_t> done(n, 0), out;
    while (out.size() < n) {
        size_t pick = n;
        for (size_t i = 0; i < n; ++i)
            if (!done[i] && (pick == n || score[i] < score[pick])) pick = i;
        done[pick] = 1;
        out.push_back(uint8_t(pick));
        for (size_t j = 0; j < n; ++j) score[j] -= c.over[j * n + pick] - c.over[pick * n + j];
    }
    // Then each is moved to where it does the least harm, until none gains.
    for (int round = 0; round < 12; ++round) {
        bool moved = false;
        for (size_t from = 0; from < n; ++from) {
            const size_t p = out[from];
            long best = 0, sum = 0;
            size_t to = from;
            for (size_t k = from; k-- > 0;) {  // earlier: those it passes are painted over it
                sum += c.over[p * n + out[k]] - c.over[size_t(out[k]) * n + p];
                if (sum < best) best = sum, to = k;
            }
            sum = 0;
            for (size_t k = from + 1; k < n; ++k) {
                sum += c.over[size_t(out[k]) * n + p] - c.over[p * n + out[k]];
                if (sum < best) best = sum, to = k;
            }
            if (to == from) continue;
            out.erase(out.begin() + long(from));
            out.insert(out.begin() + long(to), uint8_t(p));
            moved = true;
        }
        if (!moved) break;
    }
    wrong = 0;
    for (size_t i = 0; i < n; ++i)
        for (size_t j = i + 1; j < n; ++j) wrong += c.over[size_t(out[i]) * n + out[j]];
    return out;
}

std::array<int, 3> placed(Vec3 p) { return {int(std::lround(p.x)), int(std::lround(-p.z)), int(std::lround(p.y))}; }

void finish(const std::vector<Piece>& pieces, const Picture& picture, Vec3 half, PaintedModel& out) {
    for (const Piece& p : pieces) {
        PaintedPart part;
        part.wheel = p.wheel;
        Vec3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
        for (const Vec3& v : p.points) {
            lo = {std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z)};
            hi = {std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z)};
        }
        const Vec3 middle = times(plus(lo, hi), 0.5f), about = p.wheel >= 0 ? middle : Vec3{};
        part.middle = placed(middle);
        std::map<std::array<int, 3>, uint8_t> known;
        for (const Shape* s : p.shapes) {
            PaintedFace f = picture.face(*s);
            static constexpr size_t strip[4] = {0, 1, 3, 2};
            for (size_t c = 0; c < s->at.size(); ++c) {
                std::array<int, 3> at = placed(less(s->at[s->at.size() == 4 ? strip[c] : c], about));
                if (p.wheel >= 0 && p.wheel & 1) at[0] = -at[0], at[2] = -at[2];  // the games turn the right ones round
                const auto it = known.try_emplace(at, uint8_t(part.vertices.size()));
                if (it.second) part.vertices.push_back(at);
                f.vertex[c] = it.first->second;
            }
            part.faces.push_back(f);
        }
        out.parts.push_back(std::move(part));
    }
    long seen = 1, wrong = 0;
    for (int view = 0; view < 16; ++view) {
        const Cover c = cover_from(pieces, view, half.y * 2, half.z);
        long w = 0;
        out.order[size_t(view)] = order_from(c, w);
        seen += c.seen, wrong += w;
    }
    out.wrong = float(wrong) / float(seen);
}

}  // namespace

size_t PaintedModel::faces() const {
    size_t n = 0;
    for (const PaintedPart& p : parts) n += p.faces.size();
    return n;
}
size_t PaintedModel::vertices() const {
    size_t n = 0;
    for (const PaintedPart& p : parts) n += p.vertices.size();
    return n;
}

bool paint_car(const Vehicle& car, float length, int x, int y, int width, int height, PaintedCar& out, std::string& err, bool with_shadow, int most_palettes) {
    out = PaintedCar{};
    out.x = x, out.y = y, out.width = width, out.height = height;
    Vec3 from, to;
    car.body(from, to);
    const float own = to.y - from.y;
    if (own <= 0) {
        err = "the vehicle has no shapes";
        return false;
    }
    out.scale = length / own;
    std::vector<Shape> shapes = shapes_of(car, out.scale, times(plus(from, to), 0.5f));
    join_triangles(shapes);
    if (shapes.empty()) {
        err = "the vehicle has no shapes";
        return false;
    }
    const Vec3 half{(to.x - from.x) * out.scale / 2, length / 2, (to.z - car.low.z) * out.scale / 2};

    // From far away: the biggest faces only, and then just a box.
    std::vector<Shape> far = shapes;
    std::stable_sort(far.begin(), far.end(), [](const Shape& a, const Shape& b) { return a.area > b.area; });
    if (far.size() > kFarFaces) far.resize(kFarFaces);
    std::vector<Shape> box;
    static constexpr int sides[5][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}};
    const Vec3 lo{-half.x, -half.y, 0}, hi{half.x, half.y, half.z * 2};
    for (const auto& d : sides) {
        const Vec3 n{float(d[0]), float(d[1]), float(d[2])};
        std::array<float, 3> sum{};
        float total = 0.001f;
        for (const Shape& s : shapes) {
            const float w = s.area * std::max(0.f, s.one_sided ? dot(s.normal, n) : std::fabs(dot(s.normal, n)));
            Box b;
            b.texture = s.texture, b.colour = s.colour, b.w = b.h = 1;
            if (s.texture >= 0) b.x0 = b.x1 = int((s.uv[0][0] + s.uv[2][0]) / 2), b.y0 = b.y1 = int((s.uv[0][1] + s.uv[2][1]) / 2);
            const uint16_t c = pixel_of(car, b, 0, 0);
            if (!c) continue;
            for (size_t k = 0; k < 3; ++k) sum[k] += float(c >> (5 * k) & 31) * 8 * w;
            total += w;
        }
        Shape s;
        for (size_t k = 0; k < 3; ++k) s.colour[k] = uint8_t(std::clamp(sum[k] / total, 0.f, 255.f));
        const Vec3 mid = times(plus(lo, hi), 0.5f), ext = times(less(hi, lo), 0.45f);
        const Vec3 a = d[0] ? Vec3{0, 1, 0} : Vec3{1, 0, 0}, b = cross(n, a);
        const auto point = [&](float i, float j) {
            const Vec3 v = plus(n, plus(times(a, i), times(b, j)));
            return Vec3{mid.x + v.x * ext.x, mid.y + v.y * ext.y, mid.z + v.z * ext.z};
        };
        s.at = {point(-1, -1), point(1, -1), point(1, 1), point(-1, 1)};
        s.uv.assign(4, {0, 0});
        s.one_sided = true;
        s.measure();
        box.push_back(std::move(s));
    }

    Picture picture(car, out, with_shadow ? shadow_of(shapes, half) : std::vector<uint8_t>(), most_palettes);
    for (auto* list : {&shapes, &far, &box})
        for (Shape& s : *list) picture.box(s);
    // Boxes grow as others join them, so whose is whose is asked at the end.
    for (auto* list : {&shapes, &far, &box})
        for (Shape& s : *list) s.box = picture.box(s);
    if (!picture.draw()) {
        err = "the vehicle's textures don't fit";
        return false;
    }
    finish(pieces_of(shapes, kMaxParts), picture, half, out.near);
    finish(pieces_of(far, kFarParts), picture, half, out.far);
    const float front = half.y * 0.9f, up = half.z;
    out.guns = {placed({-half.x * 0.7f, front, up}), placed({half.x * 0.7f, front, up}), placed({0, front, up * 1.1f})};
    Piece all;
    for (const Shape& s : box) all.shapes.push_back(&s);
    all.measure();
    finish({all}, picture, half, out.box);
    return true;
}

namespace {

void put16(std::vector<uint8_t>& b, int v) { b.push_back(uint8_t(v)), b.push_back(uint8_t(v >> 8)); }
void put32(std::vector<uint8_t>& b, size_t v) { put16(b, int(v & 0xFFFF)), put16(b, int(v >> 16)); }
void set32(std::vector<uint8_t>& b, size_t at, size_t v) {
    for (int k = 0; k < 4; ++k) b[at + size_t(k)] = uint8_t(v >> (8 * k));
}
size_t get32(const std::vector<uint8_t>& b, size_t at) {
    return at + 4 <= b.size() ? size_t(b[at]) | size_t(b[at + 1]) << 8 | size_t(b[at + 2]) << 16 | size_t(b[at + 3]) << 24 : 0;
}

// The layout is in car.cpp.
void put_model(const PaintedModel& m, const PaintedCar& car, std::vector<uint8_t>& b) {
    const size_t start = b.size();
    for (size_t v : {size_t(8), size_t(0), m.parts.size(), m.faces(), m.vertices()}) put32(b, v);
    for (const auto& gun : car.guns) {
        for (int v : gun) put16(b, v);
        put16(b, 0);
    }
    int face = 0, corner = 0;
    for (const PaintedPart& p : m.parts) {
        for (int damaged = 0; damaged < 2; ++damaged)
            for (int v : {face, int(p.faces.size()), corner, int(p.vertices.size())}) put16(b, v);
        for (int v : p.middle) put16(b, v);
        b.push_back(p.wheel >= 0);
        b.push_back(p.wheel >= 0 ? uint8_t(p.wheel) : 255);
        face += int(p.faces.size()), corner += int(p.vertices.size());
    }
    for (const PaintedPart& p : m.parts)
        for (const PaintedFace& f : p.faces) {
            put16(b, 0), b.push_back(0);
            b.push_back(uint8_t((f.corners == 4 ? 0x2C : 0x24) | (f.one_sided ? 0 : 0x80)));
            const int extra[4] = {f.clut, f.page, -1, -1};
            for (size_t c = 0; c < 4; ++c) {
                b.push_back(f.uv[c][0]), b.push_back(f.uv[c][1]);
                if (extra[c] >= 0) put16(b, extra[c]);
            }
            b.insert(b.end(), f.vertex.begin(), f.vertex.end());
        }
    for (const PaintedPart& p : m.parts)
        for (const auto& v : p.vertices) put16(b, v[0]), put16(b, v[1]), put16(b, v[2]), put16(b, 0);
    put32(b, 0);
    set32(b, start + 4, b.size() - start);
    for (const auto& order : m.order) {
        b.push_back(uint8_t(order.size()));
        b.insert(b.end(), order.rbegin(), order.rend());  // nearest first in the file
    }
    while (b.size() % 4) b.push_back(0);
    put32(b, 0);
}

}  // namespace

bool write_car(const PaintedCar& car, const CarNumbers& numbers, const std::vector<uint8_t>& host, std::vector<uint8_t>& out, std::string& err) {
    size_t at[6];
    for (size_t i = 0; i < 6; ++i) at[i] = get32(host, i * 4);
    bool ok = at[0] == 24;
    for (size_t i = 0; i < 6; ++i) ok = ok && at[i] + 44 <= host.size() && (!i || at[i] > at[i - 1]);
    if (!ok) {
        err = "this isn't a Twisted Metal III car file";
        return false;
    }
    out.assign(host.begin(), host.begin() + long(at[1]));
    const auto number = [&](size_t offset, int bytes, long long value) {
        for (int i = 0; value >= 0 && i < bytes; ++i) out[at[0] + offset + size_t(i)] = uint8_t(value >> (8 * i));
    };
    if (at[1] < at[0] + 0x60) {
        err = "this isn't a Twisted Metal III car file";
        return false;
    }
    number(0x18, 4, numbers.engine_power);
    number(0x3C, 2, numbers.ram_damage_given);
    number(0x3E, 2, numbers.ram_damage_taken);
    for (size_t i = 0; i < 9; ++i) number(0x42 + i * 2, 2, numbers.armor);  // by difficulty; the last three are the computer's
    const PaintedModel* const models[3] = {&car.near, &car.far, &car.box};
    for (size_t i = 0; i < 3; ++i) {
        set32(out, 4 + i * 4, out.size());
        put_model(*models[i], car, out);
    }
    set32(out, 16, out.size());
    for (int v : {car.x, car.y, car.width, car.height}) put16(out, v);
    for (uint16_t p : car.picture) put16(out, p);
    // Whatever the host's picture is followed by keeps its distance from it.
    while (out.size() % 4) out.push_back(0);
    put32(out, 0);
    set32(out, 20, out.size());
    out.insert(out.end(), host.begin() + long(at[5]), host.end());
    return true;
}

namespace {

// The model's lists hold all three sizes of the car, one after the other.
struct MrLists {
    std::vector<uint8_t> faces, corners, normals;
    int face = 0, corner = 0, normal = 0;
};

void put_mr_model(const PaintedModel& m, MrLists& lists, MrTree& into) {
    static const char* const wheels[4] = {"fl_wheel", "fr_wheel", "rl_wheel", "rr_wheel"};
    MrTree* groups = into.child("Groups");
    if (!groups) groups = &into.add("Groups");
    groups->values.clear();
    const int first_corner = lists.corner, first_normal = lists.normal;
    for (size_t n = 0; n < m.parts.size(); ++n) {
        const PaintedPart& p = m.parts[n];
        std::vector<std::array<int, 3>> normals;
        for (const PaintedFace& f : p.faces) {
            // One for the whole face: which way it points.
            const auto at = [&](size_t c) { return p.vertices[f.vertex[c]]; };
            const auto a = at(0), b = at(1), c = at(2);
            const double u[3] = {double(b[0] - a[0]), double(b[1] - a[1]), double(b[2] - a[2])};
            const double v[3] = {double(c[0] - a[0]), double(c[1] - a[1]), double(c[2] - a[2])};
            double w[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
            const double size = std::sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
            std::array<int, 3> normal{0, -4096, 0};
            if (size > 0)
                for (size_t i = 0; i < 3; ++i) normal[i] = int(std::lround(w[i] / size * 4096));
            size_t which = 0;
            double best = -2;
            for (size_t i = 0; i < normals.size(); ++i) {
                double d = 0;
                for (size_t k = 0; k < 3; ++k) d += double(normals[i][k]) * normal[k] / (4096. * 4096.);
                if (d > best) best = d, which = i;
            }
            if (best < 0.995 && normals.size() < 250) which = normals.size(), normals.push_back(normal);
            put16(lists.faces, (f.corners == 4 ? 0x2C : 0x24) | (f.one_sided ? 0 : 0x100));
            put16(lists.faces, 0);
            const int extra[4] = {f.clut, f.page, -1, -1};
            for (size_t k = 0; k < 4; ++k) {
                lists.faces.push_back(f.uv[k][0]), lists.faces.push_back(f.uv[k][1]);
                if (extra[k] >= 0) put16(lists.faces, extra[k]);
            }
            lists.faces.insert(lists.faces.end(), f.vertex.begin(), f.vertex.end());
            lists.faces.insert(lists.faces.end(), 4, uint8_t(which));
        }
        for (const auto& v : p.vertices)
            for (int k : {v[0], v[1], v[2], 0}) put16(lists.corners, k);
        for (const auto& v : normals)
            for (int k : {v[0], v[1], v[2], 0}) put16(lists.normals, k);
        std::vector<uint8_t> group;
        for (int damaged = 0; damaged < 2; ++damaged)
            for (int v : {lists.face, int(p.faces.size()), lists.corner, int(p.vertices.size()), lists.normal, int(normals.size())}) put16(group, v);
        for (int v : p.middle) put16(group, v);
        group.push_back(p.wheel >= 0);
        group.push_back(uint8_t(n));
        lists.face += int(p.faces.size()), lists.corner += int(p.vertices.size()), lists.normal += int(normals.size());
        groups->set(p.wheel >= 0 ? wheels[p.wheel] : "part" + std::to_string(n), 3, std::move(group));
    }
    into.set_number("NumFaces", (long long)m.faces());
    into.set_number("NumGroups", (long long)m.parts.size());
    into.set_number("NumVertices", lists.corner - first_corner);
    into.set_number("NumVertexNormals", lists.normal - first_normal);
    std::vector<uint8_t> views;
    for (const auto& order : m.order) {
        views.push_back(uint8_t(order.size()));
        views.insert(views.end(), order.rbegin(), order.rend());  // nearest first in the file
    }
    into.set("viewtable", 3, std::move(views));
}

bool set_first(MrTree& t, const std::string& name, long long value) {
    if (t.value(name)) {
        t.set_number(name, value);
        return true;
    }
    for (MrTree& c : t.children)
        if (set_first(c, name, value)) return true;
    return false;
}

void place(MrValue& matrix, size_t at, const std::array<int, 3>& where) {
    for (size_t i = 0; i < 3 && at + 6 <= matrix.data.size(); ++i)
        matrix.data[at + i * 2] = uint8_t(where[i]), matrix.data[at + i * 2 + 1] = uint8_t(where[i] >> 8);
}

}  // namespace

bool write_mr_car(const PaintedCar& car, const std::vector<std::pair<std::string, long long>>& numbers, const std::vector<uint8_t>& host,
                  std::vector<uint8_t>& out, std::string& err) {
    MrTree root;
    MrTree* display = read_mr_tree(host, root) ? root.child("display") : nullptr;
    MrTree* model = display ? display->child("resolution") : nullptr;
    MrTree* const sizes[3] = {model ? model->child("r0") : nullptr, model ? model->child("r1") : nullptr, model ? model->child("r2") : nullptr};
    if (!sizes[0] || !sizes[1] || !sizes[2]) {
        err = "this isn't a Twisted Metal 4 car file";
        return false;
    }
    MrLists lists;
    put_mr_model(car.near, lists, *sizes[0]);
    put_mr_model(car.far, lists, *sizes[1]);
    put_mr_model(car.box, lists, *sizes[2]);
    model->set("FaceList", 3, lists.faces);
    model->set("VertexList", 3, lists.corners);
    model->set("VertexNormalList", 3, lists.normals);
    model->set_number("NumFaces", lists.face);
    model->set_number("NumVertices", lists.corner);
    model->set_number("NumVertexNormals", lists.normal);
    model->set_number("NumGroups", (long long)(car.near.parts.size() + car.far.parts.size() + car.box.parts.size()));
    std::vector<uint8_t> picture;
    for (int v : {car.x, car.y, car.width, car.height}) put16(picture, v);
    for (uint16_t p : car.picture) put16(picture, p);
    display->set("car.bit", 3, std::move(picture));
    if (car.shadow.clut) {
        std::vector<uint8_t> shadow{car.shadow.u0, car.shadow.v0};
        put16(shadow, car.shadow.clut);
        shadow.push_back(car.shadow.u1), shadow.push_back(car.shadow.v1);
        put16(shadow, car.shadow.page);
        display->set("shadow", 3, std::move(shadow));
    }

    // Shots leave from the new car's own places, and its exhausts are at its back.
    if (MrValue* guns = root.value("machineGuns"); guns && !guns->unpacked)
        for (size_t i = 0; i < 2; ++i) place(*guns, i * 16, car.guns[1 - i]);
    if (MrTree* special = root.child("special")) {
        const std::vector<uint8_t> name = special->contents("name");
        const std::string id(name.begin(), std::find(name.begin(), name.end(), uint8_t(0)));
        if (MrValue* from = id.empty() ? nullptr : root.value(id); from && !from->unpacked && from->data.size() >= 16) place(*from, 0, car.guns[2]);
    }
    if (MrTree* exhausts = display->child("turbo"))
        for (MrTree& e : exhausts->children)
            if (MrValue* at = e.value("pos"); at && !at->unpacked && at->data.size() >= 6) {
                const int x = int16_t(at->data[0] | at->data[1] << 8), side = std::abs(car.guns[0][0]) / 2;
                place(*at, 0, {std::clamp(x, -side, side), car.guns[2][1] / 3, -car.guns[2][2]});
            }
    for (const auto& [path, value] : numbers) {
        if (path == "special damage") {
            // Where it is depends on the special.
            if (root.value("specialDamageAmount")) root.set_number("specialDamageAmount", value);
            else if (MrTree* weapon = root.child("weapon")) set_first(*weapon, "damage", value);
            continue;
        }
        MrTree* t = &root;
        size_t from = 0;
        for (size_t slash; t && (slash = path.find('/', from)) != std::string::npos; from = slash + 1) {
            const std::string key = path.substr(from, slash - from);
            MrTree* next = t->child(key);
            t = next ? next : &t->add(key);
        }
        t->set_number(path.substr(from), value);
    }
    out = write_mr_tree(root);
    return true;
}

}  // namespace nativetm::vehicles
