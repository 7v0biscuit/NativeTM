#include "psxcar.h"

#include <algorithm>
#include <map>

#include "vram.h"

namespace nativetm::vehicles {
namespace {

constexpr int kMaxDepth = 32;
constexpr size_t kMaxParts = 4096;

struct Named {
    uint16_t page = 0;
    uint32_t window = 0;
};

class Reader {
public:
    Reader(const std::vector<uint8_t>& file, Vehicle& v) : b_{file}, v_(v) {}

    // The file starts with a mark and the places and sizes of its sections:
    // the textures, the shapes, and three lists of what to adjust on loading.
    bool read(std::string& err) {
        const size_t images = b_.u32(4), images_size = b_.u32(8);
        model_ = b_.u32(12);
        size_ = b_.u32(16);
        if (b_.u32(0) != 0xBABECAFE || !b_.has(images, images_size) || !b_.has(model_, size_) || size_ < 64 ||
            b_.u32(model_) != 0xDEADBEEF) {
            err = "this isn't a Small Brawl car file";
            return false;
        }
        base_ = b_.u32(model_ + 12);
        read_images(images, images + images_size);
        // A list of the file's models; the car is the first model's first shape.
        size_t model = 0, root = 0;
        if (follow(20, model) && b_.u32(model_ + 32 + 16) > 0 && follow(52, root)) walk(root, Transform{}, 0);
        if (v_.parts.empty()) {
            err = "the car has no shapes in it";
            return false;
        }
        v_.measure();
        v_.find_wheels();
        v_.seat_aerial();
        return true;
    }

private:
    // Images and palettes: a kind, a zero, the texture window its faces use, a
    // name turned into a number, where it goes in video memory, the pixels.
    void read_images(size_t o, size_t end) {
        while (o + 28 <= end && b_.u32(o) != 0xFFFFFFFF) {
            const int x = b_.u16(o + 20), y = b_.u16(o + 22), w = b_.u16(o + 24), h = b_.u16(o + 26);
            const size_t bytes = size_t(w) * size_t(h) * 2;
            if (w > 1024 || h > 512 || bytes > end - o - 28) return;
            std::vector<uint16_t> pixels(size_t(w) * size_t(h));
            for (size_t i = 0; i < pixels.size(); ++i) pixels[i] = b_.u16(o + 28 + i * 2);
            vram_.put(x, y, w, h, pixels);
            const uint32_t window = b_.u32(o + 8);
            if (window >> 24 == 0xE2)
                named_[b_.u16(o + 12)] = {uint16_t((x / 64) | (y >= 256 ? 16 : 0)), window & 0xFFFFF};
            o += 28 + bytes;
        }
    }

    // An address kept at `at` (both counted from the start of the shapes).
    bool follow(size_t at, size_t& to) const {
        if (at + 4 > size_) return false;
        const uint32_t a = b_.u32(model_ + at);
        to = a - base_;
        return a >= base_ && to + 8 <= size_ && to % 4 == 0;
    }

    void children(size_t at, uint32_t n, size_t step, const Transform& t, int depth) {
        for (uint32_t i = 0; i < n; ++i) {
            size_t c = 0;
            if (follow(at + i * step, c)) walk(c, t, depth + 1);
        }
    }

    // A record's first word: its kind in the low four bits, how many it holds
    // in the high byte.
    void walk(size_t p, const Transform& t, int depth) {
        if (depth > kMaxDepth || v_.parts.size() >= kMaxParts || ++visited_ > 100000) return;
        const size_t o = model_ + p;
        const uint32_t word = b_.u32(o), n = word >> 24 & 0x7F;
        switch (word & 15) {
            case 0: mesh(p + 4, t); break;
            case 1: children(p + 16, n, 4, t, depth); break;  // with a ball around it
            case 2: children(p + 16, 1, 4, t, depth); break;  // detail levels, the nearest first
            case 4: {                                         // turned and moved
                Transform m;
                for (size_t i = 0; i < 9; ++i) m.m[i] = float(b_.s16(o + 4 + i * 2)) / 4096.f;
                m.t = {float(b_.s32(o + 24)), float(b_.s32(o + 28)), float(b_.s32(o + 32))};
                // Inside a wheel's own scale this is a leftover pose the game replaces.
                children(p + 36, n, 4, whole_ ? t : t.then_inside(m), depth);
                break;
            }
            case 6: children(p + 8, 1, 4, t, depth); break;  // one of several states
            case 9: {  // 8: from here on in 32nds; 3: whole again
                Transform m;
                const uint32_t mode = b_.u32(o + 4);
                m.m[0] = m.m[4] = m.m[8] = mode == 8 ? 1.f / 32 : mode == 3 ? 32.f : 1.f;
                const bool before = whole_;
                whole_ = mode == 3;
                children(p + 8, 1, 4, t.then_inside(m), depth);
                whole_ = before;
                break;
            }
            default: break;
        }
    }

    // How many faces, four words about its size, then the faces. A face is a
    // strip of corners: a header, its texture, the corners with a colour each,
    // then the texture's corners for each triangle, and for some a texture
    // window and which way each corner faces.
    void mesh(size_t p, const Transform& t) {
        const uint32_t head = b_.u32(model_ + p);
        if (head >> 16 != 0x8005) return;
        Part part;
        part.place = t;
        size_t f = p + 16;
        for (uint32_t i = 0; i < (head & 0xFFFF); ++i) {
            if (f + 8 > size_) break;
            const uint32_t word = b_.u32(model_ + f), kind = b_.u32(model_ + f + 4);
            const size_t n = word >> 8 & 63;
            const bool windowed = (word & 0x20) != 0;
            const size_t drawn = 8 + n * 8 + (n - 2) * 8 + (windowed ? 4 : 0);
            const size_t bytes = drawn + (word & 0x8000 ? (n * 6 + 3) & ~size_t(3) : 0);
            if (n < 3 || bytes > size_ - f) break;
            const size_t first = part.vertices.size();
            std::vector<std::array<uint8_t, 3>> colours;
            for (size_t k = 0; k < n; ++k) {
                const size_t at = model_ + f + 8 + k * 8;
                part.vertices.push_back({float(b_.s16(at)), float(b_.s16(at + 2)), float(b_.s16(at + 4))});
                const uint16_t c = b_.u16(at + 6);
                colours.push_back({uint8_t((c >> 11) << 3), uint8_t((c >> 5 & 63) << 2), uint8_t((c & 31) << 3)});
            }
            int texture = -1;
            uint16_t page = uint16_t(kind);
            if (word & 0x10) {
                uint32_t window = windowed ? b_.u32(model_ + f + drawn - 4) & 0xFFFFF : 0;
                if (page > 0x1FF) {
                    const auto it = named_.find(page);
                    page = it == named_.end() ? uint16_t(0) : it->second.page;
                    if (!windowed && it != named_.end()) window = it->second.window;
                }
                texture = vram_.texture(uint16_t(kind >> 16), page, window, v_);
            }
            for (size_t k = 0; k + 2 < n; ++k) {
                Face face;
                for (size_t c = 0; c < 3; ++c) {
                    face.vertex[c] = uint16_t(first + k + c);
                    face.colour[c] = colours[k + c];
                    const size_t uv = model_ + f + 8 + n * 8 + k * 8 + c * 2;
                    face.uv[c] = {float(b_.b[uv]), float(b_.b[uv + 1])};
                }
                face.texture = texture;
                if (word >> 16 & 2) {
                    static constexpr Blend kinds[4] = {Blend::half, Blend::add, Blend::subtract, Blend::quarter};
                    face.blend = kinds[page >> 5 & 3];
                }
                part.faces.push_back(face);
            }
            f += bytes;
        }
        part.light = std::all_of(part.faces.begin(), part.faces.end(), [](const Face& x) { return x.blend != Blend::solid; });
        if (!part.faces.empty()) v_.parts.push_back(std::move(part));
    }

    Bytes b_;
    Vehicle& v_;
    VideoMemory vram_;
    std::map<uint16_t, Named> named_;
    size_t model_ = 0, size_ = 0;
    uint32_t base_ = 0;
    int visited_ = 0;
    bool whole_ = false;
};

}  // namespace

bool read_psx_car(const std::vector<uint8_t>& file, Vehicle& out, std::string& err) {
    out = Vehicle{};
    return Reader(file, out).read(err);
}

}  // namespace nativetm::vehicles
