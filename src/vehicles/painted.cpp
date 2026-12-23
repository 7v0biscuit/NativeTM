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

std::vector<Shape> shapes_of(const Vehicle& car, float scale) {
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
    std::vector<Shape> out;
    for (size_t p = 0; p < car.parts.size(); ++p) {
        const Part& part = car.parts[p];
        if (part.light) continue;
        const bool turns = corner.count(p) != 0;
        const Vec3 hub = times(middle_of(part), scale);
        for (const Face& f : part.faces) {
            if (f.blend == Blend::add || f.blend == Blend::subtract) continue;
            Shape s;
            static constexpr int round[4] = {0, 1, 3, 2};
            std::array<int, 3> colour{};
            for (int c = 0; c < f.corners; ++c) {
                const size_t k = size_t(f.corners == 4 ? round[c] : c);
                Vec3 q = times(part.place.apply(part.vertices[f.vertex[k]]), scale);
                q.z -= car.low.z * scale;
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
                const Vec3 axle{hub.x, 0, 0};
                Vec3 out_from = less(s.middle, {axle.x, hub.y, hub.z - car.low.z * scale});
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

class Picture {
public:
    Picture(const Vehicle& car, PaintedCar& out) : car_(car), out_(out) {}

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
        const int rows = std::clamp((int(boxes.size()) + across - 1) / across, 1, std::max(1, out_.height / 6));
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
        while (int(groups.size()) > rows * across) join(groups);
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
    uint16_t& word(int x, int y) { return out_.picture[size_t(y * out_.width + x)]; }

    bool place(const std::vector<size_t>& order, float share, int rows) {
        const int across = out_.width * 4;
        int x = 0, y = 0, row = 0;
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

// Where the car is seen from, by the games' four bits: 1: from the right; 2
// and 4: from behind (0, 2 when further than its end) or from the front (4,
// 6); 8: from above.
std::vector<Vec3> viewers(int view, Vec3 half) {
    const float side = view & 1 ? 1.f : -1.f, up = view & 8 ? 1.f : -1.f, along = view & 4 ? 1.f : -1.f;
    const bool beyond = (view & 2) != 0;
    std::vector<Vec3> out;
    for (float x : {0.12f, 1.f, 2.5f})
        for (float z : {0.25f, 0.8f}) {
            const float far = half.y * 5;
            Vec3 p{side * x * far, along * (beyond ? far * 1.6f : half.y * 0.5f), up * z * far * 0.6f};
            if (!beyond && x < 0.5f) p.x = side * far * 1.5f;
            out.push_back(p);
        }
    return out;
}

// Which of two pieces must be painted first for a viewer: -1 a, 1 b, 0 either.
int first_of(const Piece& a, const Piece& b, Vec3 eye) {
    const auto side = [](const Piece& of, const Piece& what) {  // of `of`'s plane: 1 all in front, -1 all behind
        int front = 0, back = 0;
        for (const Vec3& p : what.points) {
            const float d = dot(less(p, of.middle), of.normal);
            if (d > 0.6f) ++front;
            if (d < -0.6f) ++back;
        }
        return front && back ? 0 : front ? 1 : back ? -1 : 2;
    };
    if (a.flat) {
        const int s = side(a, b);
        const float e = dot(less(eye, a.middle), a.normal);
        if (s == 2) return 0;
        if (s && std::fabs(e) > 1) return (s > 0) == (e > 0) ? -1 : 1;
    }
    if (b.flat) {
        const int s = side(b, a);
        const float e = dot(less(eye, b.middle), b.normal);
        if (s == 2) return 0;
        if (s && std::fabs(e) > 1) return (s > 0) == (e > 0) ? 1 : -1;
    }
    const Vec3 da = less(a.middle, eye), db = less(b.middle, eye);
    return dot(da, da) >= dot(db, db) ? -1 : 1;
}

struct Rect {
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
};

std::vector<uint8_t> order_from(const std::vector<Piece>& all, int view, Vec3 half) {
    const size_t n = all.size();
    const std::vector<Vec3> eyes = viewers(view, half);
    std::vector<int> votes(n * n, 0);
    for (const Vec3& eye : eyes) {
        const Vec3 look = unit(times(eye, -1)), right = unit(cross(look, {0, 0, 1})), up = cross(right, look);
        std::vector<Rect> on(n);
        for (size_t i = 0; i < n; ++i)
            for (const Vec3& p : all[i].points) {
                const Vec3 d = less(p, eye);
                const float z = std::max(1.f, dot(d, look)), x = dot(d, right) / z, y = dot(d, up) / z;
                on[i] = {std::min(on[i].x0, x), std::min(on[i].y0, y), std::max(on[i].x1, x), std::max(on[i].y1, y)};
            }
        for (size_t i = 0; i < n; ++i)
            for (size_t j = i + 1; j < n; ++j) {
                const Rect &a = on[i], &b = on[j];
                if (a.x0 >= b.x1 || b.x0 >= a.x1 || a.y0 >= b.y1 || b.y0 >= a.y1) continue;
                const int f = first_of(all[i], all[j], eye);
                votes[i * n + j] -= f;
                votes[j * n + i] += f;
            }
    }
    // Painted once everything that has to be under it is. In a knot, the
    // farthest goes first.
    Vec3 eye;
    for (const Vec3& e : eyes) eye = plus(eye, times(e, 1.f / float(eyes.size())));
    std::vector<float> depth(n);
    for (size_t i = 0; i < n; ++i) {
        const Vec3 d = less(all[i].middle, eye);
        depth[i] = dot(d, d);
    }
    std::vector<int> under(n, 0);
    for (size_t i = 0; i < n; ++i)
        for (size_t j = 0; j < n; ++j) under[j] += votes[i * n + j] > 0;  // i before j
    std::vector<uint8_t> done(n, 0), out;
    while (out.size() < n) {
        size_t pick = n;
        for (size_t i = 0; i < n; ++i) {
            if (done[i]) continue;
            if (pick == n || under[i] < under[pick] || (under[i] == under[pick] && depth[i] > depth[pick])) pick = i;
        }
        done[pick] = 1;
        out.push_back(uint8_t(pick));
        for (size_t j = 0; j < n; ++j) under[j] -= votes[pick * n + j] > 0;
    }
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
                const std::array<int, 3> at = placed(less(s->at[s->at.size() == 4 ? strip[c] : c], about));
                const auto it = known.try_emplace(at, uint8_t(part.vertices.size()));
                if (it.second) part.vertices.push_back(at);
                f.vertex[c] = it.first->second;
            }
            part.faces.push_back(f);
        }
        out.parts.push_back(std::move(part));
    }
    for (int view = 0; view < 16; ++view) out.order[size_t(view)] = order_from(pieces, view, half);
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

bool paint_car(const Vehicle& car, float length, int x, int y, int width, int height, PaintedCar& out, std::string& err) {
    out = PaintedCar{};
    out.x = x, out.y = y, out.width = width, out.height = height;
    const float own = car.high.y - car.low.y;
    if (own <= 0) {
        err = "the vehicle has no shapes";
        return false;
    }
    out.scale = length / own;
    std::vector<Shape> shapes = shapes_of(car, out.scale);
    join_triangles(shapes);
    if (shapes.empty()) {
        err = "the vehicle has no shapes";
        return false;
    }
    const Vec3 half{(car.high.x - car.low.x) * out.scale / 2, length / 2, (car.high.z - car.low.z) * out.scale / 2};

    // From far away: the biggest faces only, and then just a box.
    std::vector<Shape> far = shapes;
    std::stable_sort(far.begin(), far.end(), [](const Shape& a, const Shape& b) { return a.area > b.area; });
    if (far.size() > kFarFaces) far.resize(kFarFaces);
    std::vector<Shape> box;
    static constexpr int sides[5][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}};
    const Vec3 lo{car.low.x * out.scale, car.low.y * out.scale, 0}, hi{car.high.x * out.scale, car.high.y * out.scale, half.z * 2};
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

    Picture picture(car, out);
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
    Piece all;
    for (const Shape& s : box) all.shapes.push_back(&s);
    all.measure();
    finish({all}, picture, half, out.box);
    return true;
}

}  // namespace nativetm::vehicles
