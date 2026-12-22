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
    CHECK(c.s0 >= 0x80200000u);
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
    mem_use_extra(0);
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

int main() { return run_all_tests(); }
