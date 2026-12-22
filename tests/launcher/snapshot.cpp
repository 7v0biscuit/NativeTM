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
    // Some history and saves, so the rows have something to show.
    const long long now = 1765850000;
    model.set_now(now - 26 * 3600);
    model.record_play(0, 5 * 3600 + 20 * 60);
    model.set_now(now);
    model.games()[0].cards = 2;
    model.games()[0].saved_at = now - 26 * 3600;
    model.games()[1].cards = 1;
    model.games()[1].saved_at = now - 3 * 86400;
    model.set_option("widescreen", 1);
    Scene scene(fonts);
    Canvas canvas(w, h);
    std::vector<uint32_t> px(size_t(w) * size_t(h));

    SceneState st;
    st.clock = "9:41 PM";
    st.hour = 21.7f;
    st.date = "Tuesday evening, 15 Dec";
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
    // A game's options menu.
    model.input(Input::down);
    settle(0.5);
    model.input(Input::options);
    settle(0.8);
    if (!shot("games-menu")) return 1;
    model.input(Input::back);
    // Settings, with a changed setting marked.
    model.input(Input::right);
    settle(0.8);
    model.input(Input::down);
    model.input(Input::down);
    settle(0.6);
    if (!shot("settings")) return 1;
    model.input(Input::confirm);
    settle(0.8);
    if (!shot("settings-panel")) return 1;
    model.input(Input::back);
    // The gamepad's page, with its buttons drawn.
    model.set_tab(Model::kSettings, 2);
    model.input(Input::down);
    settle(0.6);
    model.input(Input::confirm);
    settle(0.8);
    st.pad_hints = true;
    if (!shot("controls-info")) return 1;
    model.input(Input::back);
    model.set_tab(Model::kSettings, 0);
    model.input(Input::right);
    // Saves, one row per game.
    model.input(Input::right);
    settle(0.8);
    if (!shot("saves")) return 1;
    // Online, signed in, then a profile and a lobby page.
    {
        OnlineState o;
        o.available = true;
        o.signed_in = true;
        o.summary = "Road Warden  level 4  (1830 XP)  red wheel, Rookie";
        o.ranked_open = {true, false, false, false, false};
        model.set_online(o);
    }
    model.input(Input::right);
    settle(0.8);
    if (!shot("online")) return 1;
    model.set_online_page(InfoKind::profile, "Profile",
                          online_lines({"  Road Warden  level 4  (1830 XP)  red wheel, Rookie",
                                        "  tm1: rating 1532, Silver, 14 ranked matches this season (9 won, 5 lost)",
                                        "  badge: season 1, tm1, Bronze",
                                        "  tm1 won against Kestrel (rating 1532)"}));
    model.open_info(InfoKind::profile);
    settle(0.8);
    if (!shot("online-profile")) return 1;
    model.input(Input::back);
    model.set_online_page(InfoKind::lobby, "Ranked: Twisted Metal",
                          {{"", "lobby of 4 players for tm1:"},
                           {"", "  seed 1: Road Warden (rating 1532)"},
                           {"", "  seed 2: Kestrel (rating 1510)"},
                           {"", "  seed 3: Rivet (rating 1498)"},
                           {"", "  seed 4: Gravel (rating 1480)"},
                           {"", "match 1 against Gravel (controller 1)"}});
    model.open_info(InfoKind::lobby);
    settle(0.8);
    if (!shot("online-lobby")) return 1;
    model.input(Input::back);
    model.input(Input::left);
    model.input(Input::left);
    // Getting a game ready.
    st.pad_hints = false;
    model.input(Input::left);
    model.input(Input::left);
    model.input(Input::left);
    st.busy = true;
    st.busy_title = "Twisted Metal 2";
    st.time += 60;
    st.busy_since = st.time - 47;
    st.status = "Compiling the game for this computer (312 of 540)";
    settle(0.8);
    if (!shot("getting-ready")) return 1;
    // The Mods page of each game, with a made-up vehicle.
    for (int game = 0; game < 5; ++game) {
        Model garage(true);
        garage.games()[size_t(game)].disc = "Game (USA).cue";
        garage.games()[size_t(game)].disc_found = true;
        Garage g;
        g.game = game;
        g.imports = game == 1;
        if (g.imports)
            for (int i = 1; i <= 6; ++i) g.rows.push_back({"Imported car " + std::to_string(i), 0, false, 0, false, garage.games()[size_t(i % 2 ? 0 : 2)].title, i == 1 ? 1 : i == 2 ? 2 : 3});
        for (int i = 1; i <= 12; ++i) g.rows.push_back({"Car " + std::to_string(i), i == 2 ? 2 : 0});
        garage.update(0, false);  // opens on the game with a disc
        garage.set_garage(g);
        garage.point(Model::kMods, garage.mod_rows() + 1);
        for (int i = 0; i < 240; ++i) garage.update(1.0 / 60, false);
        VehicleCard card;
        card.name = g.rows[1].name;
        card.game = game;
        card.width = 160;
        card.height = 100;
        card.pixels.assign(160 * 100, 0);
        for (int y = 25; y < 75; ++y)
            for (int x = 20; x < 140; ++x) card.pixels[size_t(y * 160 + x)] = 0xFF3060C0u;
        card.stats = {{"Armor", "120 \xE2\x86\x92 150", 0.9f, true}, {"Top speed", "80", 0.6f, false},
                      {"Special damage", "35", 0.4f, false}};
        SceneState gs;
        gs.time = 6;
        gs.vehicle = &card;
        Canvas gc;
        gc.resize(w, h);
        std::vector<uint32_t> gp(size_t(w) * size_t(h));
        Scene gscene(fonts);
        for (gs.time = 5; gs.time < 6; gs.time += 0.1) gscene.draw(gc, garage, gs, gp.data(), w);
        gs.time = 8;
        gscene.draw(gc, garage, gs, gp.data(), w);
        if (!write_bmp(dir + "/vehicles" + std::to_string(game + 1) + ".bmp", gp, w, h)) return 1;
        ++shots;
    }
    std::printf("wrote %d frames to %s\n", shots, dir.c_str());
    return 0;
}
