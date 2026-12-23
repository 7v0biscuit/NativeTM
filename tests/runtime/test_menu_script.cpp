// The buttons a ranked match presses in a game's menus.
#include <string>

#include "../testing.h"
#include "menu_script.h"
#include "psx_runtime.h"

extern "C" RecompFunc recomp_lookup(uint32_t) { return nullptr; }

namespace {

constexpr uint32_t kState = 0x80010000u;

bool parse(const std::string& text, uint32_t level, MenuScript& m) {
    char err[300] = "";
    const bool ok = menu_script_parse(text.c_str(), level, &m, err, sizeof err) != 0;
    CHECK(ok == (err[0] == 0));
    return ok;
}

// How many times a port's button goes down over some frames, the players holding `held`.
int downs(MenuScript& m, int frames, int port, uint16_t button, uint16_t held = 0) {
    int n = 0;
    bool was = false;
    for (int i = 0; i < frames; ++i) {
        uint16_t b[2] = {held, held};
        CHECK_EQ(menu_script_frame(&m, b), 0);
        const bool now = (b[port] & button) != 0;
        n += now && !was;
        was = now;
    }
    return n;
}

}  // namespace

TEST(it_turns_to_the_level_by_itself) {
    mem_reset();
    for (uint32_t level : {0u, 1u, 5u}) {
        MenuScript m;
        CHECK(parse("wait 100, cross, right xlevel, p2 cross", level, m));
        CHECK_EQ(downs(m, 100, 0, 0xFFFF, RT_PAD_CIRCLE), 0);  // the players' buttons do nothing
        CHECK_EQ(downs(m, MENU_PRESS + MENU_GAP, 0, RT_PAD_CROSS), 1);
        CHECK_EQ(downs(m, int(level) * (MENU_PRESS + MENU_GAP), 0, RT_PAD_RIGHT), int(level));
        CHECK_EQ(downs(m, 1, 1, RT_PAD_CROSS), 1);
        CHECK(menu_script_busy(&m) == 1);
    }
}

TEST(the_players_only_pick_their_cars) {
    mem_reset();
    MenuScript m;
    CHECK(parse("players left right cross until u8 0x80010000 == 6, until u8 0x80010000 == 7, start", 0, m));
    uint16_t b[2] = {RT_PAD_LEFT | RT_PAD_CIRCLE, RT_PAD_CROSS | RT_PAD_TRIANGLE | RT_PAD_START};
    menu_script_frame(&m, b);
    CHECK(b[0] == RT_PAD_LEFT && b[1] == RT_PAD_CROSS);
    CHECK_EQ(menu_script_busy(&m), 0);
    mem_write8(kState, 6);
    b[0] = b[1] = RT_PAD_LEFT;
    menu_script_frame(&m, b);
    CHECK(b[0] == 0 && b[1] == 0);  // picked: it goes on by itself
    mem_write8(kState, 7);
    CHECK_EQ(downs(m, MENU_PRESS + MENU_GAP, 0, RT_PAD_START), 1);
    b[0] = b[1] = RT_PAD_START | RT_PAD_SQUARE;  // the match: everything but pausing
    menu_script_frame(&m, b);
    CHECK(b[0] == RT_PAD_SQUARE && b[1] == RT_PAD_SQUARE);
    CHECK_EQ(menu_script_busy(&m), 0);
}

TEST(a_player_who_never_picks_gets_a_car) {
    mem_reset();
    MenuScript m;
    CHECK(parse("players left right cross until u8 0x80010000 == 6", 0, m));
    CHECK_EQ(downs(m, MENU_PICK_FRAMES, 0, RT_PAD_CROSS), 0);
    CHECK_EQ(downs(m, 240, 1, RT_PAD_CROSS), 1);
    CHECK_EQ(downs(m, 240, 0, RT_PAD_RIGHT), 1);  // in case that car is locked
    // The second player's time starts when the first has picked, once.
    CHECK(parse("players left right cross until u8 0x80010000 == 6", 0, m));
    CHECK_EQ(downs(m, MENU_PICK_FRAMES - 10, 0, RT_PAD_CROSS), 0);
    CHECK_EQ(downs(m, 5, 0, RT_PAD_CROSS, RT_PAD_CROSS), 1);
    CHECK_EQ(downs(m, MENU_PICK_FRAMES - 10, 0, RT_PAD_CROSS), 0);
    CHECK_EQ(downs(m, 5, 0, RT_PAD_CROSS, RT_PAD_CROSS), 1);
    CHECK_EQ(downs(m, 100, 0, RT_PAD_CROSS), 1);
}

TEST(a_menu_that_never_comes_ends_it) {
    mem_reset();
    MenuScript m;
    CHECK(parse("until s16 0x80010000 < 0", 0, m));
    uint16_t b[2] = {0, 0};
    int r = 0, n = 0;
    while (r == 0 && n < 100000) r = menu_script_frame(&m, b), ++n;
    CHECK_EQ(n, MENU_STUCK_FRAMES + 1);
    MenuScript again;
    CHECK(parse("until s16 0x80010000 < 0", 0, again));
    mem_write16(kState, 0xFFFF);
    menu_script_frame(&again, b);
    CHECK_EQ(menu_script_busy(&again), 0);
}

TEST(bad_steps_are_refused) {
    MenuScript m;
    for (const char* t : {"jump", "wait", "wait -1", "wait ten", "cross twice", "cross x", "p2", "until u8 0x80010000", "until u9 0x80010000 == 1",
                          "until u8 0x10 == 1", "until u8 0x80010000 = 1", "players cross", "players jump until u8 0x80010000 == 1", "cross xlevel up"})
        CHECK(!parse(t, 0, m));
    CHECK(parse("", 0, m));
    CHECK(parse(" cross ,, wait 5 ", 0, m));
    CHECK_EQ(m.steps, 2);
}

int main() { return run_all_tests(); }
