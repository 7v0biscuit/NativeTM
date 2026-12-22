// Reading little-endian files, and textures out of a picture of the console's
// video memory.
#pragma once
#include <map>
#include <tuple>

#include "vehicle.h"

namespace nativetm::vehicles {

struct Bytes {
    const std::vector<uint8_t>& b;
    bool has(size_t o, size_t n) const { return o <= b.size() && n <= b.size() - o; }
    uint16_t u16(size_t o) const { return has(o, 2) ? uint16_t(b[o] | b[o + 1] << 8) : uint16_t(0); }
    int16_t s16(size_t o) const { return int16_t(u16(o)); }
    uint32_t u32(size_t o) const { return u16(o) | uint32_t(u16(o + 2)) << 16; }
    int32_t s32(size_t o) const { return int32_t(u32(o)); }
};

inline uint32_t colour15(uint16_t c) {
    if (c == 0) return 0;  // the console's clear pixel
    const auto up = [](uint32_t v) { return v << 3 | v >> 2; };
    return 0xFF000000u | up(c & 31u) | up(c >> 5 & 31u) << 8 | up(c >> 10 & 31u) << 16;
}

inline int texel_of(uint16_t word, int u, int bits) {
    return bits == 8 ? word >> ((u & 1) * 8) & 255 : word >> ((u & 3) * 4) & 15;
}

template <class Get>
void fill_texture(Texture& t, uint32_t window, Get&& get) {
    const int mask_x = int(window & 31) * 8, mask_y = int(window >> 5 & 31) * 8;
    const int off_x = int(window >> 10 & 31) * 8, off_y = int(window >> 15 & 31) * 8;
    t.pixels.resize(size_t(t.width) * size_t(t.height));
    for (int v = 0; v < t.height; ++v)
        for (int u = 0; u < t.width; ++u)
            t.pixels[size_t(v * t.width + u)] =
                colour15(get((u & ~mask_x) | (off_x & mask_x), (v & ~mask_y) | (off_y & mask_y)));
}

class VideoMemory {
public:
    void put(int x, int y, int w, int h, const std::vector<uint16_t>& from) {
        if (words_.empty()) words_.assign(1024 * 512, 0);
        for (int j = 0; j < h && y + j < 512; ++j)
            for (int i = 0; i < w && x + i < 1024; ++i)
                words_[size_t((y + j) * 1024 + x + i)] = from[size_t(j * w + i)];
    }
    // The texture a face with this palette, page and window uses, turned into
    // colours once and then shared. -1 when there is nothing to read.
    int texture(uint16_t clut, uint16_t page, uint32_t window, Vehicle& v) {
        if (words_.empty()) return -1;
        const auto key = std::make_tuple(clut, uint16_t(page & 0x19F), window & 0xFFFFF);  // blending is the face's
        if (auto it = made_.find(key); it != made_.end()) return it->second;
        Texture t;
        const int depth = page >> 7 & 3, bits = depth == 0 ? 4 : depth == 1 ? 8 : 16;
        const int x0 = (page & 15) * 64, y0 = (page & 16) ? 256 : 0;
        const int cx = (clut & 63) * 16, cy = clut >> 6 & 511;
        t.width = t.height = 256;
        fill_texture(t, window, [&](int u, int row) {
            const uint16_t w = words_[size_t(((y0 + row) & 511) * 1024 + ((x0 + u * bits / 16) & 1023))];
            return bits == 16 ? w : words_[size_t(cy * 1024 + ((cx + texel_of(w, u, bits)) & 1023))];
        });
        v.textures.push_back(std::move(t));
        return made_[key] = int(v.textures.size()) - 1;
    }

private:
    std::vector<uint16_t> words_;
    std::map<std::tuple<uint16_t, uint16_t, uint32_t>, int> made_;
};

}  // namespace nativetm::vehicles
