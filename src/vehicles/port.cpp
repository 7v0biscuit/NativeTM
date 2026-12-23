#include "port.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numeric>

#include "vram.h"

namespace nativetm::vehicles {
namespace {

constexpr int kSkin = 128;  // the skin is this many texels each way, in 256 colours

void put16(std::vector<uint8_t>& b, size_t o, int v) { b[o] = uint8_t(v), b[o + 1] = uint8_t(v >> 8); }
void put32(std::vector<uint8_t>& b, size_t o, uint32_t v) {
    for (size_t i = 0; i < 4; ++i) b[o + i] = uint8_t(v >> (8 * i));
}

struct Box {
    int texture = -1, x0 = 0, y0 = 0, x1 = 0, y1 = 0;  // texels, the end included
    int at_x = 0, at_y = 0, w = 0, h = 0;              // where it is on the skin
    int width() const { return x1 - x0 + 1; }
    int height() const { return y1 - y0 + 1; }
};

struct Skin {
    std::vector<Box> boxes;
    std::vector<int> box_of;  // by face, in the order they are walked
    std::vector<uint8_t> pixels;
    std::array<uint16_t, 256> palette{};
};

Box box_of(const Face& f) {
    Box b;
    b.texture = f.texture;
    if (f.texture < 0) return b;  // one white texel
    b.x0 = b.y0 = 1 << 20;
    for (int k = 0; k < f.corners; ++k) {
        const int u = int(f.uv[size_t(k)][0]), v = int(f.uv[size_t(k)][1]);
        b.x0 = std::min(b.x0, u), b.x1 = std::max(b.x1, u);
        b.y0 = std::min(b.y0, v), b.y1 = std::max(b.y1, v);
    }
    return b;
}

// Places every box at a share of its size, tallest first. False: no room.
bool place(std::vector<Box>& boxes, const std::vector<size_t>& order, float share) {
    int x = 0, y = 0, row = 0;
    for (size_t i : order) {
        Box& b = boxes[i];
        b.w = std::clamp(int(std::ceil(float(b.width()) * share)), 1, kSkin);
        b.h = std::clamp(int(std::ceil(float(b.height()) * share)), 1, kSkin);
        if (x + b.w > kSkin) x = 0, y += row, row = 0;
        if (y + b.h > kSkin) return false;
        b.at_x = x, b.at_y = y;
        x += b.w;
        row = std::max(row, b.h);
    }
    return true;
}

uint16_t console_colour(uint32_t c) {  // 0 is see-through on the console
    if (c >> 24 < 128) return 0;
    const uint16_t v = uint16_t((c >> 3 & 31) | (c >> 11 & 31) << 5 | (c >> 19 & 31) << 10);
    return v ? v : 1;
}

// At most 255 colours: the biggest spread is split at its middle until then.
void choose_palette(const std::vector<uint16_t>& colours, Skin& s) {
    std::map<uint16_t, int> count;
    for (uint16_t c : colours)
        if (c) ++count[c];
    std::vector<std::vector<std::pair<uint16_t, int>>> groups(1);
    for (const auto& c : count) groups[0].push_back(c);
    const auto spread = [](const std::vector<std::pair<uint16_t, int>>& g) {
        int best = 0, channel = 0;
        for (int k = 0; k < 3; ++k) {
            int lo = 31, hi = 0;
            for (const auto& c : g) lo = std::min(lo, c.first >> (5 * k) & 31), hi = std::max(hi, c.first >> (5 * k) & 31);
            if (hi - lo > best) best = hi - lo, channel = k;
        }
        return std::make_pair(best, channel);
    };
    while (groups.size() < 255) {
        size_t pick = groups.size();
        int best = 0;
        for (size_t i = 0; i < groups.size(); ++i)
            if (const int w = spread(groups[i]).first; w > best) best = w, pick = i;
        if (pick == groups.size()) break;
        auto& g = groups[pick];
        const int k = spread(g).second;
        std::stable_sort(g.begin(), g.end(), [k](auto a, auto b) { return (a.first >> (5 * k) & 31) < (b.first >> (5 * k) & 31); });
        std::vector<std::pair<uint16_t, int>> rest(g.begin() + long(g.size() / 2), g.end());
        g.resize(g.size() / 2);
        groups.push_back(std::move(rest));
    }
    std::map<uint16_t, uint8_t> index;
    for (size_t i = 0; i < groups.size(); ++i) {
        long total = 0, sum[3] = {0, 0, 0};
        for (const auto& c : groups[i]) {
            total += c.second;
            for (int k = 0; k < 3; ++k) sum[k] += long(c.first >> (5 * k) & 31) * c.second;
            index[c.first] = uint8_t(i + 1);
        }
        if (!total) continue;
        const uint16_t mean = uint16_t((sum[0] + total / 2) / total | (sum[1] + total / 2) / total << 5 | (sum[2] + total / 2) / total << 10);
        s.palette[i + 1] = mean ? mean : 1;
    }
    s.pixels.resize(colours.size());
    for (size_t i = 0; i < colours.size(); ++i) s.pixels[i] = colours[i] ? index[colours[i]] : 0;
}

bool make_skin(const Vehicle& car, const std::vector<const Face*>& faces, Skin& s) {
    for (const Face* f : faces) {
        Box b = box_of(*f);
        int at = -1;
        for (size_t i = 0; i < s.boxes.size() && at < 0; ++i) {  // join boxes that overlap
            Box& o = s.boxes[i];
            if (o.texture == b.texture && b.x0 <= o.x1 && o.x0 <= b.x1 && b.y0 <= o.y1 && o.y0 <= b.y1) {
                o.x0 = std::min(o.x0, b.x0), o.y0 = std::min(o.y0, b.y0);
                o.x1 = std::max(o.x1, b.x1), o.y1 = std::max(o.y1, b.y1);
                at = int(i);
            }
        }
        if (at < 0) at = int(s.boxes.size()), s.boxes.push_back(b);
        s.box_of.push_back(at);
    }
    std::vector<size_t> order(s.boxes.size());
    std::iota(order.begin(), order.end(), size_t(0));
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return s.boxes[a].height() > s.boxes[b].height(); });
    float share = 1;
    while (!place(s.boxes, order, share))
        if ((share *= 0.96f) < 0.02f) return false;
    std::vector<uint16_t> colours(size_t(kSkin * kSkin), 0);
    for (const Box& b : s.boxes)
        for (int y = 0; y < b.h; ++y)
            for (int x = 0; x < b.w; ++x) {
                uint16_t c = 0x7FFF;
                if (b.texture >= 0) {
                    const Texture& t = car.textures[size_t(b.texture)];
                    const int u = std::min(b.x0 + (x * 2 + 1) * b.width() / (b.w * 2), t.width - 1);
                    const int v = std::min(b.y0 + (y * 2 + 1) * b.height() / (b.h * 2), t.height - 1);
                    c = console_colour(t.pixels[size_t(std::max(0, v)) * size_t(t.width) + size_t(std::max(0, u))]);
                }
                colours[size_t((b.at_y + y) * kSkin + b.at_x + x)] = c;
            }
    choose_palette(colours, s);
    return true;
}

// The host's model: its tree is kept, and the space of what goes is used again.
class Model {
public:
    explicit Model(const std::vector<uint8_t>& file) : b(file), base(Bytes{b}.u32(12) - 0x10), free_(file.size(), 0) {}

    uint32_t u32(size_t o) const { return Bytes{b}.u32(o); }
    bool follow(size_t at, size_t& to) const {
        const uint32_t a = u32(at);
        to = a - base;
        return a >= base + 16 && to + 4 <= b.size();
    }

    // The shapes under a record, as offsets of their records.
    void meshes(size_t p, std::vector<size_t>& out, int depth = 0) const {
        if (depth > 32 || p < 16 || p + 4 > b.size() || out.size() > 4096) return;
        const auto each = [&](size_t at, int n) {
            for (int i = 0; i < n; ++i) {
                size_t c = 0;
                if (follow(at + size_t(i) * 4, c)) meshes(c, out, depth + 1);
            }
        };
        switch (b[p - 16]) {
            case 0: out.push_back(p - 16); break;
            case 1: each(p + 8, int(u32(p + 4) & 0xFF)); break;
            case 2:
                for (size_t i = 0; i < (u32(p) & 0xFF); ++i) {
                    size_t level = 0;
                    if (follow(p + 4 + i * 4, level) && level >= 16) each(level - 8, 1);
                }
                break;
            case 4: each(p + 4, int(u32(p) >> 16 & 0xFF)); break;
            case 5: each(p + 24, int(u32(p + 20) >> 16 & 0xFF)); break;
            case 9: each(p, b[p - 10]); break;
            default: break;
        }
    }
    // Of the parts drawn in several details under a record, the one with the
    // most faces: the body, and not a wheel.
    void body(size_t p, std::vector<size_t>& levels, std::vector<size_t>& names, int depth = 0) const {
        if (depth > 32 || p < 16 || p + 4 > b.size()) return;
        if (b[p - 16] == 2) {
            std::vector<size_t> found;
            meshes(p, found);
            if (!found.empty() && (levels.empty() || u32(found.back() + 16) > u32(levels.back() + 16))) {
                levels = found;
                names.clear();
                for (size_t i = 0; i < (u32(p) & 0xFF); ++i) {
                    size_t level = 0;
                    if (follow(p + 4 + i * 4, level) && level >= 16) names.push_back(level - 8);
                }
            }
            return;
        }
        size_t at = 0;
        int n = 0;
        if (b[p - 16] == 1) at = p + 8, n = int(u32(p + 4) & 0xFF);
        if (b[p - 16] == 9) at = p, n = b[p - 10];
        if (b[p - 16] == 5 && p + 24 <= b.size() && !u32(p + 8) && !u32(p + 12) && !u32(p + 16))  // turns in place
            at = p + 24, n = int(u32(p + 20) >> 16 & 0xFF);
        // Axel's has each detail as a part of its own, side by side.
        std::vector<size_t> found, named;
        for (int i = 0; i < n; ++i) {
            size_t c = 0, level = 0;
            if (!follow(at + size_t(i) * 4, c) || c < 16 || c + 8 > b.size() || b[c - 16] != 2 || (u32(c) & 0xFF) != 1 ||
                !follow(c + 4, level) || level < 16)
                break;
            named.push_back(level - 8);
            meshes(c, found);
        }
        if (n > 1 && named.size() == size_t(n) && found.size() == size_t(n)) {
            if (levels.empty() || u32(found.back() + 16) > u32(levels.back() + 16)) levels = found, names = named;
            return;
        }
        for (int i = 0; i < n; ++i) {
            size_t c = 0;
            if (follow(at + size_t(i) * 4, c)) body(c, levels, names, depth + 1);
        }
    }

    // What a mesh takes up besides its record: its corners and its faces.
    void mark(size_t mesh, bool free) {
        size_t v = 0, f = 0;
        const uint32_t n = u32(mesh + 16);
        if (!follow(mesh + 4, v) || !follow(mesh + 12, f) || v < 16 || f < 16) return;
        v -= 16, f -= 16;
        size_t last = 0, o = f;
        for (uint32_t i = 0; i < n && o + 20 <= b.size() && b[o + 2] >= 5; ++i) {
            for (size_t k = 0; k < (b[o + 19] & 8 ? 4u : 3u); ++k) last = std::max(last, size_t(Bytes{b}.u16(o + 4 + k * 2)));
            o += size_t(b[o + 2]) * 4;
        }
        fill(v, v + (last + 1) * 8, free);
        fill(f, o, free);
    }
    bool uses_skin(size_t mesh) const {  // the host's own, image 0
        size_t o = 0;
        if (!follow(mesh + 12, o)) return false;
        o -= 16;
        for (uint32_t i = 0; i < u32(mesh + 16) && o + 20 <= b.size() && b[o + 2] >= 5; o += size_t(b[o + 2]) * 4, ++i)
            if ((b[o] & 0x7F) && (Bytes{b}.u16(o + 16 + size_t(b[o + 1]) * 4 + 6) & 31) == 0) return true;
        return false;
    }

    size_t add(const std::vector<uint8_t>& data) {
        size_t run = 0;
        for (size_t o = 0; o < free_.size(); ++o) {
            run = free_[o] && (run || o % 4 == 0) ? run + 1 : 0;
            if (run >= data.size()) {
                const size_t at = o + 1 - run;
                fill(at, at + data.size(), false);
                std::copy(data.begin(), data.end(), b.begin() + long(at));
                return at;
            }
        }
        while (b.size() % 4) b.push_back(0);
        const size_t at = b.size();
        b.insert(b.end(), data.begin(), data.end());
        return at;
    }
    void name(size_t at, size_t mesh) { put32(b, at, uint32_t(mesh + 16) + base); }
    void shape(size_t mesh, size_t corners, size_t faces, uint32_t count) {
        put32(b, mesh + 4, uint32_t(corners + 16) + base);
        put32(b, mesh + 12, uint32_t(faces + 16) + base);
        put32(b, mesh + 16, count);
        put16(b, mesh + 20, 0);  // not every face is lit by the game
    }

    std::vector<uint8_t> b;
    uint32_t base;

private:
    void fill(size_t from, size_t to, bool free) {
        for (size_t o = from; o < std::min(to, free_.size()); ++o) free_[o] = free;
    }
    std::vector<uint8_t> free_;
};

struct Shape {  // one face, ready to write, with its size for the far version
    std::vector<uint8_t> words;
    float area = 0;
};

Vec3 less(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

bool make_tms(const std::vector<uint8_t>& host, const Skin& skin, uint32_t id, std::vector<uint8_t>& out) {
    const Bytes h{host};
    const uint32_t n = h.u32(12);
    if (h.u32(0) != 0x50535854 || n == 0 || n > 64) return false;
    const size_t first = 16 + size_t(n) * 4;
    if (!h.has(first, 8) || h.u32(first) > host.size() - first - 4) return false;
    out.assign(host.begin(), host.begin() + long(first));
    put32(out, 16, id);
    std::vector<uint8_t> tim(4 + 8 + 12 + 512 + 12 + size_t(kSkin * kSkin), 0);
    put32(tim, 0, uint32_t(tim.size() - 4));
    put32(tim, 4, 0x10), put32(tim, 8, 9);
    put32(tim, 12, 12 + 512), put16(tim, 20, 256), put16(tim, 22, 1);
    for (size_t i = 0; i < 256; ++i) put16(tim, 24 + i * 2, skin.palette[i]);
    const size_t p = 24 + 512;
    put32(tim, p, 12 + uint32_t(kSkin * kSkin)), put16(tim, p + 8, kSkin / 2), put16(tim, p + 10, kSkin);
    std::copy(skin.pixels.begin(), skin.pixels.end(), tim.begin() + long(p) + 12);
    out.insert(out.end(), tim.begin(), tim.end());
    out.insert(out.end(), host.begin() + long(first + 4 + h.u32(first)), host.end());
    return true;
}

// A car's corners and faces in the new game's units, and its picture.
struct Body {
    const Vehicle* car = nullptr;
    std::vector<const Face*> faces;
    std::vector<Vec3> corners;
    std::vector<std::vector<size_t>> number;  // by part, each corner's number: one for all at the same place
    std::map<const Face*, size_t> middle;     // of a picture that faces the viewer
    Skin skin;

    bool make(const Vehicle& from, float scale, float ground, std::string& err);
    std::vector<uint8_t> places(float dent) const;
    std::vector<Shape> shapes(float light, bool facing) const;
};

bool Body::make(const Vehicle& from, float scale, float ground, std::string& err) {
    car = &from;
    std::map<std::array<long, 3>, size_t> known;
    for (const Part& p : from.parts) {
        number.emplace_back();
        if (p.light) continue;
        for (const Vec3& v : p.vertices) {
            Vec3 q = p.place.apply(v);
            q = {q.x * scale, q.y * scale, (q.z - from.low.z) * scale + ground};
            const auto at = known.try_emplace({std::lround(q.x), std::lround(q.y), std::lround(q.z)}, corners.size());
            if (at.second) corners.push_back(q);
            number.back().push_back(at.first->second);
        }
        for (const Face& f : p.faces) {
            if (f.blend == Blend::add || f.blend == Blend::subtract) continue;
            faces.push_back(&f);
            if (!f.facing) continue;
            Vec3 c;
            for (uint16_t k : f.vertex) c = {c.x + corners[number.back()[k]].x / 4, c.y + corners[number.back()[k]].y / 4, c.z + corners[number.back()[k]].z / 4};
            middle[&f] = corners.size();
            corners.push_back(c);
        }
    }
    if (faces.empty() || corners.size() > 4000 || faces.size() > 2000) err = "the vehicle has no shapes, or too many";
    else if (!make_skin(from, faces, skin)) err = "the vehicle's textures don't fit";
    else return true;
    return false;
}

// Dented by up to so much.
std::vector<uint8_t> Body::places(float dent) const {
    std::vector<Vec3> at = corners;
    for (size_t i = 0; i < at.size(); ++i) {
        const uint32_t k = uint32_t(std::lround(corners[i].x) * 73856093) ^ uint32_t(std::lround(corners[i].y) * 19349663) ^
                           uint32_t(std::lround(corners[i].z) * 83492791);
        const auto push = [&](int shift) { return dent * (float(k * 2654435761u >> shift & 255) / 127.5f - 1.f); };
        if (dent > 0) at[i].x += push(8), at[i].y += push(16), at[i].z += std::max(0.f, push(24));
    }
    std::vector<uint8_t> out(at.size() * 8, 0);
    for (size_t i = 0; i < at.size(); ++i) {
        put16(out, i * 8, int(std::lround(at[i].x)));
        put16(out, i * 8 + 2, int(std::lround(at[i].y)));
        put16(out, i * 8 + 4, int(std::lround(at[i].z)));
    }
    return out;
}

// `light` darkens the paint. Not every game has faces that turn to the viewer.
std::vector<Shape> Body::shapes(float light, bool facing) const {
    std::vector<Shape> out;
    size_t n = 0;
    for (size_t p = 0; p < car->parts.size(); ++p) {
        if (car->parts[p].light) continue;
        for (const Face& f : car->parts[p].faces) {
            if (f.blend == Blend::add || f.blend == Blend::subtract) continue;
            const Box& box = skin.boxes[size_t(skin.box_of[n++])];
            const size_t c = size_t(f.corners);
            Vec3 q[4];
            for (size_t k = 0; k < c; ++k) q[k] = corners[number[p][f.vertex[k]]];
            Vec3 up = cross(less(q[1], q[0]), less(q[2], q[0]));
            float area = std::sqrt(up.x * up.x + up.y * up.y + up.z * up.z);
            const bool plain = std::all_of(f.colour.begin(), f.colour.begin() + long(c), [&](const auto& x) { return x == f.colour[0]; });
            const size_t colours = plain ? 1 : c, uvs = 16 + colours * 4;
            const float shade = f.lit && !f.facing && area > 0 ? 0.8f + 0.2f * std::fabs(up.z) / area : 1.f;
            if (c == 4) {
                const Vec3 o = cross(less(q[1], q[3]), less(q[2], q[3]));
                area += std::sqrt(o.x * o.x + o.y * o.y + o.z * o.z);
            }
            Shape s;
            s.area = area;
            s.words.assign(uvs + c * 4, 0);
            s.words[0] = uint8_t(c), s.words[1] = uint8_t(colours), s.words[2] = uint8_t(s.words.size() / 4), s.words[3] = uint8_t(plain ? (c == 4 ? 9 : 7) : c == 4 ? 12 : 9);
            for (size_t k = 0; k < c; ++k) put16(s.words, 4 + k * 2, int(number[p][f.vertex[k]]));
            // The kind of face, as the games' own have it.
            put32(s.words, 12, plain ? (c == 4 ? 0x15842000 : 0x14832000) : c == 4 ? 0x48C42000 : 0x36C32000);
            for (size_t k = 0; k < c; ++k) {
                for (size_t i = 0; i < 3 && k < colours; ++i) {
                    // Plain colours sit on the white texel, which doubles them.
                    const float v = float(f.colour[k][i]) * shade * light * (f.texture < 0 ? 128.f / 248.f : 1.f);
                    s.words[16 + k * 4 + i] = uint8_t(std::clamp(v, 0.f, 255.f));
                }
                const size_t uv = uvs + k * 4;
                if (f.texture >= 0) {
                    const auto on = [](float t, int from, int width, int to, int w) {
                        const int x = width > 1 ? int(std::lround((t - float(from)) * float(w - 1) / float(width - 1))) : 0;
                        return uint8_t(to + std::clamp(x, 0, w - 1));
                    };
                    s.words[uv] = on(f.uv[k][0], box.x0, box.width(), box.at_x, box.w);
                    s.words[uv + 1] = on(f.uv[k][1], box.y0, box.height(), box.at_y, box.h);
                } else {
                    s.words[uv] = uint8_t(box.at_x), s.words[uv + 1] = uint8_t(box.at_y);
                }
            }
            if (f.facing && facing) {
                put16(s.words, 4, int(middle.at(&f)));
                put16(s.words, 6, std::max(1, int(std::lround(std::fabs(q[1].x - q[0].x) / 2))));
                put16(s.words, 8, std::max(1, int(std::lround(std::fabs(q[2].z - q[0].z) / 2))));
                s.words[14] = 0x88;
            } else if (!f.one_sided) {
                s.words[15] |= 0x80;  // seen from both sides
            }
            s.words[19] = uint8_t((c == 4 ? 0x2C : 0x24) | (plain ? 0 : 0x10));
            put16(s.words, uvs + 6, 0x80);  // image 0, in 256 colours
            out.push_back(std::move(s));
        }
    }
    return out;
}

}  // namespace

bool port_to_tm2(const Vehicle& car, float scale, uint32_t skin_id, const std::vector<uint8_t>& host_dmd,
                 const std::vector<uint8_t>& host_tms, std::vector<uint8_t>& dmd, std::vector<uint8_t>& tms,
                 std::string& err) {
    const auto fail = [&](const char* why) {
        err = why;
        return false;
    };
    const Bytes h{host_dmd};
    if (h.u32(0) != 0x50535844 || !h.has(0, 32) || h.u32(12) < 0x10) return fail("the host isn't a Twisted Metal 2 vehicle");
    Model m(host_dmd);
    size_t root = 0, states = 0;
    if (!m.follow(28, root) || root < 16 || !m.follow(root + 8, states) || states < 16 || m.b[states - 16] != 9)
        return fail("the host has no damage states");

    // Every state of the car but the wreck gets the new body. The game adjusts
    // a shape's faces once, as it loads it, so what is drawn in two places has
    // to be one shape and not two that share their faces.
    std::vector<std::vector<size_t>> bodies, names;
    std::vector<size_t> kept, gone;
    for (int i = 0; i < m.b[states - 10]; ++i) {
        size_t s = 0;
        std::vector<size_t> all, levels, named;
        if (!m.follow(states + size_t(i) * 4, s)) continue;
        m.meshes(s, all);
        if (s >= 16 && m.b[s - 16] == 1) m.body(s, levels, named);
        if (!levels.empty()) {
            for (size_t x : all)
                if (std::find(levels.begin(), levels.end(), x) == levels.end()) gone.push_back(x);
            bodies.push_back(levels);
            names.push_back(named);
        } else {
            for (size_t x : all) (m.uses_skin(x) ? gone : kept).push_back(x);
        }
    }
    if (bodies.empty()) return fail("the host has no body to replace");
    for (size_t i = 1; i < (m.u32(root + 4) & 0xFF); ++i) {
        size_t c = 0;
        std::vector<size_t> all;
        if (m.follow(root + 8 + i * 4, c)) m.meshes(c, all);
        for (size_t x : all) (m.uses_skin(x) ? gone : kept).push_back(x);
    }
    const float ground = [&] {  // where the host's body ends below
        float z = 1e9f;
        const size_t mesh = bodies[0].back();
        size_t v = 0, f = 0;
        if (!m.follow(mesh + 4, v) || !m.follow(mesh + 12, f)) return 0.f;
        f -= 16;
        for (uint32_t i = 0; i < m.u32(mesh + 16) && f + 20 <= m.b.size() && m.b[f + 2] >= 5; ++i, f += size_t(m.b[f + 2]) * 4)
            for (size_t k = 0; k < 3; ++k) z = std::min(z, float(Bytes{m.b}.s16(v - 16 + size_t(Bytes{m.b}.u16(f + 4 + k * 2)) * 8 + 4)));
        return z < 1e8f ? z : 0.f;
    }();
    for (const auto& levels : bodies)
        for (size_t x : levels) m.mark(x, true);
    for (size_t x : gone) m.mark(x, true);
    for (size_t x : kept) m.mark(x, false);

    Body body;
    if (!body.make(car, scale, ground, err)) return false;
    if (!make_tms(host_tms, body.skin, skin_id, tms)) return fail("the host's textures can't be read");

    const float size = std::max(1.f, (car.high.y - car.low.y) * scale);
    const std::vector<uint8_t> record(m.b.begin() + long(bodies[0].back()), m.b.begin() + long(bodies[0].back()) + 36);
    size_t near_shape = 0, far_shape = 0;
    for (size_t state = 0; state < bodies.size(); ++state) {
        // Whole, then dented with darker paint.
        const float dent = state ? size * 0.015f : 0.f, light = state ? 0.72f : 1.f;
        const auto wear = [&] {
            for (size_t l = 0; l < names[state].size(); ++l)
                m.name(names[state][l], l == 0 && names[state].size() > 1 ? far_shape : near_shape);
        };
        if (state > 1) {
            wear();
            continue;
        }
        const size_t v = m.add(body.places(dent));
        std::vector<Shape> shapes = body.shapes(light, true);
        std::vector<uint8_t> near, far;
        for (const Shape& s : shapes) near.insert(near.end(), s.words.begin(), s.words.end());
        std::stable_sort(shapes.begin(), shapes.end(), [](const Shape& a, const Shape& b) { return a.area > b.area; });
        const size_t few = std::min(shapes.size(), std::max<size_t>(24, shapes.size() / 3));
        for (size_t i = 0; i < few; ++i) far.insert(far.end(), shapes[i].words.begin(), shapes[i].words.end());
        near_shape = m.add(record);
        m.shape(near_shape, v, m.add(near), uint32_t(shapes.size()));
        far_shape = m.add(record);
        m.shape(far_shape, v, m.add(far), uint32_t(few));
        wear();
    }
    // What's gone becomes a face with no size, which draws nothing.
    std::vector<uint8_t> nothing(32, 0);
    nothing[1] = 4, nothing[2] = 8, nothing[3] = 8, nothing[19] = 0x38;
    put32(nothing, 12, 0x44842000);
    const size_t f = m.add(nothing), v = m.add(std::vector<uint8_t>(8, 0));
    for (size_t x : gone) m.shape(x, v, f, 1);
    dmd = std::move(m.b);
    return true;
}

bool port_to_tm1(const Vehicle& car, float scale, std::vector<uint8_t>& out, std::string& err) {
    Body body;
    if (!body.make(car, scale, 0, err)) return false;
    const float dent = std::max(1.f, (car.high.y - car.low.y) * scale) * 0.015f;
    std::vector<uint8_t> faces[2];
    size_t count = 0;
    for (int worn = 0; worn < 2; ++worn) {
        const std::vector<Shape> shapes = body.shapes(worn ? 0.72f : 1.f, false);
        count = shapes.size();
        for (Shape s : shapes) {
            s.words[13] = 0;  // the first game sorts faces its own way
            faces[worn].insert(faces[worn].end(), s.words.begin(), s.words.end());
        }
    }
    out.assign(16 + 512, 0);
    put32(out, 0, 0x314D544E), put32(out, 4, uint32_t(body.corners.size()));
    put32(out, 8, uint32_t(count)), put32(out, 12, uint32_t(faces[0].size()));
    for (size_t i = 0; i < 256; ++i) put16(out, 16 + i * 2, body.skin.palette[i]);
    const auto add = [&](const std::vector<uint8_t>& v) { out.insert(out.end(), v.begin(), v.end()); };
    add(body.skin.pixels);
    add(body.places(0)), add(body.places(dent));
    add(faces[0]), add(faces[1]);
    return true;
}

}  // namespace nativetm::vehicles
