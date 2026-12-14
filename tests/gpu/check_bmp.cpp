// check_bmp <file.bmp> <x> <y> <RRGGBB> [<x> <y> <RRGGBB> ...]
// Exits 0 when every listed pixel (top-left origin) has the given colour.
#include <cstdio>
#include <cstdlib>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 5 || (argc - 2) % 3 != 0) {
        std::fprintf(stderr, "usage: check_bmp <file.bmp> <x> <y> <RRGGBB> ...\n");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) {
        std::fprintf(stderr, "cannot open %s\n", argv[1]);
        return 1;
    }
    std::vector<unsigned char> b;
    int c;
    while ((c = std::fgetc(f)) != EOF) b.push_back(static_cast<unsigned char>(c));
    std::fclose(f);
    auto le32 = [&](size_t o) { return b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24); };
    if (b.size() < 54 || b[0] != 'B' || b[1] != 'M' || b[28] != 24) {
        std::fprintf(stderr, "%s is not a 24-bit BMP\n", argv[1]);
        return 1;
    }
    int w = le32(18), h = le32(22), off = le32(10), stride = (w * 3 + 3) & ~3;
    int bad = 0;
    for (int i = 2; i + 2 < argc; i += 3) {
        int x = std::atoi(argv[i]), y = std::atoi(argv[i + 1]);
        unsigned want = static_cast<unsigned>(std::strtoul(argv[i + 2], nullptr, 16));
        size_t p = static_cast<size_t>(off + (h - 1 - y) * stride + x * 3);
        if (x < 0 || y < 0 || x >= w || y >= h || p + 2 >= b.size()) {
            std::fprintf(stderr, "(%d,%d) outside the %dx%d image\n", x, y, w, h);
            ++bad;
            continue;
        }
        unsigned got = (b[p + 2] << 16) | (b[p + 1] << 8) | b[p];
        if (got != want) {
            std::fprintf(stderr, "(%d,%d): %06X, expected %06X\n", x, y, got, want);
            ++bad;
        }
    }
    return bad ? 1 : 0;
}
