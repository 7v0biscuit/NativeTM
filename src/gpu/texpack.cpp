#include "texpack.h"

#include <cstdio>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <unordered_map>

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_WINDOWS_UTF8
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace fs = std::filesystem;

namespace {
/* page and palette; is15 tells "<page>.png" from "<page>-<palette>.png". */
struct Name {
    uint64_t page, palette;
    bool is15;
    bool operator==(const Name& o) const { return page == o.page && palette == o.palette && is15 == o.is15; }
};
struct NameHash {
    size_t operator()(const Name& n) const { return (size_t)(n.page ^ (n.palette * 0x9E3779B97F4A7C15ull) ^ n.is15); }
};
struct Entry {
    std::string path;
    bool bad = false;
};
std::unordered_map<Name, Entry, NameHash> g_names;
int g_messages = 0;

bool hex16(const char* s, uint64_t* out) {
    uint64_t v = 0;
    for (int i = 0; i < 16; ++i) {
        const char c = s[i];
        int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else return false;
        v = v << 4 | (uint64_t)d;
    }
    *out = v;
    return true;
}

/* "<16 hex>.png" or "<16 hex>-<16 hex>.png", case ignored. */
bool parse(const std::string& file, Name* n) {
    auto png = [](const char* s) { return (s[0] == '.') && std::tolower(s[1]) == 'p' && std::tolower(s[2]) == 'n' &&
                                          std::tolower(s[3]) == 'g' && s[4] == 0; };
    const char* s = file.c_str();
    if (file.size() == 20 && hex16(s, &n->page) && png(s + 16)) {
        n->palette = 0, n->is15 = true;
        return true;
    }
    if (file.size() == 37 && hex16(s, &n->page) && s[16] == '-' && hex16(s + 17, &n->palette) && png(s + 33)) {
        n->is15 = false;
        return true;
    }
    return false;
}

Name name_of(const TexKey* k) { return Name{k->page, k->depth < 2 ? k->palette : 0, k->depth >= 2}; }

int fail(Entry& e, const std::string& why) {
    e.bad = true;
    ++g_messages;
    std::fprintf(stderr, "[nativetm] texture pack: %s: %s, so the original is drawn\n", e.path.c_str(), why.c_str());
    return -1;
}
}  // namespace

extern "C" int texpack_open(const char* dir) {
    g_names.clear();
    std::error_code ec;
    fs::directory_iterator it(fs::u8path(dir), ec), end;
    if (ec) return -1;
    for (; it != end; it.increment(ec)) {
        if (ec) break;
        if (!it->is_regular_file(ec)) continue;
        Name n{};
        if (parse(it->path().filename().u8string(), &n)) g_names[n] = Entry{it->path().u8string(), false};
    }
    return (int)g_names.size();
}

extern "C" void texpack_close(void) { g_names.clear(); }

extern "C" int texpack_has(const TexKey* k) {
    if (g_names.empty()) return 0;
    auto f = g_names.find(name_of(k));
    return f != g_names.end() && !f->second.bad;
}

extern "C" int texpack_messages(void) { return g_messages; }

extern "C" int texpack_active(void) { return !g_names.empty(); }

extern "C" int texpack_load(const TexKey* k, uint8_t* rgba) {
    auto f = g_names.find(name_of(k));
    if (f == g_names.end() || f->second.bad) return -1;
    Entry& e = f->second;
    int w = 0, h = 0, n = 0;
    stbi_uc* px = stbi_load(e.path.c_str(), &w, &h, &n, 4);
    if (!px) return fail(e, std::string("not a PNG it can read (") + stbi_failure_reason() + ")");
    if (w != h || (w != 256 && w != 512 && w != 1024 && w != 2048)) {
        stbi_image_free(px);
        return fail(e, std::to_string(w) + "x" + std::to_string(h) + " pixels, not a square of 256, 512, 1024 or 2048");
    }
    const int S = TEXPACK_SIZE;
    if (w >= S) {
        const int f2 = w / S; /* 1 or 2: average f2 x f2 blocks */
        for (int y = 0; y < S; ++y)
            for (int x = 0; x < S; ++x)
                for (int c = 0; c < 4; ++c) {
                    int sum = 0;
                    for (int j = 0; j < f2; ++j)
                        for (int i = 0; i < f2; ++i) sum += px[(((size_t)(y * f2 + j)) * w + (x * f2 + i)) * 4 + c];
                    rgba[((size_t)y * S + x) * 4 + c] = (uint8_t)((sum + f2 * f2 / 2) / (f2 * f2));
                }
    } else {
        const int up = S / w; /* repeat each pixel up x up */
        for (int y = 0; y < S; ++y)
            for (int x = 0; x < S; ++x)
                std::memcpy(rgba + ((size_t)y * S + x) * 4, px + ((size_t)(y / up) * w + x / up) * 4, 4);
    }
    stbi_image_free(px);
    return 0;
}
