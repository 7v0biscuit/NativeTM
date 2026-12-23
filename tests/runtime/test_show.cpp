// Car select: an imported vehicle is drawn in place of the game's own car.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

#include "../testing.h"
#include "backend.h"
#include "gpu.h"
extern "C" {
#include "gpu_internal.h"
}
#include "imports.h"
#include "psx_runtime.h"
#include "show.h"

extern "C" RecompFunc recomp_lookup(uint32_t) { return nullptr; }

namespace {

constexpr uint32_t kPlayer = 0x80010000u, kNext = 0x80010010u, kList = 0x80010020u, kFirst = 0x80002000u;

uint32_t xy(int x, int y) { return uint32_t(y & 0xFFFF) << 16 | uint32_t(x & 0xFFFF); }
uint16_t px(int x, int y) { return gpu_vram()[y * 1024 + x]; }
bool green(uint16_t p) { return (p >> 5 & 31) > 8 && (p & 31) == 0 && (p >> 10 & 31) == 0; }
bool red(uint16_t p) { return (p & 31) > 8 && (p >> 5 & 31) == 0; }

// One upright square, 2048 wide and high, all green, seen from both sides.
std::string vehicle(const char* name, size_t cut = 0) {
    std::vector<uint8_t> d;
    const auto num = [&](uint32_t v, int n) {
        for (int i = 0; i < n; ++i) d.push_back(uint8_t(v >> (8 * i)));
    };
    num(0x534D544E, 4);
    for (int v : {704, 256, 64, 32}) num(uint32_t(v), 2);
    num(4, 4), num(1, 4);
    for (const auto& p : {std::pair{-1024, 2048}, {1024, 2048}, {-1024, 0}, {1024, 0}})
        num(uint16_t(p.first), 2), num(uint16_t(p.second), 2), num(0, 2), num(0, 2);
    for (int v : {0, 1, 2, 3}) num(uint32_t(v), 2);
    num(0, 4), num(0, 4);                       // texture places
    num(704 / 16 | (256 + 31) << 6, 2);         // colours on the last row
    num(704 / 64 | 16, 2);
    num(0, 4);
    for (int i = 0; i < 64 * 32; ++i) num(i >= 31 * 64 ? 31u << 5 : 0u, 2);
    const auto dir = std::filesystem::temp_directory_path() / "nativetm-show-test" / name;
    std::filesystem::create_directories(dir);
    std::ofstream(dir / "shown.bin", std::ios::binary).write(reinterpret_cast<const char*>(d.data()), std::streamsize(d.size() - cut));
    std::ofstream(dir / "numbers.txt") << "name = NEW CAR\n";
    return dir.string();
}

void start(const RecompShow& place) {
    imports_clear();
    mem_reset();
    gpu_init(soft_renderer_create(gpu_vram()));
    gpu_gp0_write(0xE3000000);
    gpu_gp0_write(0xE4000000 | (511u << 10) | 1023u);
    show_place(&place);
}

// Straight ahead, `away` from the eye, in the middle of the screen.
void look(CPUContext& c, int away) {
    for (int i = 0; i < 5; ++i) gte_write_ctrl(&c.gte, i, 0);
    gte_write_ctrl(&c.gte, 0, 4096), gte_write_ctrl(&c.gte, 2, 4096), gte_write_ctrl(&c.gte, 4, 4096);
    gte_write_ctrl(&c.gte, 5, 0), gte_write_ctrl(&c.gte, 6, 0), gte_write_ctrl(&c.gte, 7, uint32_t(away));
    gte_write_ctrl(&c.gte, 24, 160u << 16), gte_write_ctrl(&c.gte, 25, 120u << 16), gte_write_ctrl(&c.gte, 26, 256);
}

// The game's own car: a red box at (150,50), through the list at kList.
void game_draws(CPUContext& c) {
    rt_gte_command(&c, 0x4A180001);
    const uint32_t at = mem_read32(kNext);
    mem_write32(at, 3u << 24 | 0xFFFFFFu);
    mem_write32(at + 4, 0x020000FFu);
    mem_write32(at + 8, xy(144, 50));
    mem_write32(at + 12, xy(16, 8));
    mem_write32(kList, at & 0xFFFFFF);
    mem_write32(kNext, at + 16);
}

void draw_list() {
    mem_write32(0x1F8010A0, kList & 0xFFFFFF);
    mem_write32(0x1F8010A4, 0);
    mem_write32(0x1F8010A8, 0x01000401);
}

const RecompShow kPlace = {kPlayer, 1, 512, 0, 0, 0, 0, 0, 0};

void add(const char* text) {
    char err[200] = "";
    CHECK_EQ(imports_add(text, err, sizeof(err)), 0);
}

}  // namespace

TEST(the_games_car_is_replaced_by_the_imported_one) {
    start(kPlace);
    add(("1=" + vehicle("one")).c_str());
    static CPUContext c;
    look(c, 1024);
    mem_write32(kNext, kFirst);
    CHECK_EQ(rt_import_show(kNext, 0), 1);
    CHECK_EQ(rt_import_show(kNext, 0), 0);  // the game's own drawing goes on as ever
    game_draws(c);
    rt_import_shown();
    draw_list();
    CHECK(!red(px(150, 54)));
    CHECK(green(px(160, 100)));  // 256 units over the ground at 1024 away: 64 pixels
    CHECK(green(px(135, 118)) && green(px(185, 60)));
    CHECK_EQ(int(px(160, 125)), 0);
    CHECK_EQ(int(px(120, 100)), 0);
}

TEST(the_games_drawing_settings_do_not_matter_and_stay) {
    start(kPlace);
    add(("1=" + vehicle("one")).c_str());
    static CPUContext c;
    look(c, 1024);
    mem_write32(kNext, kFirst);
    // Marking every pixel, leaving marked ones alone, and a texture window.
    for (int y = 90; y < 110; ++y)
        for (int x = 150; x < 170; ++x) gpu_vram()[y * 1024 + x] = 0x8000;
    gpu_gp0_write(0xE1000009);
    gpu_gp0_write(0xE2000C63);
    gpu_gp0_write(0xE6000003);
    CHECK_EQ(rt_import_show(kNext, 0), 1);
    game_draws(c);
    rt_import_shown();
    draw_list();
    CHECK(green(px(160, 100)));
    CHECK_EQ(int(px(704, 256)), 0);  // the picture is stored as it is, see-through parts too
    CHECK_EQ(int(g_gpu.texpage), 9);
    CHECK_EQ(g_gpu.texwindow, 0xC63u);
    CHECK(g_gpu.set_mask == 1 && g_gpu.check_mask == 1);
}

TEST(only_the_player_with_an_import_sees_one) {
    start(kPlace);
    add(("2=" + vehicle("two")).c_str());
    mem_write32(kNext, kFirst);
    CHECK_EQ(rt_import_show(kNext, 0), 0);
    CHECK_EQ(rt_import_shown_name(0x80020000u), 0x80020000u);
    mem_write32(kPlayer, 1);
    CHECK_EQ(rt_import_show(kNext, 0), 1);
    rt_import_shown();
    const uint32_t name = rt_import_shown_name(0x80020000u);
    std::string text;
    for (uint32_t k = 0; mem_read8(name + k); ++k) text += char(mem_read8(name + k));
    CHECK(text == "NEW CAR");
    mem_write32(kPlayer, 0x80012345u);  // something else is kept there for now
    CHECK(rt_import_shown_name(0x80020000u) == name);
    mem_write32(kPlayer, 0);
    CHECK_EQ(rt_import_shown_name(0x80020000u), 0x80020000u);
}

TEST(a_note_that_was_never_drawn_runs_out) {
    start(kPlace);
    add(("1=" + vehicle("one")).c_str());
    static CPUContext c;
    look(c, 1024);
    mem_write32(kNext, kFirst);
    CHECK_EQ(rt_import_show(kNext, 0), 1);
    game_draws(c);
    rt_import_shown();
    for (int i = 0; i < 20; ++i) show_vblank();
    draw_list();
    CHECK(red(px(150, 54)));  // by now something else is in that memory
    CHECK_EQ(int(px(160, 100)), 0);
}

TEST(shapes_linked_to_a_list_entry_are_found) {
    start(kPlace);
    add(("1=" + vehicle("one")).c_str());
    static CPUContext c;
    look(c, 1024);
    mem_write32(kNext, kFirst);
    CHECK_EQ(rt_import_show(kFirst, kList), 1);
    game_draws(c);
    rt_import_shown();
    draw_list();
    CHECK(!red(px(150, 54)) && green(px(160, 100)));
}

TEST(a_flat_picture_and_its_name_are_replaced) {
    RecompShow flat = {kPlayer, 3, 0, 0, 0, 0x1A, xy(20, 30), 0x14, xy(150, 60)};
    start(flat);
    add(("1=" + vehicle("one")).c_str());
    const auto quad = [](uint32_t at, uint32_t next, int x, int y, int w, int h, uint32_t page) {
        const uint32_t words[10] = {9u << 24 | next, 0x2C808080u, xy(x, y), 0, xy(x + w, y), page << 16, xy(x, y + h), 0, xy(x + w, y + h), 0};
        for (uint32_t i = 0; i < 10; ++i) mem_write32(at + i * 4, words[i]);
    };
    // The pages the game's pictures are in are all red.
    for (int y = 0; y < 512; ++y)
        for (int x = 256; x < 700; ++x) gpu_vram()[y * 1024 + x] = 31;
    for (int x = 0; x < 16; ++x) gpu_vram()[x] = 31;
    mem_write32(kList, 0x2000);
    quad(kFirst, 0x3000, 20, 30, 100, 160, 0x1A);
    quad(0x80003000u, 0xFFFFFF, 150, 60, 146, 30, 0x14);
    draw_list();
    int car = 0, own = 0, letters = 0;
    for (int y = 30; y < 190; ++y)
        for (int x = 20; x < 120; ++x) car += green(px(x, y)), own += red(px(x, y));
    for (int y = 60; y < 90; ++y)
        for (int x = 150; x < 250; ++x) letters += px(x, y) != 0;
    CHECK(car > 200 && own == 0);
    CHECK(letters > 200 && letters < 2000);
    mem_write32(kPlayer, 3);  // the other player has none
    draw_list();
    CHECK(red(px(30, 40)));
}

TEST(a_broken_file_shows_the_games_own_car) {
    start(kPlace);
    add(("1=" + vehicle("short", 100)).c_str());
    mem_write32(kNext, kFirst);
    CHECK_EQ(rt_import_show(kNext, 0), 0);
}

int main() { return run_all_tests(); }
