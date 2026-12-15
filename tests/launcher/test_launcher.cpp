// The launcher's menus, settings file and drawing, all without a window.
#include <cmath>
#include <string>
#include <vector>

#include "../testing.h"
#include "canvas.h"
#include "model.h"
#include "scene.h"
#include "text.h"

using namespace nativetm::launcher;

static void settle(Model& m, double secs = 2.0) {
    for (int i = 0; i < int(secs * 60); ++i) m.update(1.0 / 60, false);
}

TEST(starts_on_the_first_game) {
    Model m(false);
    CHECK_EQ(m.category(), 0);
    CHECK_EQ(m.item(0), 0);
    CHECK_EQ(int(m.categories().size()), 5);
    const std::vector<Item> games = m.items(0);
    CHECK_EQ(int(games.size()), 6);  // five games and "Add a disc image"
    CHECK(games[0].action == Action::play);
    CHECK(games.back().action == Action::add_disc);
}

TEST(moves_along_the_bar_and_stops_at_the_ends) {
    Model m(false);
    m.input(Input::left);
    CHECK_EQ(m.category(), 0);
    for (int i = 0; i < 10; ++i) m.input(Input::right);
    CHECK_EQ(m.category(), 4);
    m.input(Input::left);
    CHECK_EQ(m.category(), 3);
}

TEST(each_category_remembers_its_item) {
    Model m(false);
    m.input(Input::down);
    m.input(Input::down);
    m.input(Input::right);
    m.input(Input::down);
    m.input(Input::left);
    CHECK_EQ(m.item(0), 2);
    CHECK_EQ(m.item(1), 1);
    for (int i = 0; i < 20; ++i) m.input(Input::down);
    CHECK_EQ(m.item(0), 5);
}

TEST(positions_ease_towards_the_selection) {
    Model m(false);
    m.input(Input::right);
    m.update(1.0 / 60, false);
    CHECK(m.category_at() > 0.f && m.category_at() < 1.f);
    settle(m);
    CHECK_EQ(m.category_at(), 1.f);
    Model still(false);
    still.input(Input::right);
    still.update(1.0 / 60, true);
    CHECK_EQ(still.category_at(), 1.f);
}

TEST(play_and_add_disc_go_to_the_app) {
    Model m(false);
    m.input(Input::down);
    Request r = m.input(Input::confirm);
    CHECK(r.action == Action::play);
    CHECK_EQ(r.arg, 1);
    for (int i = 0; i < 10; ++i) m.input(Input::down);
    r = m.input(Input::confirm);
    CHECK(r.action == Action::add_disc);
}

TEST(options_panel_sets_a_value) {
    Model m(true);
    m.input(Input::right);  // Settings, first item: renderer
    CHECK(m.input(Input::confirm).action == Action::none);
    CHECK(m.panel() == Model::Panel::options);
    CHECK_EQ(m.panel_choice(), 0);
    m.input(Input::down);
    m.input(Input::down);  // Automatic, Direct3D 12, Vulkan
    m.input(Input::confirm);
    CHECK(m.panel() == Model::Panel::none);
    CHECK_EQ(m.option("renderer").value, 2);
    CHECK(m.dirty());
    // Back leaves the value as it was.
    m.input(Input::confirm);
    m.input(Input::up);
    m.input(Input::back);
    CHECK_EQ(m.option("renderer").value, 2);
}

TEST(panel_keeps_arrows_to_itself) {
    Model m(false);
    m.input(Input::right);
    m.input(Input::confirm);
    m.input(Input::right);
    CHECK_EQ(m.category(), 1);
    CHECK(m.panel() == Model::Panel::options);
}

TEST(info_panel_opens_and_closes) {
    Model m(false);
    m.input(Input::right);
    m.input(Input::right);
    m.input(Input::confirm);
    CHECK(m.panel() == Model::Panel::info);
    CHECK(m.panel_info() == InfoKind::keyboard);
    CHECK(!m.info(InfoKind::keyboard).empty());
    m.input(Input::back);
    CHECK(m.panel() == Model::Panel::none);
}

TEST(windows_only_offers_direct3d_on_windows) {
    Model win(true), other(false);
    CHECK_EQ(int(win.option("renderer").choices.size()), 4);
    CHECK_EQ(int(other.option("renderer").choices.size()), 3);
}

TEST(game_args_leave_out_defaults) {
    Model m(false);
    CHECK(m.game_args().empty());
    m.set_option("scale", 1);
    m.set_option("fullscreen", 1);
    m.set_option("widescreen", 1);
    m.set_option("true-colour", 2);
    m.set_option("motion", 1);  // launcher only
    const std::vector<std::string> want = {"--scale", "2", "--widescreen", "on", "--fullscreen", "--true-colour", "off"};
    CHECK(m.game_args() == want);
}

TEST(settings_survive_a_save_and_load) {
    Model m(false);
    m.set_option("renderer", 2);
    m.set_option("cpu-speed", 6);
    m.set_option("rebuild", 1);
    m.games()[3].disc = "C:\\Games\\TM4 (USA).cue";
    const std::string text = m.save();
    Model back(false);
    back.load(text);
    CHECK_EQ(back.option("renderer").value, 2);
    CHECK_EQ(back.option("cpu-speed").value, 6);
    CHECK(back.rebuild_next());
    CHECK_EQ(back.games()[3].disc, std::string("C:\\Games\\TM4 (USA).cue"));
    CHECK(back.games()[0].disc.empty());
    CHECK(!back.dirty());
}

TEST(load_ignores_what_it_does_not_know) {
    Model m(false);
    m.load("# comment\r\nscale=99\r\nnope=1\r\nfilter=bilinear\r\ndisc.tm9=x\r\n");
    CHECK_EQ(m.option("scale").value, 3);
    CHECK_EQ(m.option("filter").value, 1);
}

TEST(boot_files_find_their_game) {
    Model m(false);
    CHECK_EQ(m.game_for_boot("SCUS_943.06"), 1);
    CHECK_EQ(m.game_for_boot("scus_946.42"), 4);
    CHECK_EQ(m.game_for_boot("SLUS_000.00"), -1);
}

TEST(mouse_points_then_presses) {
    Model m(false);
    m.point(0, 3);
    CHECK_EQ(m.item(0), 3);
    CHECK(m.press(0, 2).action == Action::none);  // first press selects
    CHECK(m.press(0, 2).action == Action::play);  // second press plays
    m.press(1, 0);
    m.press(1, 0);
    CHECK(m.panel() == Model::Panel::options);
    m.press_choice(1);
    CHECK_EQ(m.option("renderer").value, 1);
}

TEST(circles_are_smooth_and_round) {
    Canvas c(64, 64);
    fill_rect(c, {0, 0, 64, 64}, rgb(0, 0, 0));
    fill_circle(c, 32, 32, 20.5f, rgb(255, 255, 255), 1.f);
    // Mirror-symmetric coverage at the edge, and partial coverage there.
    for (int i = 0; i < 64; ++i) {
        const float a = c.get(i, 32).r, b = c.get(63 - i, 32).r, d = c.get(32, i).r;
        CHECK(std::fabs(a - b) < 0.02f);
        CHECK(std::fabs(a - d) < 0.02f);
    }
    CHECK(c.get(32, 32).r > 0.99f);
    CHECK(c.get(2, 2).r < 0.01f);
    const float edge = c.get(11, 32).r;  // the edge passes through this pixel's centre
    CHECK(edge > 0.2f && edge < 0.8f);
}

TEST(draws_every_screen_without_drawing_outside) {
    Fonts fonts;
    CHECK(fonts.load_embedded());
    Model m(true);
    Scene scene(fonts);
    SceneState st;
    st.clock = "21:41";
    st.date = "Tue 15 Dec";
    for (auto [w, h] : {std::pair{1280, 720}, std::pair{800, 600}, std::pair{1920, 1080}}) {
        Canvas c(w, h);
        for (int step = 0; step < 6; ++step) {
            settle(m, 0.5);
            st.time += 0.5;
            scene.draw(c, m, st);
            CHECK(!scene.hits().empty());
            for (const Hit& hit : scene.hits()) {
                CHECK(hit.area.x >= -1 && hit.area.y >= -1);
                CHECK(hit.area.x + hit.area.w <= float(w) + 1 && hit.area.y + hit.area.h <= float(h) + 1);
            }
            m.input(step == 2 ? Input::confirm : Input::right);
        }
        m.input(Input::back);
    }
}

int main() { return run_all_tests(); }
