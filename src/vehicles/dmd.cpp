#include "dmd.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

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

struct Bytes {
    const std::vector<uint8_t>& b;
    bool has(size_t o, size_t n) const { return o <= b.size() && n <= b.size() - o; }
    uint16_t u16(size_t o) const { return has(o, 2) ? uint16_t(b[o] | b[o + 1] << 8) : uint16_t(0); }
    int16_t s16(size_t o) const { return int16_t(u16(o)); }
    uint32_t u32(size_t o) const { return u16(o) | uint32_t(u16(o + 2)) << 16; }
    int32_t s32(size_t o) const { return int32_t(u32(o)); }
};

uint32_t colour15(uint16_t c) {
    if (c == 0) return 0;  // the console's clear pixel
    const auto up = [](uint32_t v) { return v << 3 | v >> 2; };
    return 0xFF000000u | up(c & 31u) | up(c >> 5 & 31u) << 8 | up(c >> 10 & 31u) << 16;
}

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
                for (int k = 0; k < face.corners; ++k) {
                    const uint16_t source = face.vertex[size_t(k)];
                    auto [it, added] = index.emplace(source, uint16_t(part.vertices.size()));
                    if (added) {
                        const size_t at = verts + size_t(source) * 8;
                        ok = ok && b_.has(at, 6);
                        part.vertices.push_back({float(b_.s16(at)), float(b_.s16(at + 2)), float(b_.s16(at + 4))});
                    }
                    face.vertex[size_t(k)] = it->second;
                }
                if (ok) part.faces.push_back(face);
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
        vram_.assign(1024 * 512, 0);
        const auto put = [&](int x, int y, int w, int h, const std::vector<uint16_t>& from) {
            for (int j = 0; j < h && y + j < 512; ++j)
                for (int i = 0; i < w && x + i < 1024; ++i)
                    vram_[size_t((y + j) * 1024 + x + i)] = from[size_t(j * w + i)];
        };
        for (const Tim& t : tims_) {
            put(t.px, t.py, t.pw, t.ph, t.pixels);
            put(t.cx, t.cy, t.cw, t.ch, t.palette);
        }
    }

    // The texture a face uses, turned into colours once and then shared.
    int texture(uint16_t clut, uint16_t page, uint32_t window) {
        if (!has_textures_) return -1;
        const uint16_t kind = page & 0x19F;  // blending is the face's
        const auto key = std::make_tuple(clut, kind, window & 0xFFFFF);
        if (auto it = made_.find(key); it != made_.end()) return it->second;
        Texture t;
        const int depth = page >> 7 & 3, bits = depth == 0 ? 4 : depth == 1 ? 8 : 16;
        if (placed_) {
            const int x0 = (page & 15) * 64, y0 = (page & 16) ? 256 : 0;
            const int cx = (clut & 63) * 16, cy = clut >> 6 & 511;
            t.width = t.height = 256;
            fill(t, window, [&](int u, int v) {
                const uint16_t w = vram_[size_t(((y0 + v) & 511) * 1024 + ((x0 + u * bits / 16) & 1023))];
                return bits == 16 ? w : vram_[size_t(cy * 1024 + ((cx + part_of(w, u, bits)) & 1023))];
            });
        } else {
            // Twisted Metal 2 places textures as it loads them; in the file, a
            // face's page is the number of its image.
            const size_t which = page & 31;
            if (which >= tims_.size() || tims_[which].bits != bits) return made_[key] = -1;
            const Tim& tim = tims_[which];
            t.width = tim.pw * 16 / bits;
            t.height = tim.ph;
            if (t.width <= 0 || t.height <= 0) return made_[key] = -1;
            fill(t, 0, [&](int u, int v) {
                const uint16_t w = tim.pixels[size_t(v * tim.pw + u * bits / 16)];
                if (bits == 16) return w;
                const size_t c = size_t(part_of(w, u, bits));
                return c < tim.palette.size() ? tim.palette[c] : uint16_t(0);
            });
        }
        v_.textures.push_back(std::move(t));
        return made_[key] = int(v_.textures.size()) - 1;
    }

    static int part_of(uint16_t word, int u, int bits) {
        return bits == 8 ? word >> ((u & 1) * 8) & 255 : word >> ((u & 3) * 4) & 15;
    }

    template <class Get>
    static void fill(Texture& t, uint32_t window, Get&& get) {
        const int mask_x = int(window & 31) * 8, mask_y = int(window >> 5 & 31) * 8;
        const int off_x = int(window >> 10 & 31) * 8, off_y = int(window >> 15 & 31) * 8;
        t.pixels.resize(size_t(t.width) * size_t(t.height));
        for (int v = 0; v < t.height; ++v)
            for (int u = 0; u < t.width; ++u)
                t.pixels[size_t(v * t.width + u)] =
                    colour15(get((u & ~mask_x) | (off_x & mask_x), (v & ~mask_y) | (off_y & mask_y)));
    }

    Bytes b_;
    uint32_t base_;
    Vehicle& v_;
    std::vector<Tim> tims_;
    std::vector<uint16_t> vram_;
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
