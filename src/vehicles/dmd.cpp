#include "dmd.h"
#include "vram.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>
#include <utility>

namespace nativetm::vehicles {

Vec3 Transform::apply(Vec3 p) const {
    return {m[0] * p.x + m[1] * p.y + m[2] * p.z + t.x, m[3] * p.x + m[4] * p.y + m[5] * p.z + t.y,
            m[6] * p.x + m[7] * p.y + m[8] * p.z + t.z};
}

Transform Transform::then_inside(const Transform& c) const {
    Transform r;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            r.m[size_t(i * 3 + j)] = m[size_t(i * 3)] * c.m[size_t(j)] + m[size_t(i * 3 + 1)] * c.m[size_t(3 + j)] +
                                     m[size_t(i * 3 + 2)] * c.m[size_t(6 + j)];
    r.t = apply(c.t);
    return r;
}

void Vehicle::body(Vec3& from, Vec3& to) const {
    from = low, to = high;
    float Vec3::*const axes[3] = {&Vec3::x, &Vec3::y, &Vec3::z};
    for (float Vec3::*axis : axes) {
        std::vector<std::pair<float, float>> at;  // where, and how much surface
        float all = 0;
        for (const Part& p : parts) {
            if (p.light) continue;
            for (const Face& f : p.faces) {
                std::array<Vec3, 4> q;
                for (int c = 0; c < f.corners; ++c) q[size_t(c)] = p.place.apply(p.vertices[f.vertex[size_t(c)]]);
                const Vec3 a{q[1].x - q[0].x, q[1].y - q[0].y, q[1].z - q[0].z}, b{q[2].x - q[0].x, q[2].y - q[0].y, q[2].z - q[0].z};
                const Vec3 n{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
                const float area = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
                for (int c = 0; c < f.corners; ++c) at.push_back({q[size_t(c)].*axis, area});
                all += area * float(f.corners);
            }
        }
        if (all <= 0) return;
        std::sort(at.begin(), at.end());
        float sum = 0;
        size_t i = 0, j = at.size();
        while (i + 1 < at.size() && (sum += at[i].second) < all * 0.01f) ++i;
        sum = 0;
        while (j > 1 && (sum += at[j - 1].second) < all * 0.01f) --j;
        if (at[j - 1].first > at[i].first) from.*axis = at[i].first, to.*axis = at[j - 1].first;
    }
}

void Vehicle::measure() {
    bool first = true;
    for (const Part& p : parts)
        for (const Vec3& v : p.light ? std::vector<Vec3>{} : p.vertices) {
            const Vec3 q = p.place.apply(v);
            if (first) low = high = q;
            first = false;
            low = {std::min(low.x, q.x), std::min(low.y, q.y), std::min(low.z, q.z)};
            high = {std::max(high.x, q.x), std::max(high.y, q.y), std::max(high.z, q.z)};
        }
}

// Round seen from the side, thinner than it is tall, and turning about its own
// middle: true of the wheels in every game, and not of anything else on a car.
void Vehicle::find_wheels() {
    for (Part& p : parts) {
        if (p.vertices.empty()) continue;
        Vec3 a = p.vertices[0], b = a;
        for (const Vec3& v : p.vertices) {
            a = {std::min(a.x, v.x), std::min(a.y, v.y), std::min(a.z, v.z)};
            b = {std::max(b.x, v.x), std::max(b.y, v.y), std::max(b.z, v.z)};
        }
        const float wide = b.x - a.x, deep = b.y - a.y, tall = b.z - a.z;
        const bool moved = p.place.t.x != 0 || p.place.t.y != 0 || p.place.t.z != 0;
        p.wheel = moved && tall > 0 && std::fabs(deep - tall) < 0.15f * tall && wide < 0.9f * tall &&
                  std::fabs(a.y + b.y) < 0.1f * tall && std::fabs(a.z + b.z) < 0.1f * tall;
    }
}

// Some panels have holes for the wheels and a black sheet in the very same
// place to show through them. The games draw the paint last; with a depth test
// the sheet has to go a little further in.
void Vehicle::sink_backings() {
    struct Sheet {
        std::array<Vec3, 4> at;
        Vec3 mid;
        bool patch = false;  // hardly any of a texture: one colour
    };
    const auto sheet = [](const Part& p, const Face& f) {
        Sheet s;
        float u0 = 1e9f, u1 = -1e9f, v0 = 1e9f, v1 = -1e9f;
        for (size_t k = 0; k < size_t(f.corners); ++k) {
            s.at[k] = p.place.apply(p.vertices[f.vertex[k]]);
            const float n = float(f.corners);
            s.mid = {s.mid.x + s.at[k].x / n, s.mid.y + s.at[k].y / n, s.mid.z + s.at[k].z / n};
            u0 = std::min(u0, f.uv[k][0]), u1 = std::max(u1, f.uv[k][0]);
            v0 = std::min(v0, f.uv[k][1]), v1 = std::max(v1, f.uv[k][1]);
        }
        s.patch = f.texture >= 0 && u1 - u0 <= 8 && v1 - v0 <= 8;
        return s;
    };
    const auto dark = [&](const Face& f) {
        const Texture& t = textures[size_t(f.texture)];
        if (t.width < 1 || t.height < 1) return false;
        for (size_t k = 0; k < size_t(f.corners); ++k) {
            const int u = std::clamp(int(f.uv[k][0]), 0, t.width - 1), v = std::clamp(int(f.uv[k][1]), 0, t.height - 1);
            const uint32_t c = t.pixels[size_t(v) * size_t(t.width) + size_t(u)];
            if ((c & 255) + (c >> 8 & 255) + (c >> 16 & 255) > 100) return false;
        }
        return true;
    };
    std::vector<Sheet> paint;
    for (const Part& p : parts)
        for (const Face& f : p.faces)
            if (Sheet s = sheet(p, f); !p.wheel && !p.light && !s.patch) paint.push_back(s);
    const std::array<float, 3> mid{(low.x + high.x) / 2, (low.y + high.y) / 2, (low.z + high.z) / 2},
        half{(high.x - low.x) / 2, (high.y - low.y) / 2, (high.z - low.z) / 2};
    const float slack = 0.02f * std::max({half[0], half[1], half[2]});
    for (Part& p : parts) {
        if (p.wheel || p.light) continue;
        for (Face& f : p.faces) {
            const Sheet s = sheet(p, f);
            if (!s.patch || !dark(f)) continue;
            const Vec3 e{s.at[1].x - s.at[0].x, s.at[1].y - s.at[0].y, s.at[1].z - s.at[0].z},
                g{s.at[2].x - s.at[0].x, s.at[2].y - s.at[0].y, s.at[2].z - s.at[0].z};
            const std::array<float, 3> n{e.y * g.z - e.z * g.y, e.z * g.x - e.x * g.z, e.x * g.y - e.y * g.x};
            const float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            if (len <= 0) continue;
            const auto over = [&](const Sheet& o, int corners) {
                int same = 0;  // a bent panel isn't flat, but its corners are the sheet's
                for (size_t k = 0; k < size_t(corners); ++k)
                    same += std::any_of(s.at.begin(), s.at.begin() + f.corners, [&](const Vec3& q) {
                        return std::max({std::fabs(q.x - o.at[k].x), std::fabs(q.y - o.at[k].y), std::fabs(q.z - o.at[k].z)}) <= slack;
                    });
                if (same == corners) return true;
                for (size_t k = 0; k < size_t(corners); ++k) {
                    const float d = (o.at[k].x - s.at[0].x) * n[0] + (o.at[k].y - s.at[0].y) * n[1] + (o.at[k].z - s.at[0].z) * n[2];
                    if (std::fabs(d) > slack * len) return false;
                }
                const auto inside = [&](float Vec3::*axis) {
                    float a = 1e9f, b = -1e9f;
                    for (size_t k = 0; k < size_t(f.corners); ++k) a = std::min(a, s.at[k].*axis), b = std::max(b, s.at[k].*axis);
                    return o.mid.*axis >= a - slack && o.mid.*axis <= b + slack;
                };
                return inside(&Vec3::x) && inside(&Vec3::y) && inside(&Vec3::z);
            };
            if (std::none_of(paint.begin(), paint.end(), [&](const Sheet& o) { return over(o, 3); })) continue;
            size_t axis = 0;
            for (size_t k = 1; k < 3; ++k)
                if (std::fabs(n[k]) > std::fabs(n[axis])) axis = k;
            const float at = axis == 0 ? s.mid.x : axis == 1 ? s.mid.y : s.mid.z;
            const float by = (at > mid[axis] ? -0.1f : 0.1f) * half[axis];
            for (size_t k = 0; k < size_t(f.corners); ++k) {
                Vec3 q = p.vertices[f.vertex[k]];
                (axis == 0 ? q.x : axis == 1 ? q.y : q.z) += by;
                f.vertex[k] = uint16_t(p.vertices.size());
                p.vertices.push_back(q);
            }
        }
    }
}

// Small Brawl's Spectre keeps its aerial well above the car.
void Vehicle::seat_aerial() {
    const Part* body = nullptr;
    for (const Part& p : parts)
        if (!body || p.faces.size() > body->faces.size()) body = &p;
    if (!body) return;
    const auto reach = [](const Part& p, bool top) {
        float z = top ? -1e9f : 1e9f;
        for (const Vec3& v : p.vertices) z = top ? std::max(z, p.place.apply(v).z) : std::min(z, p.place.apply(v).z);
        return z;
    };
    const float roof = reach(*body, true), tall = roof - reach(*body, false);
    float gap = 1e9f;
    for (const Part& p : parts)
        if (&p != body && !p.wheel && !p.light && !p.vertices.empty()) gap = std::min(gap, reach(p, false) - roof);
    if (gap > 1e8f || gap < 0.1f * tall) return;
    for (Part& p : parts)
        if (&p != body && !p.wheel && !p.light) p.place.t.z -= gap;
    measure();
}

size_t Vehicle::face_count() const {
    size_t n = 0;
    for (const Part& p : parts) n += p.faces.size();
    return n;
}

namespace {

constexpr uint32_t kModelMagic = 0x50535844, kTextureMagic = 0x50535854;  // "DXSP", "TXSP"
constexpr uint32_t kMesh = 0xFF00;
constexpr int kMaxDepth = 32;
constexpr size_t kMaxParts = 4096;

struct Tim {
    int bits = 0;  // 4, 8 or 16
    int px = 0, py = 0, pw = 0, ph = 0;  // where it goes in video memory, in 16-bit units
    int cx = 0, cy = 0, cw = 0, ch = 0;
    std::vector<uint16_t> pixels, palette;
};

bool read_block(const Bytes& b, size_t& o, size_t end, int& x, int& y, int& w, int& h, std::vector<uint16_t>& out) {
    if (!b.has(o, 12) || o + 12 > end) return false;
    const size_t len = b.u32(o);
    x = b.u16(o + 4), y = b.u16(o + 6), w = b.u16(o + 8), h = b.u16(o + 10);
    if (w > 1024 || h > 512 || len < 12 || len > end - o || size_t(w) * size_t(h) * 2 > len - 12) return false;
    out.resize(size_t(w) * size_t(h));
    for (size_t i = 0; i < out.size(); ++i) out[i] = b.u16(o + 12 + i * 2);
    o += len;
    return true;
}

// A TMS file: a count, in Twisted Metal 2 an id for each, then the images.
// `placed` is set when they say where in video memory they belong.
bool read_tms(const std::vector<uint8_t>& file, std::vector<Tim>& tims, bool& placed) {
    const Bytes b{file};
    if (b.u32(0) != kTextureMagic) return false;
    const uint32_t n = b.u32(12);
    if (n == 0 || n > 1024) return false;
    placed = b.u32(20) == 0x10;
    size_t o = placed ? 16 : 16 + size_t(n) * 4;
    for (uint32_t i = 0; i < n; ++i) {
        const size_t len = b.u32(o);
        if (!b.has(o + 4, 8) || len < 8 || !b.has(o + 4, len) || b.u32(o + 4) != 0x10) return false;
        const size_t end = o + 4 + len;
        const uint32_t flags = b.u32(o + 8);
        Tim t;
        t.bits = (flags & 7) == 0 ? 4 : (flags & 7) == 1 ? 8 : 16;
        size_t p = o + 12;
        if ((flags & 8) && !read_block(b, p, end, t.cx, t.cy, t.cw, t.ch, t.palette)) return false;
        if (!read_block(b, p, end, t.px, t.py, t.pw, t.ph, t.pixels)) return false;
        tims.push_back(std::move(t));
        o = end;
    }
    return true;
}

class Reader {
public:
    Reader(const std::vector<uint8_t>& dmd, const std::vector<uint8_t>& tms, Vehicle& v)
        : b_{dmd}, base_(b_.u32(12) - 0x10), v_(v) {
        has_textures_ = read_tms(tms, tims_, placed_);
        if (has_textures_ && placed_) fill_vram();
    }

    bool read(int index, std::string& err) {
        size_t root = 0;
        if (!root_of(b_, base_, index, root)) {
            err = "the file has no such model";
            return false;
        }
        // Twisted Metal 2's root also holds the shield and explosion effects;
        // the car is its first child.
        if (b_.u32(12) == base_ + 0x10 && !all_cars(b_)) {
            size_t first = 0;
            if ((b_.u32(root + 4) & 0xFF) > 0 && follow(root + 8, first)) root = first;
        }
        walk(root, Transform{}, 0);
        if (v_.parts.empty()) {
            err = "the model has no shapes in it";
            return false;
        }
        v_.measure();
        v_.find_wheels();
        return true;
    }

    // Twisted Metal lists many models, Twisted Metal 2 one: tell them apart by
    // where the header's second address points.
    static bool all_cars(const Bytes& b) { return b.u32(20) > 0 && b.u32(20) < 1024 && b.u32(16) == b.u32(12) + 0x14; }

    static bool root_of(const Bytes& b, uint32_t base, int index, size_t& out) {
        uint32_t address = 0;
        if (index < 0) return false;
        if (all_cars(b)) {
            if (uint32_t(index) >= b.u32(20)) return false;
            address = b.u32(24 + size_t(index) * 4);
        } else {
            if (index != 0) return false;
            address = b.u32(28);
        }
        out = address - base;
        return address >= base + 32 && b.has(out, 8);
    }

private:
    bool follow(size_t at, size_t& to) const {
        const uint32_t a = b_.u32(at);
        to = a - base_;
        return a >= base_ + 16 && b_.has(to, 4);
    }

    void children(size_t at, uint32_t n, const Transform& t, int depth) {
        for (uint32_t i = 0; i < n; ++i) {
            size_t c = 0;
            if (follow(at + i * 4, c)) walk(c, t, depth + 1);
        }
    }

    // Every address in the file points 16 bytes past the start of its record,
    // which begins with the record's kind.
    void walk(size_t p, const Transform& t, int depth) {
        if (depth > kMaxDepth || v_.parts.size() >= kMaxParts || p < 16 || ++visited_ > 100000) return;
        switch (b_.u32(p - 16) & 0xFF) {
            case 0: mesh(p - 16, t); break;
            case 1: children(p + 8, b_.u32(p + 4) & 0xFF, t, depth); break;
            case 2:  // detail levels, with the distances each is drawn between
                for (uint32_t i = 0; i < (b_.u32(p) & 0xFF); ++i) {
                    size_t level = 0;
                    if (follow(p + 4 + i * 4, level) && level >= 16 && b_.u32(level - 12) == 0)
                        children(level - 8, 1, t, depth);
                }
                break;
            case 4: {  // moved
                Transform m;
                m.t = {float(b_.s32(p - 12)), float(b_.s32(p - 8)), float(b_.s32(p - 4))};
                children(p + 4, b_.u32(p) >> 16 & 0xFF, t.then_inside(m), depth);
                break;
            }
            case 5: {  // turned and moved
                Transform m;
                for (size_t i = 0; i < 9; ++i) m.m[i] = float(b_.s16(p - 12 + i * 2)) / 4096.f;
                m.t = {float(b_.s32(p + 8)), float(b_.s32(p + 12)), float(b_.s32(p + 16))};
                children(p + 24, b_.u32(p + 20) >> 16 & 0xFF, t.then_inside(m), depth);
                break;
            }
            case 9: children(p, 1, t, depth); break;  // one of several states, whole first
            default: break;
        }
    }

    void mesh(size_t o, const Transform& t) {
        size_t verts = 0, first = 0;
        if ((b_.u32(o) & 0xFFFF) != kMesh || !follow(o + 4, verts) || !follow(o + 12, first) || first < 16 || verts < 16)
            return;
        verts -= 16;
        const uint32_t n = b_.u32(o + 16);
        size_t f = first - 16;
        Part part;
        part.place = t;
        std::map<uint16_t, uint16_t> index;
        for (uint32_t i = 0; i < n; ++i) {
            if (!b_.has(f, 20)) break;
            const uint8_t* h = &b_.b[f];
            const size_t size = size_t(h[2]) * 4;
            if (size < 20 || !b_.has(f, size)) break;
            Face face;
            if (read_face(f, size, face)) {
                bool ok = true;
                const size_t middle = verts + size_t(face.vertex[0]) * 8;
                if (face.facing && b_.has(middle, 6)) {
                    const Vec3 c{float(b_.s16(middle)), float(b_.s16(middle + 2)), float(b_.s16(middle + 4))};
                    const float w = face.vertex[1], h = face.vertex[2];
                    for (size_t k = 0; k < 4; ++k) {  // as seen from ahead
                        face.vertex[k] = uint16_t(part.vertices.size());
                        part.vertices.push_back({c.x + (k & 1 ? -w : w), c.y, c.z + (k & 2 ? -h : h)});
                    }
                    part.faces.push_back(face);
                }
                for (int k = 0; k < face.corners && !face.facing; ++k) {
                    const uint16_t source = face.vertex[size_t(k)];
                    auto [it, added] = index.emplace(source, uint16_t(part.vertices.size()));
                    if (added) {
                        const size_t at = verts + size_t(source) * 8;
                        ok = ok && b_.has(at, 6);
                        part.vertices.push_back({float(b_.s16(at)), float(b_.s16(at + 2)), float(b_.s16(at + 4))});
                    }
                    face.vertex[size_t(k)] = it->second;
                }
                if (ok && !face.facing) part.faces.push_back(face);
            }
            f += size;
        }
        part.light = std::all_of(part.faces.begin(), part.faces.end(), [](const Face& x) { return x.blend != Blend::solid; });
        if (!part.faces.empty()) v_.parts.push_back(std::move(part));
    }

    // Header (texture corners, colours, size, packet size), four vertex
    // numbers, a sorting word, then the console's own drawing command.
    bool read_face(size_t f, size_t size, Face& out) {
        const uint8_t tex = b_.b[f] & 0x7F, colours = b_.b[f + 1];
        const bool window = (b_.b[f] & 0x80) != 0;
        const uint8_t command = b_.b[f + 19];
        out.corners = command & 8 ? 4 : 3;
        if ((command & 0xE0) != 0x20 || (tex != 0 && tex != out.corners) || (colours != 1 && colours != out.corners))
            return false;
        // How many corners the game works out; for a picture that faces the
        // viewer, none: it has its middle, half its width and height, and a corner.
        out.facing = out.corners == 4 && (b_.b[f + 14] & 7) < 3;
        const size_t used = 4 * (4 + size_t(colours) + tex + (window ? 1 : 0));
        if (used > size) return false;
        out.lit = size > used;
        for (size_t k = 0; k < 4; ++k) {
            out.vertex[k] = b_.u16(f + 4 + k * 2);
            const size_t c = f + 16 + (colours > 1 && k < colours ? k * 4 : 0);
            out.colour[k] = {b_.b[c], b_.b[c + 1], b_.b[c + 2]};
        }
        uint16_t clut = 0, page = 0;
        if (tex) {
            const size_t uv = f + 16 + size_t(colours) * 4;
            for (size_t k = 0; k < tex; ++k) out.uv[k] = {float(b_.b[uv + k * 4]), float(b_.b[uv + k * 4 + 1])};
            clut = b_.u16(uv + 2);
            page = b_.u16(uv + 6);
            out.texture = texture(clut, page, window ? b_.u32(uv + size_t(tex) * 4) : 0);
        }
        if (command & 2) {
            static constexpr Blend kinds[4] = {Blend::half, Blend::add, Blend::subtract, Blend::quarter};
            out.blend = kinds[page >> 5 & 3];
        }
        return true;
    }

    void fill_vram() {
        for (const Tim& t : tims_) {
            vram_.put(t.px, t.py, t.pw, t.ph, t.pixels);
            vram_.put(t.cx, t.cy, t.cw, t.ch, t.palette);
        }
    }

    // The texture a face uses, turned into colours once and then shared.
    int texture(uint16_t clut, uint16_t page, uint32_t window) {
        if (!has_textures_) return -1;
        const uint16_t kind = page & 0x19F;  // blending is the face's
        const auto key = std::make_tuple(clut, kind, window & 0xFFFFF);
        if (auto it = made_.find(key); it != made_.end()) return it->second;
        if (placed_) return made_[key] = vram_.texture(clut, page, window, v_);
        Texture t;
        const int depth = page >> 7 & 3, bits = depth == 0 ? 4 : depth == 1 ? 8 : 16;
        {
            // Twisted Metal 2 places textures as it loads them; in the file, a
            // face's page is the number of its image.
            const size_t which = page & 31;
            if (which >= tims_.size() || tims_[which].bits != bits) return made_[key] = -1;
            const Tim& tim = tims_[which];
            t.width = tim.pw * 16 / bits;
            t.height = tim.ph;
            if (t.width <= 0 || t.height <= 0) return made_[key] = -1;
            fill_texture(t, 0, [&](int u, int v) {
                const uint16_t w = tim.pixels[size_t(v * tim.pw + u * bits / 16)];
                if (bits == 16) return w;
                const size_t c = size_t(texel_of(w, u, bits));
                return c < tim.palette.size() ? tim.palette[c] : uint16_t(0);
            });
        }
        v_.textures.push_back(std::move(t));
        return made_[key] = int(v_.textures.size()) - 1;
    }

    Bytes b_;
    uint32_t base_;
    Vehicle& v_;
    std::vector<Tim> tims_;
    VideoMemory vram_;
    bool placed_ = false, has_textures_ = false;
    int visited_ = 0;
    std::map<std::tuple<uint16_t, uint16_t, uint32_t>, int> made_;
};

}  // namespace

int dmd_model_count(const std::vector<uint8_t>& dmd) {
    const Bytes b{dmd};
    if (b.u32(0) != kModelMagic || !b.has(0, 32)) return 0;
    return Reader::all_cars(b) ? int(b.u32(20)) : 1;
}

bool read_dmd(const std::vector<uint8_t>& dmd, const std::vector<uint8_t>& tms, int index, Vehicle& out,
              std::string& err) {
    out = Vehicle{};
    if (dmd_model_count(dmd) == 0) {
        err = "this isn't a Twisted Metal model file";
        return false;
    }
    return Reader(dmd, tms, out).read(index, err);
}

}  // namespace nativetm::vehicles
