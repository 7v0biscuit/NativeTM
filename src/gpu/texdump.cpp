#include "texdump.h"

#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>
#include <unordered_set>
#include <vector>

#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBIW_WINDOWS_UTF8
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "stb_image_write.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include "gpu.h"
#include "texkey.h"

namespace fs = std::filesystem;

namespace {
std::string g_dir;
bool g_on = false, g_reported = false;
int g_count = 0, g_messages = 0;

struct KeyHash {
    size_t operator()(const TexKey& k) const { return (size_t)(k.page ^ (k.palette * 0x9E3779B97F4A7C15ull) ^ k.depth); }
};
struct KeyEq {
    bool operator()(const TexKey& a, const TexKey& b) const {
        return a.page == b.page && a.palette == b.palette && a.depth == b.depth;
    }
};
std::unordered_set<TexKey, KeyHash, KeyEq> g_done;

void report(const std::string& what) {
    if (g_reported) return;
    g_reported = true;
    ++g_messages;
    std::fprintf(stderr, "[nativetm] can't dump textures: %s\n", what.c_str());
}

uint16_t at(int x, int y) {
    return gpu_vram()[(size_t)(y & (GPU_VRAM_HEIGHT - 1)) * GPU_VRAM_WIDTH + (x & (GPU_VRAM_WIDTH - 1))];
}

uint8_t widen(int c) { return (uint8_t)((c << 3) | (c >> 2)); }
}  // namespace

extern "C" void texdump_set_dir(const char* dir) {
    g_on = dir != nullptr;
    g_reported = false;
    g_done.clear();
    g_dir = dir ? dir : "";
    if (!g_on) return;
    std::error_code ec;
    fs::create_directories(fs::u8path(g_dir), ec);
    if (ec) report(g_dir + ": " + ec.message());
}

extern "C" int texdump_on(void) { return g_on; }
extern "C" int texdump_count(void) { return g_count; }
extern "C" int texdump_messages(void) { return g_messages; }

extern "C" void texdump_decode(uint16_t texpage, uint16_t clut, uint8_t rgba[256 * 256 * 4]) {
    int depth = (texpage >> 7) & 3;
    if (depth == 3) depth = 2;
    const int px = (texpage & 15) * 64, py = ((texpage >> 4) & 1) * 256;
    const int cx = (clut & 63) * 16, cy = (clut >> 6) & 511;
    for (int y = 0; y < 256; ++y) {
        for (int u = 0; u < 256; ++u) {
            uint16_t c;
            if (depth == 0)
                c = at(cx + ((at(px + u / 4, py + y) >> ((u & 3) * 4)) & 15), cy);
            else if (depth == 1)
                c = at(cx + ((at(px + u / 2, py + y) >> ((u & 1) * 8)) & 255), cy);
            else
                c = at(px + u, py + y);
            uint8_t* o = rgba + ((size_t)y * 256 + u) * 4;
            o[0] = widen(c & 31);
            o[1] = widen((c >> 5) & 31);
            o[2] = widen((c >> 10) & 31);
            o[3] = c == 0 ? 0 : 255;
        }
    }
}

extern "C" void texdump_draw(uint16_t texpage, uint16_t clut) {
    if (!g_on) return;
    TexKey k{};
    texkey_of(texpage, clut, &k);
    if (!g_done.insert(k).second) return;
    char name[40];
    texkey_name(&k, name);
    std::vector<uint8_t> rgba(256 * 256 * 4);
    texdump_decode(texpage, clut, rgba.data());
    const std::string path = (fs::u8path(g_dir) / name).u8string();
    if (stbi_write_png(path.c_str(), 256, 256, 4, rgba.data(), 256 * 4))
        ++g_count;
    else
        report(path);
}
