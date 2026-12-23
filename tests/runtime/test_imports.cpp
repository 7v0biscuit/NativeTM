// Imported vehicles: files handed to the game in place of its own.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

#include "imports.h"
#include "../testing.h"

extern "C" RecompFunc recomp_lookup(uint32_t) { return nullptr; }

namespace fs = std::filesystem;

namespace {

std::string made(const char* name, const std::string& model, const std::string& textures) {
    const fs::path dir = fs::temp_directory_path() / "nativetm-imports-test";
    fs::create_directories(dir);
    fs::create_directories(dir / name);
    std::ofstream(dir / name / "RK.DMD", std::ios::binary) << model;
    std::ofstream(dir / name / "RK.TMS", std::ios::binary) << textures;
    return (dir / name).string();
}

constexpr uint32_t kTextures = 0x80010100u, kComputerTextures = 0x80010200u, kModels = 0x80010300u, kComputerModels = 0x80010400u;

int call(CPUContext& c, uint32_t from, uint32_t driver, const char* file = "RK") {
    const bool model = from == kModels || from == kComputerModels;
    const std::string name = std::string(model ? "\\DMD\\" : "\\TMS\\") + file + (model ? ".DMD;1" : ".TMS;1");
    for (size_t i = 0; i <= name.size(); ++i) mem_write8(0x80030000u + uint32_t(i), uint8_t(name.c_str()[i]));
    c.a1 = 0x80030000u;
    c.ra = from;
    c.s1 = driver;
    c.a0 = 0x80020000u;
    c.s0 = 0x80020000u;
    c.v0 = 77;
    return rt_import(&c, kTextures, kComputerTextures, kModels, kComputerModels);
}

}  // namespace

TEST(a_drivers_files_are_replaced) {
    mem_reset();
    imports_clear();
    char err[1200] = "";
    CHECK(imports_add(("2=" + made("two", "MODEL", "PAINT!")).c_str(), err, sizeof(err)) == 0);
    CHECK(imports_add(("c1=" + made("three", "OTHER", "SKIN")).c_str(), err, sizeof(err)) == 0);
    CPUContext c{};
    CHECK(call(c, kTextures, 0) == 0);  // player 1 has none
    CHECK(c.v0 == 77);
    CHECK(call(c, 0x80010500u, 1) == 0);  // some other file
    CHECK(call(c, kTextures, 1) == 1);
    CHECK(c.v0 == 6);
    CHECK(mem_read8(0x80020000u) == 'P' && mem_read8(0x80020005u) == '!');
    CHECK(call(c, kModels, 1) == 1);
    CHECK(c.v0 == 0);  // takes none of the game's own memory
    CHECK(c.s0 >= 0x80800000u);
    CHECK(mem_read8(c.s0) == 'M' && mem_read8(c.s0 + 4) == 'L');
    const uint32_t player = c.s0;
    CHECK(call(c, kComputerModels, 0) == 1);
    CHECK(c.s0 != player && mem_read8(c.s0) == 'O');
    CHECK(call(c, kComputerModels, 1) == 0);
    CHECK(call(c, kModels, 1, "AX") == 0);  // the folder has no such car: the game's own
    CHECK(call(c, kModels, 1, "..\\..") == 0);
    CHECK(call(c, kComputerModels, 5000) == 0);
    imports_clear();
    CHECK(call(c, kModels, 1) == 0);
    mem_use_imports(0);
}

TEST(an_imported_car_gets_its_own_numbers) {
    mem_reset();
    imports_clear();
    const std::string two = made("two", "MODEL", "PAINT!"), three = made("three", "OTHER", "SKIN");
    std::ofstream(two + "/numbers.txt") << "armor = 120\nnonsense\ntop_speed = 90\n";
    std::ofstream(three + "/numbers.txt") << "armor = 55\n";
    char err[1200];
    CHECK(imports_add(("2=" + two).c_str(), err, sizeof(err)) == 0);
    CHECK(imports_add(("c2=" + three).c_str(), err, sizeof(err)) == 0);
    static const RecompStat stats[] = {{"axel.armor", 0, 0, 100, nullptr, 0}, {"axel.grip", 0, 0, 7, nullptr, 0}, {"axel.top_speed", 0, 0, 80, nullptr, 0}};
    imports_use_stats(stats, 3);
    CPUContext c{};
    c.s1 = 0x80040000u;
    mem_write16(c.s1, 1);
    c.ra = 1;
    rt_import_setup(&c, 1, 2, 0x80050000u);
    CHECK_EQ(rt_stat(0, 100), 120u);
    CHECK_EQ(rt_stat(1, 7), 7u);  // not one of its own
    CHECK_EQ(rt_stat(2, 80), 90u);
    mem_write16(c.s1, 0);  // player 1 drives the game's own
    rt_import_setup(&c, 1, 2, 0x80050000u);
    CHECK_EQ(rt_stat(0, 100), 100u);
    mem_write8(0x80050005u, 2);  // two kinds: cars 4 and 9
    mem_write8(0x8005000Au, 4);
    mem_write8(0x8005000Bu, 9);
    c.ra = 2;
    c.a1 = (9 + 2) << 4;
    rt_import_setup(&c, 1, 2, 0x80050000u);
    CHECK_EQ(rt_stat(0, 100), 55u);
    c.a1 = (4 + 2) << 4;
    rt_import_setup(&c, 1, 2, 0x80050000u);
    CHECK_EQ(rt_stat(0, 100), 100u);
    imports_clear();
    mem_use_imports(0);
}

TEST(an_imported_car_fires_its_own_special) {
    mem_reset();
    imports_clear();
    const std::string two = made("two", "MODEL", "PAINT!"), three = made("three", "OTHER", "SKIN");
    std::ofstream(two + "/numbers.txt") << "special = 128\nspecial_damage = 9\narmor = 120\n";
    std::ofstream(three + "/numbers.txt") << "special = 48\n";
    char err[1200];
    CHECK(imports_add(("2=" + two).c_str(), err, sizeof(err)) == 0);
    CHECK(imports_add(("c1=" + three).c_str(), err, sizeof(err)) == 0);
    static const RecompStat stats[] = {{"spectre.special_damage", 0, 0, 12, nullptr, 0}, {"axel.armor", 0, 0, 100, nullptr, 0}};
    imports_use_stats(stats, 2);
    CPUContext c{};
    const uint32_t one = 0x80040000u, other = 0x80041000u, computer = 0x80042000u;
    mem_write16(one, 0);
    mem_write16(other, 1);
    c.ra = 1;
    c.s1 = one;
    rt_import_setup(&c, 1, 2, 0x80050000u);
    c.s1 = other;
    rt_import_setup(&c, 1, 2, 0x80050000u);
    mem_write8(0x80050005u, 1);
    mem_write8(0x8005000Au, 4);
    c.ra = 2;
    c.s0 = computer;
    c.a1 = (4 + 2) << 4;
    rt_import_setup(&c, 1, 2, 0x80050000u);
    CHECK_EQ(rt_import_special(other, 144), 128u);
    CHECK_EQ(rt_stat(0, 12), 9u);
    CHECK_EQ(rt_import_special(one, 144), 144u);  // drives the game's own
    CHECK_EQ(rt_stat(0, 12), 12u);
    CHECK_EQ(rt_import_special(computer, 96), 48u);
    CHECK_EQ(rt_stat(0, 12), 12u);  // that one brings no number
    CHECK_EQ(rt_import_special(0x80099000u, 32), 32u);
    imports_clear();
    CHECK_EQ(rt_import_special(other, 144), 144u);
    mem_use_imports(0);
}

TEST(a_bad_vehicle_is_refused) {
    char err[1200];
    const std::string good = made("two", "MODEL", "PAINT!");
    for (const std::string& t : {"3=" + good, "0=" + good, "c9=" + good, "x=" + good, good, std::string("1=")}) {
        err[0] = 0;
        CHECK(imports_add(t.c_str(), err, sizeof(err)) == -1);
        CHECK(err[0] != 0);
    }
    imports_clear();
}

namespace {

void put(uint32_t at, std::initializer_list<uint32_t> words) {
    for (uint32_t w : words) mem_write32(at, w), at += 4;
}

}  // namespace

// Twisted Metal III lists the kinds of car in a match and loads a file for each.
TEST(an_imported_car_is_a_kind_of_its_own) {
    mem_reset();
    imports_clear();
    const std::string two = made("two", "", ""), three = made("three", "", "");
    std::ofstream(two + "/numbers.txt") << "name = PIT VIPER\nspecial = 9\n";
    std::ofstream(three + "/numbers.txt") << "special = 99\n";
    std::string file(64, 'm');
    std::ofstream(two + "/car.bin", std::ios::binary) << file;
    char err[1200];
    CHECK(imports_add(("2=" + two).c_str(), err, sizeof(err)) == 0);
    CHECK(imports_add(("c1=" + three).c_str(), err, sizeof(err)) == 0);
    constexpr uint32_t kRoster = 0x80010000u, kPlayers = 0x80010100u, kMenu = 0x80010104u, kTable = 0x80010200u, kCount = 0x80010300u;
    put(kRoster, {4, 4, 7, 5, 14});
    put(kPlayers, {2, 2});
    rt_import_list(kRoster, kPlayers, 14, kMenu, 2);  // the car select has no drivers
    CHECK_EQ(rt_import_listed(kRoster + 4), 4u);
    mem_write32(kMenu, 0);
    rt_import_list(kRoster, kPlayers, 14, kMenu, 2);
    CHECK_EQ(rt_import_listed(kRoster), 4u);  // player 1 drives the game's own
    const uint32_t kind = rt_import_listed(kRoster + 4), computers = rt_import_listed(kRoster + 8);
    CHECK((kind & 0xFFu) == 9 && kind != 9);       // Roadkill's special, but not Roadkill
    CHECK((computers & 0xFFu) == 7 && computers != 7);  // no such car: it stays the one it was
    CHECK_EQ(rt_import_file(kRoster + 4), 9u);
    CHECK_EQ(rt_import_listed(kRoster + 12), 5u);   // the second computer driver has none
    CHECK_EQ(rt_import_listed(kRoster + 16), 14u);  // a boss
    // Its file takes the place of the one loaded, but for the sounds.
    CPUContext c{};
    put(kTable, {4, 0, kind, 0});
    mem_write32(kCount, 0);
    c.a0 = 0x80020000u;
    mem_write32(c.a0 + 20, 0x500);
    rt_import_loaded(&c, kTable, kCount);
    CHECK_EQ(c.a0, 0x80020000u);
    mem_write32(kCount, 1);
    rt_import_loaded(&c, kTable, kCount);
    CHECK(c.a0 >= 0x80800000u && mem_read8(c.a0) == 'm');
    CHECK_EQ(c.a0 + mem_read32(c.a0 + 20), 0x80020500u);
    // Its driver.
    constexpr uint32_t kArgs = 0x80030000u, kDriver = 0x80040000u;
    put(kArgs, {4, 0, 1});
    c.a1 = kArgs;
    rt_import_driver(&c);
    CHECK_EQ(mem_read32(kArgs), 9u);
    c.a0 = 9;
    rt_import_lookup(&c);
    CHECK_EQ(c.a0, kind);
    put(kDriver, {1, 9});
    CHECK_EQ(rt_import_record(kDriver + 4), kind);
    constexpr uint32_t kNames = 0x80050000u;
    const uint32_t name = mem_read32(kNames + rt_import_name(kDriver + 4, kNames) * 4);
    CHECK(mem_read8(name) == 'P' && mem_read8(name + 8) == 'R' && mem_read8(name + 9) == 0);
    put(kArgs, {4, 0, 0});
    rt_import_driver(&c);
    c.a0 = 4;
    rt_import_lookup(&c);
    CHECK(mem_read32(kArgs) == 4 && c.a0 == 4);
    put(kDriver, {0, 4});
    CHECK(rt_import_record(kDriver + 4) == 4 && rt_import_name(kDriver + 4, kNames) == 4);
    mem_use_imports(0);
}

int main() { return run_all_tests(); }
