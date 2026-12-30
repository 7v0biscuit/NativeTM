#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "../testing.h"
#include "menu.h"
#include "model.h"

using nativetm::ingame::Event;
using nativetm::ingame::In;
using nativetm::ingame::Menu;
using Page = nativetm::ingame::Menu::Page;

namespace {
// Moves the selection to the row with this text on the current page.
void go_to(Menu& m, const std::string& row) {
    for (int i = 0; i < 20; ++i) m.input(In::up);
    for (int i = 0; i < 20 && m.rows()[size_t(m.selected())] != row; ++i) m.input(In::down);
}

bool has_line(const std::vector<std::string>& lines, const std::string& part) {
    for (const auto& l : lines)
        if (l.find(part) != std::string::npos) return true;
    return false;
}
}  // namespace

TEST(opens_on_resume) {
    Menu m(false);
    CHECK(!m.is_open());
    m.open();
    CHECK(m.is_open());
    CHECK(m.page() == Page::main);
    const std::vector<std::string> want = {"Resume", "Picture", "Sound", "Controls", "Quit to launcher"};
    CHECK(m.rows() == want);
    CHECK_EQ(m.selected(), 0);
}

TEST(confirm_on_resume_closes) {
    Menu m(false);
    m.open();
    const Event e = m.input(In::confirm);
    CHECK(e.kind == Event::closed);
    CHECK(!m.is_open());
}

TEST(picture_lists_the_launcher_settings) {
    Menu m(false);
    m.open();
    go_to(m, "Picture");
    m.input(In::confirm);
    CHECK(m.page() == Page::picture);
    nativetm::launcher::Model model(false);
    std::vector<std::string> want;
    for (const char* k : {"scale", "anti-aliasing", "look", "widescreen", "filter", "fullscreen", "vsync", "smoothing"})
        want.push_back(model.option(k).title);
    CHECK(m.rows() == want);
}

TEST(right_changes_a_setting_at_once) {
    Menu m(false);
    m.set("widescreen", "off");
    m.open();
    go_to(m, "Picture");
    m.input(In::confirm);
    go_to(m, "Widescreen");
    CHECK_EQ(m.value_text(m.selected()), std::string("Off"));
    const Event e = m.input(In::right);
    CHECK(e.kind == Event::changed);
    CHECK_EQ(e.key, std::string("widescreen"));
    CHECK_EQ(e.value, std::string("on"));
    CHECK_EQ(m.value_text(m.selected()), std::string("On"));
    // Already at the last choice: nothing changes.
    CHECK(m.input(In::right).kind == Event::none);
}

TEST(back_goes_up_then_closes) {
    Menu m(false);
    m.open();
    go_to(m, "Sound");
    m.input(In::confirm);
    CHECK(m.page() == Page::sound);
    CHECK(m.input(In::back).kind == Event::none);
    CHECK(m.page() == Page::main);
    CHECK(m.input(In::back).kind == Event::closed);
    CHECK(!m.is_open());
}

TEST(quit_asks_first) {
    Menu m(false);
    m.open();
    go_to(m, "Quit to launcher");
    CHECK(m.input(In::confirm).kind == Event::none);
    CHECK(m.page() == Page::quit);
    // The question starts on keeping playing, so a double press stays.
    CHECK(m.input(In::confirm).kind == Event::none);
    CHECK(m.page() == Page::main);
    go_to(m, "Quit to launcher");
    m.input(In::confirm);
    m.input(In::up);
    CHECK(m.input(In::confirm).kind == Event::quit);
    CHECK(!m.is_open());
    m.open();
    go_to(m, "Quit to launcher");
    m.input(In::confirm);
    CHECK(m.input(In::back).kind == Event::none);
    CHECK(m.page() == Page::main);
}

TEST(online_says_the_match_keeps_going) {
    Menu offline(false), online(true);
    offline.open();
    online.open();
    CHECK(!has_line(offline.notes(), "keeps going"));
    CHECK(has_line(online.notes(), "keeps going"));
}

TEST(sound_page_has_music_and_effects) {
    Menu m(false);
    m.set("music", "30");
    m.open();
    go_to(m, "Sound");
    m.input(In::confirm);
    const std::vector<std::string> want = {"Volume", "Music", "Effects"};
    CHECK(m.rows() == want);
    CHECK_EQ(m.value_text(1), std::string("30%"));
    CHECK_EQ(m.value_text(2), std::string("100%"));
}

TEST(set_takes_the_current_values) {
    Menu m(false);
    m.set("volume", "40");
    m.set("scale", "2");
    m.set("nonsense", "1");
    m.open();
    go_to(m, "Sound");
    m.input(In::confirm);
    CHECK_EQ(m.value_text(0), std::string("40%"));
    m.input(In::back);
    go_to(m, "Picture");
    m.input(In::confirm);
    CHECK_EQ(m.value_text(0), nativetm::launcher::Model(false).option("scale").choices[1].first);
}

namespace {
std::vector<uint32_t> drawn(const Menu& m, int w, int h) {
    std::vector<uint32_t> px(size_t(w) * h, 0x12345678u);
    m.draw(px.data(), w, h);
    return px;
}
int alpha(uint32_t p) { return int(p >> 24); }
int bright(uint32_t p) { return int((p >> 16) & 255) + int((p >> 8) & 255) + int(p & 255); }
// The brightest pixel of the band 8% of the height tall around y.
int band_peak(const std::vector<uint32_t>& px, int w, int h, float y) {
    int best = 0;
    for (int j = std::max(0, int(y) - h / 50); j < std::min(h, int(y) + h / 50); ++j)
        for (int x = w / 3; x < w * 2 / 3; ++x) {
            const uint32_t p = px[size_t(j) * w + x];
            if (alpha(p) > 200) best = std::max(best, int((p >> 16) & 255) - int(p & 255));
        }
    return best;
}
}  // namespace

TEST(the_menu_draws_over_a_dimmed_game) {
    Menu m(false);
    const int w = 960, h = 540;
    for (uint32_t p : drawn(m, w, h)) CHECK_EQ(alpha(p), 0);
    m.open();
    auto px = drawn(m, w, h);
    int clear = 0;
    for (uint32_t p : px) clear += alpha(p) == 0;
    CHECK_EQ(clear, 0);
    // The selection is a red bar: redder on the selected row than the next.
    const int on = band_peak(px, w, h, m.row_y(0, w, h)), off = band_peak(px, w, h, m.row_y(1, w, h));
    CHECK(on > off + 40);
    m.input(In::down);
    px = drawn(m, w, h);
    CHECK(band_peak(px, w, h, m.row_y(1, w, h)) > band_peak(px, w, h, m.row_y(0, w, h)) + 40);
}

TEST(the_menu_draws_at_any_size) {
    Menu m(false);
    m.open();
    // The panel (nearly opaque) takes the same share of a small and a big window.
    double share[2];
    const int sizes[2][2] = {{640, 360}, {2560, 1440}};
    for (int k = 0; k < 2; ++k) {
        const int w = sizes[k][0], h = sizes[k][1];
        auto px = drawn(m, w, h);
        size_t panel = 0;
        for (uint32_t p : px) panel += alpha(p) > 200;
        share[k] = double(panel) / double(px.size());
        CHECK(share[k] > 0.05);
    }
    CHECK(share[0] / share[1] > 0.8 && share[0] / share[1] < 1.25);
    CHECK(m.row_y(1, 2560, 1440) - m.row_y(0, 2560, 1440) > 3.5f * (m.row_y(1, 640, 360) - m.row_y(0, 640, 360)));
}

TEST(controls_page_shows_the_players_own_keys) {
    Menu m(false);
    m.open();
    go_to(m, "Controls");
    m.input(In::confirm);
    CHECK(m.page() == Menu::Page::controls);
    auto has = [&](const std::string& text) {
        for (const std::string& r : m.rows())
            if (r.find(text) != std::string::npos) return true;
        return false;
    };
    CHECK(has("Cross: Z"));
    CHECK(has("A controller works as it is labelled"));
    m.set("keys", "cross=44");
    m.set("pad-buttons", "cross=3");
    CHECK(has("Cross: Space"));
    CHECK(!has("Cross: Z"));
    CHECK(has("set in the launcher"));
}

int main() { return run_all_tests(); }
