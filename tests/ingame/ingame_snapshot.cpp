// Writes each page of the in-game menu as a BMP over a grey test picture, to
// look at: ingame_snapshot OUTDIR [w h].
#include <cstdio>
#include <string>
#include <vector>

#include "menu.h"

using nativetm::ingame::In;
using nativetm::ingame::Menu;

static void write_bmp(const std::string& path, const std::vector<uint32_t>& over, int w, int h) {
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    const int row = w * 3 + (4 - w * 3 % 4) % 4, size = 54 + row * h;
    unsigned char hd[54] = {'B', 'M'};
    auto put = [&](int at, int v) { for (int k = 0; k < 4; ++k) hd[at + k] = (unsigned char)(v >> (8 * k)); };
    put(2, size); put(10, 54); put(14, 40); put(18, w); put(22, h);
    hd[26] = 1; hd[28] = 24;
    std::fwrite(hd, 1, 54, f);
    std::vector<unsigned char> line(size_t(row), 0);
    for (int y = h - 1; y >= 0; --y) {
        for (int x = 0; x < w; ++x) {
            const uint32_t p = over[size_t(y) * w + x];
            const float a = float(p >> 24) / 255.f;
            // A checked grey and orange picture stands in for the game.
            const int game = ((x / 40 + y / 40) % 2) ? 170 : 90;
            const int g[3] = {game / 3, game * 2 / 3, game};
            for (int k = 0; k < 3; ++k) {
                const int src = int((p >> (8 * k)) & 255);
                line[size_t(x) * 3 + k] = (unsigned char)(src * a + g[k] * (1 - a));
            }
        }
        std::fwrite(line.data(), 1, line.size(), f);
    }
    std::fclose(f);
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const std::string dir = argv[1];
    const int w = argc > 3 ? std::stoi(argv[2]) : 1280, h = argc > 3 ? std::stoi(argv[3]) : 720;
    std::vector<uint32_t> px(size_t(w) * h);
    int n = 0;
    auto shot = [&](const Menu& m, const char* name) {
        m.draw(px.data(), w, h);
        write_bmp(dir + "/" + name + ".bmp", px, w, h);
        ++n;
    };
    Menu m(false);
    m.open();
    shot(m, "main");
    m.input(In::down);
    m.input(In::confirm);
    m.input(In::down);
    m.input(In::down);
    shot(m, "picture");
    m.input(In::back);
    m.input(In::down);
    m.input(In::confirm);
    shot(m, "sound");
    m.input(In::back);
    m.input(In::down);
    m.input(In::confirm);
    shot(m, "controls");
    m.set("keys", "cross=44 l3=225 r3=229");  // the longest: every pair has a key
    m.set("pad-buttons", "cross=3");
    shot(m, "controls-mine");
    m.input(In::back);
    m.input(In::down);
    m.input(In::confirm);
    shot(m, "quit");
    Menu online(true);
    online.open();
    shot(online, "online");
    std::printf("wrote %d pages to %s\n", n, dir.c_str());
    return 0;
}
