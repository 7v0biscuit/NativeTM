#include "picture.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
#include <fstream>
#include <memory>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-value"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_GIF
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_FAILURE_STRINGS
#define STBI_MAX_DIMENSIONS 12000
#include "stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace nativetm {

static int be16(const uint8_t* p) { return p[0] << 8 | p[1]; }
static uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

// A JPG's size, and which way up its camera was held (the EXIF orientation, 1 to 8).
static bool jpeg_header(const uint8_t* d, size_t n, int& w, int& h, int& turned) {
    turned = 1;
    for (size_t i = 2; i + 4 <= n;) {
        if (d[i] != 0xFF) return false;
        const uint8_t m = d[i + 1];
        if (m == 0xFF) {
            ++i;
            continue;
        }
        if (m == 0x01 || (m >= 0xD0 && m <= 0xD8)) {
            i += 2;
            continue;
        }
        if (m == 0xD9 || m == 0xDA) return false;
        const size_t len = size_t(be16(d + i + 2));
        if (len < 2 || i + 2 + len > n) return false;
        const uint8_t* s = d + i + 4;
        const size_t sn = len - 2;
        if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
            if (sn < 5) return false;
            h = be16(s + 1);
            w = be16(s + 3);
            return true;
        }
        if (m == 0xE1 && sn >= 14 && std::memcmp(s, "Exif\0\0", 6) == 0) {
            const uint8_t* t = s + 6;
            const size_t tn = sn - 6;
            const bool little = t[0] == 'I';
            const auto u16 = [&](size_t at) { return little ? t[at] | t[at + 1] << 8 : be16(t + at); };
            const auto u32 = [&](size_t at) {
                return little ? uint32_t(t[at]) | uint32_t(t[at + 1]) << 8 | uint32_t(t[at + 2]) << 16 | uint32_t(t[at + 3]) << 24
                              : be32(t + at);
            };
            const size_t dir = u32(4);
            if (dir + 2 <= tn) {
                const size_t count = size_t(u16(dir));
                for (size_t k = 0; k < count && dir + 2 + 12 * (k + 1) <= tn; ++k) {
                    const size_t at = dir + 2 + 12 * k;
                    if (u16(at) == 0x0112 && u16(at + 8) >= 1 && u16(at + 8) <= 8) turned = u16(at + 8);
                }
            }
        }
        i += 2 + len;
    }
    return false;
}

static bool header(const uint8_t* d, size_t n, PictureInfo& out, int& turned, std::string& err) {
    turned = 1;
    PictureInfo p;
    if (n >= 33 && std::memcmp(d, "\x89PNG\r\n\x1a\n", 8) == 0 && std::memcmp(d + 12, "IHDR", 4) == 0) {
        const uint32_t w = be32(d + 16), h = be32(d + 20);
        p = {"png", w > INT_MAX ? 0 : int(w), h > INT_MAX ? 0 : int(h)};
    } else if (n >= 13 && (std::memcmp(d, "GIF87a", 6) == 0 || std::memcmp(d, "GIF89a", 6) == 0)) {
        p = {"gif", d[6] | d[7] << 8, d[8] | d[9] << 8};
    } else if (n >= 4 && d[0] == 0xFF && d[1] == 0xD8) {
        p.kind = "jpg";
        if (!jpeg_header(d, n, p.w, p.h, turned)) {
            err = "this JPG is damaged";
            return false;
        }
    } else {
        err = "a picture has to be a PNG, JPG or GIF";
        return false;
    }
    if (p.w < 1 || p.h < 1) {
        err = "this picture is damaged";
        return false;
    }
    if (p.w > kPictureMostSide || p.h > kPictureMostSide || (long long)p.w * p.h > kPictureMostPixels) {
        err = "this picture has too many pixels (50 million at most)";
        return false;
    }
    out = p;
    return true;
}

bool picture_info(const uint8_t* data, size_t size, PictureInfo& out, std::string& err) {
    int turned;
    return header(data, size, out, turned, err);
}

int Picture::total_ms() const {
    int t = 0;
    for (const Frame& f : frames) t += f.ms;
    return t;
}

const Picture::Frame& Picture::at(long long ms) const {
    const int total = total_ms();
    if (frames.size() > 1 && total > 0) {
        ms %= total;
        for (const Frame& f : frames) {
            if (ms < f.ms) return f;
            ms -= f.ms;
        }
    }
    return frames.front();
}

// The middle square of a picture, shrunk to side x side by averaging, so
// nothing sparkles or goes jagged. Pictures smaller than that stay as they are.
static std::vector<uint8_t> shrink(const uint8_t* rgba, int w, int h, int side) {
    const int from = std::min(w, h), x0 = (w - from) / 2, y0 = (h - from) / 2;
    std::vector<uint8_t> out(size_t(side) * size_t(side) * 4);
    const double step = double(from) / side;
    struct Span {
        int first, count;
        std::vector<float> weight;
    };
    std::vector<Span> spans(static_cast<size_t>(side));
    for (int i = 0; i < side; ++i) {
        const double a = i * step, b = std::min(double(from), (i + 1) * step);
        Span& s = spans[size_t(i)];
        s.first = std::min(int(a), from - 1);
        const int last = std::clamp(int(std::ceil(b)) - 1, s.first, from - 1);
        s.count = last - s.first + 1;
        for (int k = s.first; k <= last; ++k)
            s.weight.push_back(float(std::max(0.0, std::min(b, k + 1.0) - std::max(a, double(k)))));
    }
    // One output row at a time: columns first into `row`, then summed down.
    std::vector<float> sum(size_t(side) * 5);
    for (int y = 0; y < side; ++y) {
        std::fill(sum.begin(), sum.end(), 0.f);
        const Span& sy = spans[size_t(y)];
        for (int ky = 0; ky < sy.count; ++ky) {
            const uint8_t* line = rgba + (size_t(y0 + sy.first + ky) * size_t(w) + size_t(x0)) * 4;
            for (int x = 0; x < side; ++x) {
                const Span& sx = spans[size_t(x)];
                float* o = &sum[size_t(x) * 5];
                for (int kx = 0; kx < sx.count; ++kx) {
                    const uint8_t* p = line + size_t(sx.first + kx) * 4;
                    const float wt = sy.weight[size_t(ky)] * sx.weight[size_t(kx)], a = wt * float(p[3]);
                    o[0] += a * p[0];
                    o[1] += a * p[1];
                    o[2] += a * p[2];
                    o[3] += a;
                    o[4] += wt;
                }
            }
        }
        uint8_t* q = &out[size_t(y) * size_t(side) * 4];
        for (int x = 0; x < side; ++x, q += 4) {
            const float* o = &sum[size_t(x) * 5];
            for (int c = 0; c < 3; ++c) q[c] = o[3] > 0 ? uint8_t(std::min(255.f, o[c] / o[3] + 0.5f)) : 0;
            q[3] = o[4] > 0 ? uint8_t(std::min(255.f, o[3] / o[4] + 0.5f)) : 0;
        }
    }
    return out;
}

// Puts a photo the right way up, from its EXIF orientation.
static std::vector<uint8_t> upright(const uint8_t* p, int& w, int& h, int turned) {
    const int ow = turned >= 5 ? h : w, oh = turned >= 5 ? w : h;
    std::vector<uint8_t> out(size_t(ow) * size_t(oh) * 4);
    for (int y = 0; y < oh; ++y)
        for (int x = 0; x < ow; ++x) {
            int sx = x, sy = y;
            switch (turned) {
                case 2: sx = w - 1 - x; break;
                case 3: sx = w - 1 - x, sy = h - 1 - y; break;
                case 4: sy = h - 1 - y; break;
                case 5: sx = y, sy = x; break;
                case 6: sx = y, sy = h - 1 - x; break;
                case 7: sx = w - 1 - y, sy = h - 1 - x; break;
                case 8: sx = w - 1 - y, sy = x; break;
                default: break;
            }
            std::memcpy(&out[(size_t(y) * size_t(ow) + size_t(x)) * 4], p + (size_t(sy) * size_t(w) + size_t(sx)) * 4, 4);
        }
    w = ow;
    h = oh;
    return out;
}

// An animation is read a frame at a time and each frame shrunk at once, so a
// long one never needs room for all its full-size frames.
static bool decode_gif(const uint8_t* data, size_t size, int largest, size_t most_bytes, Picture& out, std::string& err) {
    constexpr size_t kMostFrames = 2000;
    constexpr long long kMostWork = 1500LL * 1000 * 1000;  // pixels, over all the frames
    stbi__context s;
    stbi__start_mem(&s, data, int(size));
    std::unique_ptr<stbi__gif> g(new stbi__gif());
    std::vector<uint8_t> kept;  // the frame "restore to previous" goes back to
    long long work = 0;
    for (;;) {
        int comp = 0;
        stbi_uc* px = stbi__gif_load_next(&s, g.get(), &comp, 4, kept.empty() ? nullptr : kept.data());
        if (!px || px == reinterpret_cast<stbi_uc*>(&s)) break;
        const size_t full = size_t(g->w) * size_t(g->h) * 4;
        if (out.frames.empty()) out.side = std::min({largest, g->w, g->h});
        // As browsers do: a delay that is missing or next to nothing is a tenth of a second.
        out.frames.push_back({g->delay < 20 ? 100 : std::min(g->delay, 60000), shrink(px, g->w, g->h, out.side)});
        if ((g->eflags & 0x1C) != 0x0C) kept.assign(px, px + full);
        while (out.side > 32 && (out.frames.size() + 1) * size_t(out.side) * size_t(out.side) * 4 > most_bytes) {
            const int less = std::max(32, out.side * 3 / 4);
            for (Picture::Frame& f : out.frames) f.rgba = shrink(f.rgba.data(), out.side, out.side, less);
            out.side = less;
        }
        work += (long long)g->w * g->h;
        if (out.frames.size() >= kMostFrames || work >= kMostWork) break;
    }
    STBI_FREE(g->out);
    // One with a damaged end plays as far as it goes.
    if (out.frames.empty()) err = "this GIF is damaged";
    return !out.frames.empty();
}

bool decode_picture(const uint8_t* data, size_t size, int largest, size_t most_bytes, Picture& out, std::string& err) {
    out = {};
    PictureInfo info;
    int turned = 1;
    if (size > size_t(INT_MAX)) {
        err = "this picture is too big";
        return false;
    }
    if (!header(data, size, info, turned, err)) return false;
    if (info.kind == "gif") return decode_gif(data, size, largest, most_bytes, out, err);
    int w = 0, h = 0, comp = 0;
    std::unique_ptr<stbi_uc, void (*)(void*)> px(stbi_load_from_memory(data, int(size), &w, &h, &comp, 4), stbi_image_free);
    if (!px || w != info.w || h != info.h) {
        err = info.kind == "png" ? "this PNG is damaged" : "this JPG is damaged, or a kind NativeTM can't read";
        return false;
    }
    out.side = std::min({largest, w, h});
    if (turned != 1) {
        const std::vector<uint8_t> up = upright(px.get(), w, h, turned);
        out.frames.push_back({0, shrink(up.data(), w, h, out.side)});
    } else {
        out.frames.push_back({0, shrink(px.get(), w, h, out.side)});
    }
    return true;
}

static const char kFramesMagic[8] = {'N', 'T', 'M', 'P', 'I', 'C', '0', '1'};

bool save_frames(const std::filesystem::path& path, const Picture& p) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    const uint32_t head[2] = {uint32_t(p.side), uint32_t(p.frames.size())};
    f.write(kFramesMagic, 8);
    f.write(reinterpret_cast<const char*>(head), sizeof head);
    for (const Picture::Frame& fr : p.frames) {
        const uint32_t ms = uint32_t(fr.ms);
        f.write(reinterpret_cast<const char*>(&ms), 4);
        f.write(reinterpret_cast<const char*>(fr.rgba.data()), std::streamsize(fr.rgba.size()));
    }
    return bool(f.flush());
}

bool load_frames(const std::filesystem::path& path, Picture& p) {
    std::ifstream f(path, std::ios::binary);
    char magic[8];
    uint32_t head[2];
    if (!f.read(magic, 8) || std::memcmp(magic, kFramesMagic, 8) != 0 || !f.read(reinterpret_cast<char*>(head), sizeof head)) return false;
    if (head[0] < 1 || head[0] > 1024 || head[1] < 1 || head[1] > 2000 || uint64_t(head[0]) * head[0] * 4 * head[1] > (256u << 20)) return false;
    Picture got;
    got.side = int(head[0]);
    for (uint32_t i = 0; i < head[1]; ++i) {
        uint32_t ms;
        Picture::Frame fr;
        fr.rgba.resize(size_t(head[0]) * head[0] * 4);
        if (!f.read(reinterpret_cast<char*>(&ms), 4) || !f.read(reinterpret_cast<char*>(fr.rgba.data()), std::streamsize(fr.rgba.size()))) return false;
        fr.ms = int(std::min<uint32_t>(ms, 60000));
        got.frames.push_back(std::move(fr));
    }
    p = std::move(got);
    return true;
}

}  // namespace nativetm
