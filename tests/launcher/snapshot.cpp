// Renders launcher frames without a window and writes them as BMP files, so the
// look can be checked by eye and a frame can be drawn in CI.
//
//   nativetm-launcher-snapshot <out-dir> [width height]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "model.h"
#include "scene.h"
#include "text.h"

using namespace nativetm::launcher;

static bool write_bmp(const std::string& path, const std::vector<uint32_t>& px, int w, int h) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const uint32_t row = uint32_t(w) * 3u, pad = (4u - row % 4u) % 4u;
    const uint32_t data = (row + pad) * uint32_t(h), size = 54u + data;
    uint8_t hdr[54] = {'B', 'M'};
    auto put32 = [&](int at, uint32_t v) {
        for (int i = 0; i < 4; ++i) hdr[at + i] = uint8_t(v >> (8 * i));
    };
    put32(2, size);
    put32(10, 54);
    put32(14, 40);
    put32(18, uint32_t(w));
    put32(22, uint32_t(h));
    hdr[26] = 1;
    hdr[28] = 24;
    put32(34, data);
    std::fwrite(hdr, 1, 54, f);
    std::vector<uint8_t> line(row + pad, 0);
    for (int y = h - 1; y >= 0; --y) {
        for (int x = 0; x < w; ++x) {
            const uint32_t p = px[size_t(y) * size_t(w) + size_t(x)];
            line[size_t(x) * 3 + 0] = uint8_t(p);
            line[size_t(x) * 3 + 1] = uint8_t(p >> 8);
            line[size_t(x) * 3 + 2] = uint8_t(p >> 16);
        }
        std::fwrite(line.data(), 1, line.size(), f);
    }
    std::fclose(f);
    return true;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <out-dir> [width height]\n", argv[0]);
        return 2;
    }
    const std::string dir = argv[1];
    const int w = argc > 3 ? std::atoi(argv[2]) : 1280;
    const int h = argc > 3 ? std::atoi(argv[3]) : 720;

    std::error_code ec;
    std::filesystem::create_directories(dir, ec);

    Fonts fonts;
    if (!fonts.load_embedded()) {
        std::fprintf(stderr, "fonts did not load\n");
        return 1;
    }
    Model model(true);
    model.games()[0].disc = "Twisted Metal (USA).cue";
    model.games()[0].disc_found = true;
    model.games()[1].disc = "Twisted Metal 2 (USA).cue";
    model.games()[1].disc_found = true;
    Scene scene(fonts);
    Canvas canvas(w, h);
    std::vector<uint32_t> px(size_t(w) * size_t(h));

    SceneState st;
    st.clock = "9:41 PM";
    st.date = "Tue 15 Dec";
    st.controllers = 1;

    int shots = 0;
    auto settle = [&](double secs) {
        for (int i = 0; i < int(secs * 60); ++i) {
            model.update(1.0 / 60, false);
            st.time += 1.0 / 60;
            // The scene notices moves as it draws, as it would every frame.
            if (i == 0) scene.draw(canvas, model, st);
        }
    };
    auto shot = [&](const char* name) {
        scene.draw(canvas, model, st);
        canvas.to_argb(px.data(), w);
        const std::string path = dir + "/" + name + ".bmp";
        if (!write_bmp(path, px, w, h)) {
            std::fprintf(stderr, "could not write %s\n", path.c_str());
            return false;
        }
        ++shots;
        return true;
    };

    settle(2.0);
    if (!shot("home")) return 1;
    model.input(Input::down);
    settle(0.8);
    if (!shot("games-tm2")) return 1;
    model.input(Input::right);
    settle(0.8);
    model.input(Input::down);
    settle(0.6);
    if (!shot("settings")) return 1;
    model.input(Input::confirm);
    settle(0.8);
    model.input(Input::down);
    settle(0.6);
    if (!shot("settings-panel")) return 1;
    model.input(Input::back);
    model.input(Input::right);
    settle(0.6);
    model.input(Input::confirm);
    settle(0.8);
    st.pad_hints = true;
    if (!shot("controls-info")) return 1;
    model.input(Input::back);
    model.input(Input::right);
    model.input(Input::right);
    st.busy = true;
    st.status = "Building Twisted Metal 2 for this computer";
    settle(0.8);
    if (!shot("system-busy")) return 1;
    std::printf("wrote %d frames to %s\n", shots, dir.c_str());
    return 0;
}
