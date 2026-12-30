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

int main() { return run_all_tests(); }
