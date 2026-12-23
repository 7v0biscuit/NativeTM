// Imported vehicles: files handed to the game in place of its own.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

#include "../recomp/iso_builder.h"
#include "disc_c.h"
#include "imports.h"
#include "gpu.h"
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

TEST(imported_cars_are_loaded_by_name) {
    mem_reset();
    imports_clear();
    mem_use_imports(1);
    const std::string two = made("two", "MODEL", "PAINT!"), three = made("three", "OTHER", "SKIN");
    std::ofstream(two + "/numbers.txt") << "driver = Axel  \nfile = 7\n";
    std::ofstream(three + "/numbers.txt") << "driver = Outlaw\nfile = 12\n";
    std::ofstream(two + "/car.bin", std::ios::binary) << std::string(3000, 'a');
    std::ofstream(three + "/car.bin", std::ios::binary) << std::string(10, 'b');
    IsoBuilder iso;
    iso.add("GAME.EXE", std::vector<uint8_t>(100, 1));
    const std::string image = (fs::temp_directory_path() / "nativetm-imports-test" / "disc.bin").string();
    const std::vector<uint8_t> bytes = iso.build_raw_mode2();
    std::ofstream(image, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    char err[1200] = "";
    CHECK(imports_add(("2=" + two).c_str(), err, sizeof(err)) == 0);
    CHECK(imports_add(("c1=" + three).c_str(), err, sizeof(err)) == 0);
    PsxDisc* disc = psx_disc_open(image.c_str(), err, sizeof(err));
    CHECK(disc != nullptr);
    if (!disc) return;
    imports_use_disc(disc);

    // Two players and one car of the computer's, each with a name of the game's.
    constexpr uint32_t kNames = 0x80050000u, kPlayers = 0x80050100u, kCount = 0x80050104u;
    for (uint32_t i = 0; i < 3; ++i) mem_write32(kNames + i * 4, 0x80060000u + i);
    mem_write32(kPlayers, 2);
    mem_write32(kCount, 3);
    rt_import_cars(kNames, kPlayers, kCount);
    const auto text = [](uint32_t at) {
        std::string s;
        while (mem_read8(at) && s.size() < 40) s += char(mem_read8(at++));
        return s;
    };
    CHECK_EQ(mem_read32(kNames), 0x80060000u);  // player 1 has none
    CHECK(text(mem_read32(kNames + 4)) == "Axel  ");  // the spaces tell it from the game's Axel
    CHECK(text(mem_read32(kNames + 8)) == "Outlaw");

    const auto find = [&](const std::string& name, uint32_t& lba, uint32_t& size) {
        for (size_t i = 0; i <= name.size(); ++i) mem_write8(0x80070000u + uint32_t(i), uint8_t(name.c_str()[i]));
        CPUContext c{};
        c.a0 = 0x80070000u, c.a1 = 0x80070100u;
        if (!rt_import_find(&c, c.a0, c.a1)) return false;
        const auto number = [&](uint32_t k) { return uint32_t(mem_read8(0x80070100u + k) >> 4) * 10 + (mem_read8(0x80070100u + k) & 15u); };
        lba = (number(0) * 60 + number(1)) * 75 + number(2) - 150, size = mem_read32(0x80070104u);
        return c.v0 == 1;
    };
    uint32_t lba = 0, size = 0;
    uint8_t raw[2352];
    CHECK(find("\\DATA\\NTM7.MR;1", lba, size) && size == 3000);
    CHECK(psx_disc_read_raw(disc, lba, raw) && raw[24] == 'a');
    CHECK(find("\\DATA\\NTM12.MR;1", lba, size) && size == 10);
    CHECK(psx_disc_read_raw(disc, lba, raw) && raw[24] == 'b');
    CHECK(!find("\\DATA\\NTM8.MR;1", lba, size));
    CHECK(!find("\\DATA\\AXEL.MR;1", lba, size));
    psx_disc_close(disc);
    imports_clear();
    mem_use_imports(0);
}

TEST(imported_cars_are_put_in_a_matchs_list_of_files) {
    mem_reset();
    imports_clear();
    mem_use_imports(1);
    const std::string two = made("two", "MODEL", "PAINT!"), three = made("three", "OTHER", "SKIN");
    std::ofstream(two + "/numbers.txt") << "file = 1\nsmall = 1\nspecial = 5\narmor = 70\n";
    std::ofstream(three + "/numbers.txt") << "file = 1\nsmall = 1\nspecial = 0\n";
    std::ofstream(two + "/car.bin", std::ios::binary) << std::string(3000, 'a');
    std::ofstream(two + "/small.bin", std::ios::binary) << std::string(20, 's');
    std::ofstream(three + "/car.bin", std::ios::binary) << std::string(10, 'b');  // and no small one
    IsoBuilder iso;
    iso.add("GAME.EXE", std::vector<uint8_t>(100, 1));
    const std::string image = (fs::temp_directory_path() / "nativetm-imports-test" / "disc.bin").string();
    const std::vector<uint8_t> bytes = iso.build_raw_mode2();
    std::ofstream(image, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    char err[1200] = "";
    CHECK(imports_add(("2=" + two).c_str(), err, sizeof(err)) == 0);
    CHECK(imports_add(("c1=" + three).c_str(), err, sizeof(err)) == 0);
    PsxDisc* disc = psx_disc_open(image.c_str(), err, sizeof(err));
    CHECK(disc != nullptr);
    if (!disc) return;
    imports_use_disc(disc);

    constexpr uint32_t kList = 0x80050000u, kCars = 0x80050100u, kOthers = 0x80050110u, kCount = 0x80050130u;
    uint32_t bosses = 16;
    const auto load = [&](const std::string& list, uint32_t second) {
        for (size_t i = 0; i <= list.size(); ++i) mem_write8(kList + uint32_t(i), uint8_t(list.c_str()[i]));
        mem_write32(kCars, 1), mem_write32(kCars + 4, second);
        mem_write32(kOthers, 8), mem_write32(kOthers + 4, 9), mem_write32(kCount, 2);
        CPUContext c{};
        c.a0 = kList;
        rt_import_match(&c, kCars, kOthers, kCount, bosses);
        std::string now;
        for (uint32_t at = kList; mem_read8(at); ++at) now += char(mem_read8(at));
        return now;
    };
    CHECK(load("LVL\\FH\n\rCAR\\CF\n\rCAR\\HH\n\rCAR\\PM\n\rCAR\\SH\n\r", 3) ==
          "LVL\\FH\n\rCAR\\CF\n\rCAR\\N1\n\rCAR\\N2\n\rCAR\\SH\n\r");
    CHECK(mem_read32(kCars) == 1 && mem_read32(kCars + 4) == 5 && mem_read32(kOthers) == 0 && mem_read32(kOthers + 4) == 9);
    // The second car of the match has the second player's numbers.
    constexpr uint32_t kFirst = 0x80100000u;
    static const RecompStat stats[] = {{"axel.armor", 0, 0, 40, nullptr, 0}};
    imports_use_stats(stats, 1);
    const auto numbers = [&](uint32_t car) {
        CPUContext c{};
        c.a0 = kFirst + car * 0x2000;
        rt_import_numbers(&c, kFirst, 0x2000);
        return rt_stat(0, 40);
    };
    // Both count as the same car: each driver takes the copy made of their file.
    for (uint32_t car = 0; car < 4; ++car) mem_write8(kFirst + car * 0x2000 + 0x1F82, uint8_t(car * 3));
    const auto copy = [&](uint32_t driver, int computer) {
        CPUContext c{};
        c.a1 = driver, c.a3 = 99;
        rt_import_take(&c, kFirst, 0x2000, 0x1F82, computer);
        return c.a3;
    };
    CHECK(copy(0, 0) == 0 && copy(1, 0) == 3 && copy(0, 1) == 6 && copy(1, 1) == 9 && copy(7, 1) == 99);
    CHECK(numbers(0) == 40 && numbers(1) == 70 && numbers(3) == 40 && numbers(9) == 40);
    // With one player the computer's come right after. A small level has small
    // files; without one the game's own car stays.
    CHECK(load("CRG\\CFG\n\rCRG\\PMG\n\r", 0xFFFFFFFFu) == "CRG\\CFG\n\rCRG\\PMG\n\r");
    CHECK(load("CRG\\CFG\n\rCRG\\HHG\n\r", 3) == "CRG\\CFG\n\rCRG\\N1G\n\r");
    CHECK(load("CAR\\CF\n\rCAR\\PM\n\r", 0xFFFFFFFFu) == "CAR\\CF\n\rCAR\\N2\n\r");

    bosses = 8;  // the computer's first car is one
    CHECK(load("CAR\\CF\n\rCAR\\PM\n\r", 0xFFFFFFFFu) == "CAR\\CF\n\rCAR\\PM\n\r" && mem_read32(kOthers) == 8);

    const auto size_of = [&](const std::string& name) {
        for (size_t i = 0; i <= name.size(); ++i) mem_write8(0x80070000u + uint32_t(i), uint8_t(name.c_str()[i]));
        CPUContext c{};
        return rt_import_find(&c, 0x80070000u, 0x80070100u) ? mem_read32(0x80070104u) : 0u;
    };
    CHECK_EQ(size_of("\\CAR\\N1.PSX;1"), 3000u);
    CHECK_EQ(size_of("\\CRG\\N1G.PSX;1"), 20u);
    CHECK_EQ(size_of("\\CAR\\N2.PSX;1"), 10u);
    CHECK_EQ(size_of("\\CRG\\N2G.PSX;1"), 0u);
    CHECK_EQ(size_of("\\CAR\\N0.PSX;1"), 0u);
    // The games' own files keep their names.
    for (const char* own : {"\\DATA\\N19STUDI.STR;1", "\\CAR\\N1X.PSX;1", "\\CAR\\N1;1", "\\CAR\\N;1", "\\CAR\\;1"}) CHECK_EQ(size_of(own), 0u);
    CHECK_EQ(size_of("\\CAR\\NX.PSX;1"), 0u);
    psx_disc_close(disc);
    imports_clear();
    mem_use_imports(0);
}

namespace {

// A level of the first game with one car, number 20: whole, worn and wrecked,
// each a body, a panel with the car's paint and a light with the level's.
constexpr uint32_t kLevel = 0x80018000u, kFirstComputer = 0x80100000u, kComputerSize = 0x560u, kBodyPlayer = 0x80010500u, kBodyComputer = 0x80010600u;

struct Level {
    uint32_t next = kLevel + 0x100;
    uint32_t bodies[3], far_bodies[3], treads[3], panels[3], lights[3];

    uint32_t take(uint32_t size) { return (next += size) - size; }
    uint32_t mesh(int faces, uint16_t page, uint16_t clut, uint8_t u, uint8_t v) {
        const uint32_t m = take(36), corners = take(32), at = take(uint32_t(faces) * 36);
        mem_write16(m, 0xFF00), mem_write32(m + 4, corners), mem_write32(m + 12, at), mem_write32(m + 16, uint32_t(faces));
        for (uint32_t i = 0; i < 4; ++i) mem_write16(corners + i * 8 + 4, uint16_t(i < 2 ? -16 : 30));
        for (uint32_t i = 0; i < uint32_t(faces); ++i) {
            const uint32_t f = at + i * 36;
            mem_write32(f, 0x09090104), mem_write32(f + 4, 0x00010000), mem_write32(f + 8, 0x00030002), mem_write32(f + 12, 0x15840000);
            mem_write32(f + 16, 0x2C808080);
            for (uint32_t k = 0; k < 4; ++k) mem_write16(f + 20 + k * 4, uint16_t((u + (k & 1) * 90) | (v + (k >> 1) * 90) << 8));
            mem_write16(f + 22, clut), mem_write16(f + 26, page);
        }
        return m;
    }
    uint32_t group(std::initializer_list<uint32_t> of, uint32_t id = 0) {
        const uint32_t g = take(24 + uint32_t(of.size()) * 4);
        mem_write32(g, 0x0701 & 0xFFFF), mem_write16(g + 2, uint16_t(id)), mem_write32(g + 20, uint32_t(of.size()));
        uint32_t k = 0;
        for (uint32_t c : of) mem_write32(g + 24 + 4 * k++, c);
        return g;
    }
    explicit Level(uint32_t id = 20) {
        uint32_t states[3];
        for (int i = 0; i < 3; ++i) {
            bodies[i] = mesh(6, 0x93, 0xC370, 0, 130), panels[i] = mesh(4, 0x93, 0xC370, 10, 140), lights[i] = mesh(2, 0x1C, 0xC8F6, 192, 128);
            far_bodies[i] = mesh(5, 0x93, 0xC370, 0, 130), treads[i] = mesh(9, 0x93, 0xC370, 0, 130);
            // Drawn from far away and from nearby.
            const uint32_t by_distance = take(28), far = take(12), near = take(12);
            mem_write8(by_distance, 2), mem_write32(by_distance + 16, 2), mem_write32(by_distance + 20, far), mem_write32(by_distance + 24, near);
            mem_write32(far, 90000), mem_write32(far + 4, 20000), mem_write32(far + 8, far_bodies[i]);
            mem_write32(near, 20000), mem_write32(near + 8, bodies[i]);
            const uint32_t moving = take(16);  // one picture of the treads, then the other
            mem_write8(moving, 9), mem_write8(moving + 6, 2), mem_write32(moving + 8, treads[i]), mem_write32(moving + 12, treads[i]);
            states[i] = group({panels[i], moving, by_distance, lights[i]});
        }
        const uint32_t car = take(24);
        mem_write32(car, 0x00150309), mem_write32(car + 4, 0x00030000);
        for (uint32_t i = 0; i < 3; ++i) mem_write32(car + 8 + i * 4, states[i]);
        const uint32_t other = group({mesh(6, 0x93, 0xC3B0, 0, 0)}, 7), root = group({group({car})}, id);
        mem_write32(kLevel, 0x50535844), mem_write32(kLevel + 0x14, 2), mem_write32(kLevel + 0x18, other), mem_write32(kLevel + 0x1C, root);
    }
};

std::string body_file(const char* name, int corners, int faces) {
    std::string b(16 + 512 + 128 * 128, 1);
    const auto word = [&](size_t at, uint32_t v) { for (int i = 0; i < 4; ++i) b[at + size_t(i)] = char(v >> i * 8); };
    word(0, 0x314D544E), word(4, uint32_t(corners)), word(8, uint32_t(faces)), word(12, uint32_t(faces) * 36);
    b[18] = 0x34, b[19] = 0x12;     // the second colour
    b[16 + 512] = 5, b[16 + 513] = 6, b[16 + 512 + 129] = 7;
    for (int worn = 0; worn < 2; ++worn)
        for (int i = 0; i < corners; ++i) b += std::string{char(i), 0, char(worn), 0, char(i), 0, 0, 0};
    for (int worn = 0; worn < 2; ++worn)
        for (int i = 0; i < faces; ++i) {
            std::string f(36, 0);
            f[0] = 4, f[1] = 1, f[2] = 9, f[3] = 9, f[19] = 0x2C, f[16] = char(100 - worn);
            f[20] = 3, f[21] = 4, f[26] = char(0x80);
            b += f;
        }
    const fs::path dir = fs::temp_directory_path() / "nativetm-imports-test" / name;
    fs::create_directories(dir);
    std::ofstream(dir / "body.bin", std::ios::binary) << b;
    return dir.string();
}

}  // namespace

TEST(a_body_goes_over_a_car_of_the_level) {
    mem_reset();
    imports_clear();
    gpu_init(nullptr);
    const std::string dir = body_file("one", 5, 3);
    std::ofstream(dir + "/numbers.txt") << "armor = 120\nspecial = 90\n";
    char err[1200] = "";
    CHECK(imports_add(("c2=" + dir).c_str(), err, sizeof(err)) == 0);
    static const RecompStat stats[] = {{"axel.armor", 0, 0, 100, nullptr, 0}};
    imports_use_stats(stats, 1);
    Level l;
    const auto set_up = [&](uint32_t from, uint32_t driver, uint32_t car) {
        CPUContext c{};
        c.ra = from, c.a0 = driver + 524, c.s1 = driver, c.a1 = car;
        rt_import_body(&c, kBodyPlayer, kBodyComputer, kLevel, kFirstComputer, kComputerSize);
        return rt_stat(0, 100);
    };
    const uint32_t before = mem_read32(l.bodies[0] + 4);
    // The computer's first car, a boss, a menu and a car the level hasn't got.
    CHECK_EQ(set_up(kBodyComputer, kFirstComputer, 20), 100u);
    CHECK_EQ(set_up(kBodyComputer, kFirstComputer + 8 * kComputerSize + 16, 20), 100u);
    CHECK_EQ(set_up(1, kFirstComputer + kComputerSize, 20), 100u);
    CHECK_EQ(set_up(kBodyComputer, kFirstComputer + kComputerSize, 30), 120u);
    CHECK_EQ(mem_read32(l.bodies[0] + 4), before);

    CHECK_EQ(set_up(kBodyComputer, kFirstComputer + kComputerSize, 20), 120u);
    for (int i = 0; i < 3; ++i) {
        const uint32_t corners = mem_read32(l.bodies[i] + 4), faces = mem_read32(l.bodies[i] + 12);
        CHECK(corners >= 0x80800000u && faces >= 0x80800000u);
        CHECK_EQ(mem_read32(l.bodies[i] + 16), 3u);
        CHECK_EQ(int(int16_t(mem_read16(corners + 8 + 4))), 1 - 16);  // on the old one's ground
        CHECK_EQ(int(mem_read16(corners + 2)), i ? 1 : 0);
        CHECK_EQ(int(mem_read8(faces + 16)), i ? 99 : 100);
        // Its picture is where the car's was.
        CHECK_EQ(int(mem_read8(faces + 20)), 3);
        CHECK_EQ(int(mem_read8(faces + 21)), 4 + 128);
        CHECK_EQ(int(mem_read16(faces + 22)), 0xC370);
        CHECK_EQ(int(mem_read16(faces + 26)), 0x93);
        CHECK(mem_read32(l.far_bodies[i] + 4) == corners && mem_read32(l.far_bodies[i] + 12) == faces);
        CHECK(mem_read32(l.panels[i] + 16) == 1u && mem_read32(l.treads[i] + 16) == 1u);
        CHECK_EQ(mem_read32(l.lights[i] + 16), 2u);
    }
    const uint16_t* vram = gpu_vram();
    CHECK_EQ(int(vram[(0xC370 >> 6 & 511) * 1024 + (0xC370 & 63) * 16 + 1]), 0x1234);
    CHECK_EQ(int(vram[(256 + 128) * 1024 + 192]), 0x0605);
    CHECK_EQ(int(vram[(256 + 129) * 1024 + 192]), 0x0701);
    // Set up again, as after a lost life, it stays as it is.
    const uint32_t corners = mem_read32(l.bodies[0] + 4), z = mem_read16(corners + 12);
    CHECK_EQ(set_up(kBodyComputer, kFirstComputer + kComputerSize, 20), 120u);
    CHECK(mem_read32(l.bodies[0] + 4) == corners && mem_read16(corners + 12) == z);
    CHECK_EQ(rt_import_special(kFirstComputer + kComputerSize, 20), 90u);
    CHECK_EQ(rt_import_special(kFirstComputer, 20), 20u);

    // The boss is a car of its own, which only another boss's takes the place of.
    std::ofstream(dir + "/numbers.txt") << "replaces = MINION\n";
    CHECK(imports_add(("b1=" + dir).c_str(), err, sizeof(err)) == 0);
    Level boss(130);
    const uint32_t own = mem_read32(boss.bodies[0] + 4);
    CHECK_EQ(set_up(kBodyComputer, kFirstComputer + 7 * kComputerSize, 0xFFFFFFFFu), 100u);
    CHECK_EQ(mem_read32(boss.bodies[0] + 4), own);
    CHECK_EQ(set_up(kBodyComputer, kFirstComputer + 8 * kComputerSize + 16, 0xFFFFFFFFu), 100u);
    CHECK(mem_read32(boss.bodies[0] + 4) >= 0x80800000u);

    // A file that is cut short or lies about its size changes nothing.
    for (const char* bad : {"NTM1", "NTM1\xFF\xFF\xFF\x7F\xFF\xFF\xFF\x7F\xFF\xFF\xFF\x7F"}) {
        std::ofstream(dir + "/body.bin", std::ios::binary) << bad;
        Level again;
        const uint32_t was = mem_read32(again.bodies[0] + 4);
        set_up(kBodyComputer, kFirstComputer + kComputerSize, 20);
        CHECK_EQ(mem_read32(again.bodies[0] + 4), was);
    }
    imports_clear();
    mem_use_imports(0);
}

TEST(an_imported_car_has_its_own_engine) {
    mem_reset();
    imports_clear();
    const std::string two = made("engine", "MODEL", "PAINT!");
    std::ofstream(two + "/numbers.txt") << "armor = 70\n";
    {
        // Its engine: silence, where the game's own sound is loud.
        std::ofstream f(two + "/engine.bin", std::ios::binary);
        const auto w = [&](uint32_t v) {
            for (int i = 0; i < 4; ++i) f.put(char(v >> (8 * i)));
        };
        w(0x454D544E), w(0x10000), w(500), w(0), w(0), w(0), w(0);
        f << std::string(1000, '\0');
    }
    char err[1200] = "";
    CHECK(imports_add(("2=" + two).c_str(), err, sizeof(err)) == 0);
    constexpr uint32_t kRoster = 0x80060000u, kPlayers = 0x80060100u, kMenu = 0x80060200u, kSetup = 0x80060300u, kCarAt = 0x80100000u;
    mem_write32(kPlayers, 2);
    rt_import_list(kRoster, kPlayers, 14, kMenu, 2);
    CPUContext c{};
    rt_set_context(&c);
    for (uint32_t driver = 0; driver < 2; ++driver) {
        mem_write32(kSetup, 1), mem_write32(kSetup + 8, driver);
        c.a0 = kCarAt + driver * 0x1000, c.a1 = kSetup;
        rt_import_driver(&c);
    }
    const auto reg = [](uint32_t off, uint32_t v) { mem_write16(0x1F801C00u + off, uint16_t(v)); };
    reg(0x1AA, 0xC000), reg(0x180, 0x3FFF), reg(0x182, 0x3FFF);
    reg(0x1A6, 0x1000 / 8);
    for (int i = 0; i < 8; ++i) reg(0x1A8, i ? 0x7777 : 0x0700);  // one loud block, over and over
    reg(0x1AA, 0xC010), reg(0x1AA, 0xC000);
    const auto loudest = [&](uint32_t car) {
        rt_import_engine(car);
        reg(0x0, 0x3FFF), reg(0x2, 0x3FFF), reg(0x4, 0x1000), reg(0x6, 0x1000 / 8), reg(0x8, 0x000F), reg(0xA, 0);
        rt_import_engine(0);
        reg(0x188, 1);
        int16_t buf[4096 * 2];
        while (rt_audio_read(buf, 4096) > 0) {}
        for (const uint64_t end = rt_cycles() + 768 * 2000; rt_cycles() < end;) rt_safe_point();
        int most = 0;
        for (size_t n; (n = rt_audio_read(buf, 4096)) > 0;)
            for (size_t i = 0; i < n * 2; ++i) most = std::max(most, std::abs(int(buf[i])));
        return most;
    };
    CHECK(loudest(kCarAt) > 1000);           // player 1's is the game's own
    CHECK(loudest(kCarAt + 0x1000) == 0);    // player 2's isn't
    CHECK(loudest(kCarAt + 0x5000) > 1000);  // some other car
    CHECK(loudest(0) > 1000);                // some other sound
    imports_clear();
    CHECK(loudest(kCarAt + 0x1000) > 1000);
    mem_use_imports(0);
}

TEST(bosses_get_vehicles_of_their_own) {
    mem_reset();
    imports_clear();
    const std::string normal = made("two", "MODEL", "PAINT!"), boss = made("boss", "BIG", "RED");
    fs::rename(boss + "/RK.DMD", boss + "/BB.DMD"), fs::rename(boss + "/RK.TMS", boss + "/BB.TMS");
    std::ofstream(boss + "/numbers.txt") << "replaces = BB.DMD\nreplaces = BB.TMS\n";
    std::ofstream(normal + "/numbers.txt") << "armor = 120\n";
    char err[1200] = "";
    CHECK(imports_add(("c1=" + normal).c_str(), err, sizeof(err)) == 0);
    CHECK(imports_add(("b1=" + boss).c_str(), err, sizeof(err)) == 0);
    CHECK(imports_add("bosses=13,14", err, sizeof(err)) == 0);
    CHECK(imports_add(("b9=" + boss).c_str(), err, sizeof(err)) != 0);
    CPUContext c{};
    CHECK(call(c, kComputerModels, 0) == 1 && mem_read8(c.s0) == 'M');
    CHECK(call(c, kComputerModels, 0, "BB") == 1 && mem_read8(c.s0) == 'B');
    CHECK(call(c, kComputerModels, 3, "BB") == 1 && mem_read8(c.s0) == 'B');  // also where no import drives
    CHECK(call(c, kComputerTextures, 3, "BB") == 1 && mem_read8(0x80020000u) == 'R');
    CHECK(call(c, kModels, 0, "BB") == 0);  // a player who drives the boss's car
    CHECK(call(c, kComputerModels, 3) == 0);
    // A boss keeps its own numbers, whoever else the first car is given to.
    static const RecompStat stats[] = {{"axel.armor", 0, 0, 100, nullptr, 0}};
    imports_use_stats(stats, 1);
    const auto armor = [&](uint8_t kind) {
        mem_write8(0x80050005u, 1), mem_write8(0x8005000Au, kind);
        c.ra = 2, c.s0 = 0x80040000u;
        c.a1 = kind == 12 ? 0x10u : kind == 13 ? 0xE0u : kind == 14 ? 0xF0u : (uint32_t(kind) + 2) << 4;  // as the game does
        rt_import_setup(&c, 1, 2, 0x80050000u);
        return rt_stat(0, 100);
    };
    CHECK(armor(4) == 120 && armor(14) == 100 && armor(13) == 100 && armor(12) == 120);
    imports_clear();
    CHECK(call(c, kComputerModels, 3, "BB") == 0);
    mem_use_imports(0);
}

TEST(a_boss_in_a_list_of_kinds_or_names_is_left_alone) {
    mem_reset();
    imports_clear();
    mem_use_imports(1);
    const std::string normal = made("two", "MODEL", "PAINT!"), boss = made("boss", "BIG", "RED");
    std::ofstream(normal + "/numbers.txt") << "driver = Axel  \nfile = 7\nspecial = 3\n";
    std::ofstream(boss + "/numbers.txt") << "replaces = 7.CAR\nreplaces = THUMP.MR\n";
    for (const char* name : {"7.CAR", "THUMP.MR"}) std::ofstream(boss + "/" + name, std::ios::binary) << std::string(40, 'B');
    std::ofstream(normal + "/car.bin", std::ios::binary) << std::string(50, 'a');
    char err[1200] = "";
    CHECK(imports_add(("c1=" + normal).c_str(), err, sizeof(err)) == 0);
    CHECK(imports_add(("b2=" + boss).c_str(), err, sizeof(err)) == 0);
    CHECK(imports_add("bosses=7,14", err, sizeof(err)) == 0);
    constexpr uint32_t kRoster = 0x80050000u, kPlayers = 0x80050100u, kMenu = 0x80050104u, kTable = 0x80050200u, kCount = 0x80050300u;
    mem_write32(kRoster, 4), mem_write32(kRoster + 4, 7), mem_write32(kPlayers, 1), mem_write32(kMenu, 0);
    rt_import_list(kRoster, kPlayers, 14, kMenu, 2);
    CHECK_EQ(rt_import_listed(kRoster + 4), 7u);
    mem_write32(kTable, 7), mem_write32(kCount, 0);
    CPUContext c{};
    c.a0 = 0x80060000u;
    rt_import_loaded(&c, kTable, kCount);
    CHECK(c.a0 != 0x80060000u && mem_read8(c.a0) == 'B');
    // A player who picked that car themselves gets the game's own.
    mem_write32(kRoster, 7);
    rt_import_list(kRoster, kPlayers, 14, kMenu, 2);
    c.a0 = 0x80060000u;
    rt_import_loaded(&c, kTable, kCount);
    CHECK(c.a0 == 0x80060000u);
    mem_write32(kRoster + 4, 5);
    CHECK(rt_import_listed(kRoster + 4) != 5u);

    // By name, and by file.
    IsoBuilder iso;
    iso.add("GAME.EXE", std::vector<uint8_t>(100, 1));
    const std::string image = (fs::temp_directory_path() / "nativetm-imports-test" / "disc.bin").string();
    const std::vector<uint8_t> bytes = iso.build_raw_mode2();
    std::ofstream(image, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    PsxDisc* disc = psx_disc_open(image.c_str(), err, sizeof(err));
    CHECK(disc != nullptr);
    if (!disc) return;
    imports_use_disc(disc);
    CHECK(imports_add("bosses=Super Thumper|Minion", err, sizeof(err)) == 0);
    const auto put = [](uint32_t at, const std::string& t) {
        for (size_t i = 0; i <= t.size(); ++i) mem_write8(at + uint32_t(i), uint8_t(t.c_str()[i]));
    };
    const auto kept = [&](const std::string& name) {
        put(0x80061000u, "Axel"), put(0x80061040u, name);
        mem_write32(kRoster, 0x80061000u), mem_write32(kRoster + 4, 0x80061040u), mem_write32(kCount, 2);
        rt_import_cars(kRoster, kPlayers, kCount);
        return mem_read32(kRoster + 4) == 0x80061040u;
    };
    put(0x80070000u, "\\DATA\\THUMP.MR;1");
    put(0x80061000u, "Minion"), mem_write32(kRoster, 0x80061000u), mem_write32(kCount, 1);
    rt_import_cars(kRoster, kPlayers, kCount);
    CHECK(rt_import_find(&c, 0x80070000u, 0x80070100u) == 0);
    CHECK(kept("Super Thumper") && kept("Minion") && !kept("Thumper") && !kept("Orbital"));
    put(0x80070000u, "\\DATA\\THUMP.MR;1");
    CHECK(rt_import_find(&c, 0x80070000u, 0x80070100u) == 1 && mem_read32(0x80070104u) == 40);
    put(0x80070000u, "\\DATA\\THUM.MR;1");
    CHECK(rt_import_find(&c, 0x80070000u, 0x80070100u) == 0);
    psx_disc_close(disc);
    imports_clear();
    mem_use_imports(0);
}

int main() { return run_all_tests(); }
