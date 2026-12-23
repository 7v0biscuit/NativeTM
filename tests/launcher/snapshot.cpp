// Renders launcher frames without a window and writes them as BMP files, so the
// look can be checked by eye and a frame can be drawn in CI.
//
//   nativetm-launcher-snapshot <out-dir> [width height]
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

#include "model.h"
#include "scene.h"
#include "text.h"
#include "garage.h"
#include "preview.h"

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
        std::fprintf(stderr, "usage: %s <out-dir> [width height [folder of disc files]]\n", argv[0]);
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
    // Some discs, history and saves, so the pages have something to show.
    const long long now = 1765850000;
    const auto fill = [&](Model& m) {
        for (int g = 0; g < 3; ++g) {
            m.games()[size_t(g)].disc = "Game " + std::to_string(g + 1) + " (USA).cue";
            m.games()[size_t(g)].disc_found = g < 2;
        }
        m.set_now(now - 26 * 3600);
        m.record_play(0, 5 * 3600 + 20 * 60);
        m.set_now(now);
        m.games()[0].cards = 2;
        m.games()[0].saved_at = now - 26 * 3600;
        m.games()[1].cards = 1;
        m.games()[1].saved_at = now - 3 * 86400;
        m.set_option("widescreen", 1);
        OnlineState o;
        o.available = o.signed_in = true;
        o.ranked_open = {true, true, true, true, true};
        o.unlocks = {{0, 0, 1, "Wheel"}, {0, 1, 1, "Flame"}, {0, 2, 3, "Shield"}, {0, 3, 9, "Crown"}, {1, 0, 1, "White"}, {1, 1, 4, "Teal"}};
        m.set_online(o);
    };
    OnlineProfile me;
    read_profile({"  Road Warden  level 4  (2130 XP)  teal wheel, Rookie", "  ranked: rating 1532, Silver, 14 ranked matches this season (9 won, 5 lost)",
                  "  badge: season 1, ranked, Bronze", "  tm1 won against Kestrel (rating 1532)", "  tm3 lost against Rivet (rating 1518)",
                  "  smallbrawl won against Gravel (rating 1534)"}, me);
    me.colour = "Teal";
    me.icon = "Wheel";
    int shots = 0;
    bool good = true;
    // Each picture starts from a menu of its own: get there, wait a while, draw.
    using Go = std::function<void(Model&, SceneState&)>;
    const auto shot = [&](const std::string& name, const Go& go, const Go& then = nullptr) {
        Model model(true);
        fill(model);
        Scene scene(fonts);
        Canvas canvas(w, h);
        std::vector<uint32_t> px(size_t(w) * size_t(h));
        SceneState st;
        st.clock = "9:41 PM";
        st.hour = 21.7f;
        st.date = "Tuesday evening, 15 Dec";
        st.controllers = 1;
        const auto run = [&](double secs) {
            for (double t = 0; t < secs; t += 1.0 / 20) {
                for (int i = 0; i < 3; ++i) model.update(1.0 / 60, false);
                st.time += 1.0 / 20;
                if (secs - t < 0.8 || t == 0) scene.draw(canvas, model, st);
            }
        };
        run(1.5);
        if (go) go(model, st);
        run(1.6);
        if (then) {
            then(model, st);
            run(1.2);
        }
        scene.draw(canvas, model, st, px.data(), w);
        good = write_bmp(dir + "/" + name + ".bmp", px, w, h) && good;
        ++shots;
    };
    const auto settings = [&](const std::string& key, int choose = -1) {
        // The picked option stays on its own tab.
        return Go([key, choose](Model& m, SceneState&) {
            for (int t = 0; t < 4; ++t) {
                m.set_tab(Model::kSettings, t);
                const std::vector<Item> list = m.items(Model::kSettings);
                for (int i = 0; i < int(list.size()); ++i)
                    if (list[size_t(i)].action == Action::option && m.options()[size_t(list[size_t(i)].arg)].key == key) {
                        m.point(Model::kSettings, i);
                        if (choose >= 0) {
                            m.input(Input::confirm);
                            for (int k = m.panel_choice(); k < choose; ++k) m.input(Input::down);
                        }
                        return;
                    }
            }
        });
    };
    const auto page = [](int category, int tab, int item) {
        return Go([=](Model& m, SceneState&) {
            m.set_tab(category, tab);
            m.point(category, item);
        });
    };
    // The vehicles themselves come from the player's discs, so the pictures
    // have none unless they are given a folder with the discs' files.
    const std::string discs = argc > 4 ? argv[4] : "";
    static const char* const ids[5] = {"tm1", "tm2", "tm3", "tm4", "smallbrawl"};
    const auto picture = [discs](int game, const std::string& id, int size) {
        nativetm::vehicles::Image out;
        for (const nativetm::vehicles::GarageVehicle& v : nativetm::vehicles::garage_vehicles(ids[game])) {
            if (v.id != id || discs.empty()) continue;
            nativetm::vehicles::Vehicle car;
            std::string err;
            const auto file = [&](const std::string& name, std::vector<uint8_t>& bytes) {
                std::ifstream f(discs + "/" + ids[game] + "/" + name, std::ios::binary);
                bytes.assign(std::istreambuf_iterator<char>(f), {});
                return !bytes.empty();
            };
            if (nativetm::vehicles::load_garage_car(v, file, car, err)) nativetm::vehicles::draw_preview(car, {2.4f, 0.35f, 0}, size, size, out);
        }
        return out.pixels;
    };
    static std::vector<uint32_t> hero_px = picture(0, "sweet_tooth", Scene::hero_size(w, h));
    static Hero hero{0, Scene::hero_size(w, h), Scene::hero_size(w, h), &hero_px, "Sweet Tooth", {2.4f, 0, 0.8f}, 1.f};
    shot("home", [&](Model&, SceneState& st) { if (!hero_px.empty()) st.hero = &hero; });
    shot("home-disc", page(Model::kGames, 0, 1));
    shot("home-no-disc", page(Model::kGames, 0, 4));
    shot("home-lost", page(Model::kGames, 0, 2));
    shot("surprise", page(Model::kGames, 0, 5));
    shot("add-disc", page(Model::kGames, 0, 6));
    shot("games-menu", page(Model::kGames, 0, 1), [](Model& m, SceneState&) { m.input(Input::options); });
    for (const char* key : {"renderer", "fullscreen", "widescreen", "scale", "filter", "true-colour", "precise-vertices", "smoothing", "frame-limit",
                            "late-input", "cpu-speed", "motion", "updates", "rebuild"})
        shot(std::string("set-") + key, settings(key));
    shot("settings-open", settings("scale", 7));
    shot("reset", page(Model::kSettings, 3, 3));
    shot("gamepad", page(Model::kSettings, 2, 0), [](Model& m, SceneState& st) {
        m.input(Input::confirm);
        st.pad_hints = true;
        st.held = button::cross | button::up;
    });
    shot("keyboard", page(Model::kSettings, 2, 1));
    shot("saves", page(Model::kSaves, 0, 0));
    shot("folders", page(Model::kSaves, 0, 3));
    shot("about", page(Model::kSystem, 0, 0));
    shot("quit", page(Model::kSystem, 0, 2));
    shot("online", page(Model::kOnline, 0, 0));
    shot("online-sign-in", [](Model& m, SceneState&) {
        OnlineState o;
        o.available = true;
        m.set_online(o);
        m.point(Model::kOnline, 0);
    });
    shot("online-profile", [&](Model& m, SceneState&) {
        m.set_profile(&me);
        m.set_tab(Model::kOnline, 1);
        m.point(Model::kOnline, 0);
    });
    shot("online-look", [&](Model& m, SceneState&) {
        m.set_profile(&me);
        m.set_tab(Model::kOnline, 1);
        m.point(Model::kOnline, 2);
    }, [](Model& m, SceneState&) { m.input(Input::confirm); });
    shot("online-waiting-profile", page(Model::kOnline, 1, 0));
    const auto board = [&](int which) {
        return Go([&me, which](Model& m, SceneState&) {
            Model::BoardPage b;
            b.known = true;
            b.board.season = "Season 2";
            const char* const names[] = {"Kestrel", "Road Warden", "Rivet", "Gravel", "Moth", "Sundog", "Bracket", "Tin Man", "Cinder", "Oxbow", "Larkspur", "Vandal", "Tarmac", "Juniper"};
            const char* const tiers[] = {"Champion", "Diamond", "Diamond", "Platinum", "Gold", "Gold", "Silver", "Silver", "Silver", "Bronze", "Bronze", "Bronze", "Bronze", "Bronze"};
            for (int i = 0; i < 14; ++i) b.board.rows.push_back({i + 1, names[i], which ? 2210 - i * 63 : 31 - 2 * i, which ? tiers[i] : "Rookie", which ? "9 won, 5 lost" : std::to_string(48210 - 3000 * i)});
            m.set_profile(&me);
            m.set_board(which, b);
            m.set_tab(Model::kOnline, 2);
            m.point(Model::kOnline, which);
        });
    };
    shot("online-board", board(1));
    shot("online-levels", board(0), [](Model& m, SceneState&) { m.input(Input::confirm); });
    const auto lobby = [](std::vector<std::string> lines) {
        return Go([lines](Model& m, SceneState&) {
            m.set_tab(Model::kOnline, 0);
            m.point(Model::kOnline, 0);
            Lobby l;
            l.me = "Road Warden";
            for (const std::string& t : lines) lobby_line(l, t);
            m.set_lobby(l);
            m.open_info(InfoKind::lobby);
        });
    };
    shot("lobby-preparing", lobby({}), [](Model&, SceneState& st) {
        st.busy = true;
        st.status = "Twisted Metal III: checking level 4 of 9";
    });
    shot("lobby-waiting", lobby({"waiting for players"}));
    const std::vector<std::string> six = {"lobby of 8 players:", "  seed 1: Road Warden (rating 1532)", "  seed 2: Kestrel (rating 1510)", "  seed 3: Rivet (rating 1498)",
                                          "  seed 4: Gravel (rating 1480)", "  seed 5: Moth (rating 1466)", "  seed 6: Sundog (rating 1401)",
                                          "  seed 7: Bracket (rating 1388)", "  seed 8: Tin Man (rating 1350)"};
    // Between rounds, with what the last match earned; then the end.
    std::vector<std::string> after = six;
    after.push_back("match 1: Road Warden beat Tin Man (ratings 1556 and 1326)");
    after.push_back("you: rating 1532 to 1556, Diamond after 15; level 4 to 5, 3105 XP; +325 XP: match 100 + win 50 + first win today 150 + win streak 25");
    shot("lobby-earned", lobby(after));
    after.push_back("1. Road Warden");
    shot("lobby-over", lobby(after));
    shot("lobby-playing", lobby([&] {
        std::vector<std::string> l = six;
        l.push_back("match 1 against Tin Man (controller 1)");
        l.push_back("the draw: Twisted Metal III, North Pole");
        return l;
    }()));
    shot("name-entry", [](Model& m, SceneState&) {
        m.point(Model::kOnline, 0);
        m.ask_text("Choose your name", "3 to 16 letters, digits, spaces, - and _. Everyone sees it.", "", 3, 16, Action::online_name);
        m.type_text("Road War");
    });
    // The busy card.
    shot("getting-ready", [](Model&, SceneState& st) {
        st.busy = true;
        st.busy_title = "Twisted Metal 2";
        st.time += 60;
        st.busy_since = st.time - 47;
        st.status = "Compiling the game for this computer (312 of 540)";
    });
    // The Mods page of each game, with made-up numbers.
    static VehicleCard card;
    card.stats = {{"Armor", "120 \xE2\x86\x92 150", 0.9f, true}, {"Top speed", "80", 0.6f, false}, {"Acceleration", "12", 0.5f, false},
                  {"Braking", "9", 0.35f, false}, {"Steering", "22", 0.7f, false}, {"Grip", "14", 0.45f, false}, {"Special damage", "35", 0.4f, false}};
    card.facts = {{"Special", "Homing rockets"}, {"Bio", "2 pages"}, {"Changed", "1 number"}};
    static std::vector<std::vector<uint32_t>> thumbs[5];
    static std::vector<uint32_t> big[5];
    // The second vehicle's turn on the card; imports come from other games.
    static const std::pair<int, const char*> guests[6] = {{0, "crimson_fury"}, {2, "club_kid"}, {3, "goggle_eyes"},
                                                          {4, "mime"}, {0, "pit_viper"}, {3, "microblast"}};
    static std::vector<GarageRow> rows[5];
    for (int g = 0; g < 5; ++g) {
        const auto title = [](const nativetm::vehicles::GarageVehicle& v) { return std::string(v.name); };
        if (g == 1)
            for (int i = 0; i < 6; ++i)
                for (const nativetm::vehicles::GarageVehicle& v : nativetm::vehicles::garage_vehicles(ids[guests[i].first]))
                    if (v.id == guests[i].second) {
                        rows[g].push_back({title(v), 0, false, 0, false, Model(false).games()[size_t(guests[i].first)].title, i < 3 ? i + 1 : 0});
                        thumbs[g].push_back(picture(guests[i].first, v.id, h / 10));
                    }
        for (const nativetm::vehicles::GarageVehicle& v : nativetm::vehicles::garage_vehicles(ids[g])) {
            rows[g].push_back({title(v), rows[g].size() == 2 ? 2 : 0});
            thumbs[g].push_back(picture(g, v.id, h / 10));
        }
        big[g] = g == 1 ? picture(guests[1].first, guests[1].second, Scene::vehicle_size(w, h))
                        : picture(g, nativetm::vehicles::garage_vehicles(ids[g])[1].id, Scene::vehicle_size(w, h));
    }
    const auto mods = [&](int game, int row) {
        return Go([game, row, w, h](Model& m, SceneState& st) {
            for (GameSlot& g : m.games()) g.disc = "Game (USA).cue", g.disc_found = true;
            Garage g;
            g.game = game;
            g.imports = game == 1;
            g.numbers_changed = 3;
            g.files = {"CAR1.TIM", "MUSIC.XA"};
            g.rows = rows[game];
            m.set_tab(Model::kMods, game);
            m.set_garage(g);
            m.point(Model::kMods, row < 0 ? -row - 1 : m.mod_rows() + row);
            card.game = game == 1 ? guests[1].first : game;
            card.name = g.rows[1].name;
            card.pixels = big[game];
            card.width = card.height = big[game].empty() ? 0 : Scene::vehicle_size(w, h);
            card.ground = {2.4f, 0, 0.77f};
            st.vehicle = row < 0 ? nullptr : &card;
            st.thumbs = &thumbs[game];
            st.thumb_size = h / 10;
        });
    };
    for (int game = 0; game < 5; ++game) shot("vehicles" + std::to_string(game + 1), mods(game, 1));
    shot("mods-numbers", mods(0, -1));
    shot("mods-files", mods(0, -2));
    shot("mods-import", mods(1, -4));
    shot("mods-slots", mods(1, -4), [](Model& m, SceneState&) {
        // Only the first player's slot is filled.
        Garage g = m.garage();
        for (size_t i = 1; i < g.rows.size(); ++i)
            if (!g.rows[i].from.empty()) g.rows[i].driver = 0;
        m.set_garage(g);
    });
    shot("mods-menu", mods(1, 1), [](Model& m, SceneState&) { m.input(Input::confirm); });
    shot("mods-no-disc", page(Model::kMods, 4, 0));
    {
        // Every icon, large.
        Canvas sheet(w, h);
        fill_rect(sheet, {0, 0, float(w), float(h)}, rgb(26, 18, 20));
        const int count = int(Icon::burst) + 1;
        const float cell = float(w) / 10.f;
        for (int i = 0; i < count; ++i)
            draw_icon(sheet, Icon(i), cell * (float(i % 10) + 0.5f), cell * (float(i / 10) + 0.55f), cell * 0.62f, rgb(248, 244, 244), 1.f);
        std::vector<uint32_t> px(size_t(w) * size_t(h));
        sheet.to_argb(px.data(), w);
        good = write_bmp(dir + "/icons.bmp", px, w, h) && good;
        ++shots;
    }
    if (!good) {
        std::fprintf(stderr, "could not write to %s\n", dir.c_str());
        return 1;
    }
    std::printf("wrote %d frames to %s\n", shots, dir.c_str());
    return 0;
}
