// Stats mods: a text file that changes vehicles and weapons.
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "../recomp/iso_builder.h"
#include "../testing.h"
#include "disc_c.h"
#include "psx_runtime.h"
#include "stats.h"

namespace fs = std::filesystem;
extern "C" RecompFunc recomp_lookup(uint32_t) { return nullptr; }
extern "C" const uint32_t recomp_entry_pc = 0x80010000;

namespace {
const RecompStat kStats[] = {{"truck.armor", 0, 0x80010008u, 115, nullptr, 0u},
                             {"truck.top_speed", 0, 0x8001000Cu, 90, nullptr, 0u},
                             {"weapons.missile", 4u, 0x80012000u, 12, nullptr, 0u},
                             {"weapons.mine", 2u, 0x80012004u, 15, nullptr, 0u}};
std::string g_log;
void log_line(const char* s) { g_log += std::string(s) + "\n"; }

fs::path file(const char* name) { return fs::temp_directory_path() / (std::string("nativetm_stats_") + name); }
int load(const std::string& text) {
    const fs::path p = file("in.toml");
    std::ofstream(p, std::ios::binary) << text;
    g_log.clear();
    return stats_load(kStats, 4, p.string().c_str(), log_line);
}
bool logged(const char* s) { return g_log.find(s) != std::string::npos; }
}  // namespace

TEST(only_the_stats_in_the_file_change) {
    mem_reset();
    mem_write32(0x80012000u, 12);
    mem_write32(0x80012004u, 0xAAAA000Fu);
    CHECK_EQ(load("# my truck\r\n[truck]\r\narmor = 200  # tough\r\n\n[weapons]\nmine=40\n"), 2);
    stats_apply_memory();
    CHECK_EQ(rt_stat(0, 115), 200u);
    CHECK_EQ(rt_stat(1, 90), 90u);
    CHECK_EQ(mem_read32(0x80012000u), 12u);
    CHECK_EQ(mem_read32(0x80012004u), 0xAAAA0028u);  // only its own two bytes
    CHECK(logged("truck.armor = 200 (was 115)"));
    CHECK(logged("weapons.mine = 40 (was 15)"));
}

TEST(mistakes_are_named_and_skipped) {
    CHECK_EQ(load("[truck]\narmour = 5\narmor = fast\ntop_speed = 1.5\ntop_speed = 3000000000\nwhat\n[weapons]\nmissile = 0\nmine = 70000\n"), 1);
    CHECK(logged("line 2: this game has no truck.armour"));
    CHECK(logged("line 3: truck.armor needs a whole number from -2147483648 to 2147483647"));
    CHECK(logged("line 4: truck.top_speed needs a whole number"));
    CHECK(logged("line 5: truck.top_speed needs a whole number"));
    CHECK(logged("line 6: expected name = number"));
    CHECK(logged("line 9: weapons.mine needs a whole number from -32768 to 65535"));
    CHECK_EQ(rt_stat(0, 115), 115u);  // nothing left over from an earlier file
}

// Some games keep a vehicle's numbers in its own file on the disc.
TEST(stats_in_a_disc_file_change_what_the_game_reads) {
    IsoBuilder b;
    b.add("SYSTEM.CNF", {'B'});
    std::vector<uint8_t> car(100, 0);
    car[8] = 0x2C, car[9] = 0x01;     // 300
    car[12] = 0xFE, car[13] = 0xFF;   // -2 as 16 bits
    b.add("CARS/A.CAR", car);
    const fs::path img = file("disc.bin");
    const auto raw = b.build_raw_mode2();
    std::ofstream(img, std::ios::binary).write(reinterpret_cast<const char*>(raw.data()), std::streamsize(raw.size()));
    char err[256] = {};
    PsxDisc* disc = psx_disc_open(img.string().c_str(), err, sizeof err);
    CHECK(disc != nullptr);
    const RecompStat stats[] = {{"a.armor", 4u, 8, 0, "CARS/A.CAR", 0u},
                                {"a.grip", 2u | RECOMP_COND_SIGNED, 12, 0, "CARS/A.CAR", 0u},
                                {"b.armor", 4u, 8, 0, "CARS/B.CAR", 0u}};
    g_log.clear();
    const RecompStat* own = stats_read_originals(stats, 3, disc, log_line);
    CHECK_EQ(own[0].original, 300);
    CHECK_EQ(own[1].original, -2);
    CHECK(logged("b.armor: this disc has no such number in CARS/B.CAR"));
    const fs::path in = file("disc.toml");
    std::ofstream(in, std::ios::binary) << "[a]\narmor = 900\n[b]\narmor = 1\n";
    mem_reset();
    stats_load(own, 3, in.string().c_str(), log_line);
    CHECK(logged("a.armor = 900 (was 300)"));
    stats_apply_memory();
    stats_apply_disc(disc);
    uint8_t got[8];
    CHECK_EQ(psx_disc_file_bytes(disc, "CARS/A.CAR", 6, got, 8, 0), 1);
    CHECK_EQ(int(got[2] | got[3] << 8), 900);
    CHECK_EQ(int(got[6]), 0xFE);
    psx_disc_close(disc);
}

// Some games load the code that sets the numbers from the disc.
TEST(stats_set_by_code_loaded_from_the_disc) {
    IsoBuilder b;
    b.add("SYSTEM.CNF", {'B'});
    std::vector<uint8_t> code(64, 0);
    auto word = [&](size_t at, uint32_t w) { for (int i = 0; i < 4; ++i) code[at + size_t(i)] = uint8_t(w >> (8 * i)); };
    word(8, 0x240202EEu);   // li v0, 750
    word(12, 0x2402FFE0u);  // li v0, -32
    word(16, 0x3402FFE0u);  // li v0, 65504
    word(20, 0x244202EEu);  // v0 += 750: not a number on its own
    b.add("BIN/GAME.BIN", code);
    const fs::path img = file("code.bin");
    const auto raw = b.build_raw_mode2();
    std::ofstream(img, std::ios::binary).write(reinterpret_cast<const char*>(raw.data()), std::streamsize(raw.size()));
    char err[256] = {};
    PsxDisc* disc = psx_disc_open(img.string().c_str(), err, sizeof err);
    CHECK(disc != nullptr);
    const RecompStat stats[] = {{"a.armor", 0u, 0x80160008u, 0, "BIN/GAME.BIN", 8u},
                                {"a.low", 0u, 0x8016000Cu, 0, "BIN/GAME.BIN", 12u},
                                {"a.high", 0u, 0x80160010u, 0, "BIN/GAME.BIN", 16u},
                                {"a.sum", 0u, 0x80160014u, 0, "BIN/GAME.BIN", 20u}};
    g_log.clear();
    const RecompStat* own = stats_read_originals(stats, 4, disc, log_line);
    CHECK_EQ(own[0].original, 750);
    CHECK_EQ(own[1].original, -32);
    CHECK_EQ(own[2].original, 65504);
    CHECK(logged("a.sum: this disc has no such number in BIN/GAME.BIN"));
    const fs::path in = file("code.toml");
    std::ofstream(in, std::ios::binary) << "[a]\narmor = 90000\nlow = 5\nsum = 1\n";
    CHECK_EQ(stats_load(own, 4, in.string().c_str(), log_line), 2);
    CHECK_EQ(rt_stat(0, 750), 90000u);
    CHECK_EQ(rt_stat(0, 12), 12u);  // other code, loaded at the same address
    CHECK_EQ(rt_stat(1, 0xFFFFFFE0u), 5u);
    CHECK_EQ(rt_stat(3, 750), 750u);
    stats_apply_memory();
    stats_apply_disc(disc);
    uint8_t got[4];
    CHECK_EQ(psx_disc_file_bytes(disc, "BIN/GAME.BIN", 8, got, 4, 0), 1);
    CHECK_EQ(int(got[0] | got[1] << 8), 750);  // the disc's code is left alone
    psx_disc_close(disc);
}

// One stat can be kept in several places, for a vehicle with several models.
TEST(a_stat_in_several_places_changes_in_all_of_them) {
    const RecompStat twice[] = {{"van.armor", 4u, 0x80012000u, 50, nullptr, 0u},
                                {"van.armor", 4u, 0x80012010u, 50, nullptr, 0u},
                                {"van.speed", 4u, 0x80012020u, 9, nullptr, 0u}};
    mem_reset();
    const fs::path in = file("twice.toml");
    std::ofstream(in, std::ios::binary) << "[van]\narmor = 80\n";
    g_log.clear();
    CHECK_EQ(stats_load(twice, 3, in.string().c_str(), log_line), 1);
    CHECK_EQ(g_log, std::string("van.armor = 80 (was 50)\n"));
    stats_apply_memory();
    CHECK_EQ(mem_read32(0x80012000u), 80u);
    CHECK_EQ(mem_read32(0x80012010u), 80u);
    CHECK_EQ(mem_read32(0x80012020u), 0u);
    const fs::path out = file("twice_new.toml");
    fs::remove(out);
    CHECK_EQ(stats_write_new(twice, 3, out.string().c_str()), 1);
    std::stringstream text;
    text << std::ifstream(out, std::ios::binary).rdbuf();
    const std::string t = text.str();
    CHECK(t.find("#armor = 50") != std::string::npos);
    CHECK(t.find("#armor = 50") == t.rfind("#armor = 50"));
}

TEST(a_new_file_lists_the_originals_and_changes_nothing) {
    const fs::path p = file("new/dir/stats.toml");
    fs::remove_all(file("new"));
    fs::create_directories(p.parent_path());
    CHECK(stats_write_new(kStats, 4, p.string().c_str()));
    std::stringstream ss;
    ss << std::ifstream(p).rdbuf();
    const std::string t = ss.str();
    CHECK(t.find("[truck]\n#armor = 115\n#top_speed = 90\n\n[weapons]\n#missile = 12\n#mine = 15\n") != std::string::npos);
    g_log.clear();
    CHECK_EQ(stats_load(kStats, 4, p.string().c_str(), log_line), 0);
    CHECK(g_log.empty());
    CHECK(!stats_write_new(kStats, 4, p.string().c_str()));  // never overwrites
}

TEST(any_number_the_game_can_hold_is_allowed) {
    CHECK_EQ(load("[truck]\narmor = 2147483647\ntop_speed = -90\n"), 2);
    CHECK_EQ(rt_stat(0, 115), 0x7FFFFFFFu);
    CHECK_EQ(rt_stat(1, 90), uint32_t(-90));
}

TEST(a_game_can_have_any_number_of_stats) {
    std::vector<std::string> names;
    for (int i = 0; i < 5000; ++i) names.push_back("cars.s" + std::to_string(i));
    std::vector<RecompStat> stats;
    for (const auto& n : names) stats.push_back({n.c_str(), 0u, 0x80012000u, 7, nullptr, 0u});
    const RecompStat* own = stats_read_originals(stats.data(), 5000, nullptr, log_line);
    const fs::path p = file("many.toml");
    std::ofstream(p, std::ios::binary) << "[cars]\ns4999 = 42\n";
    CHECK_EQ(stats_load(own, 5000, p.string().c_str(), log_line), 1);
    CHECK_EQ(rt_stat(4999, 7), 42u);
    CHECK_EQ(rt_stat(4998, 7), 7u);
    CHECK_EQ(rt_stat(5000, 7), 7u);
}

TEST(a_missing_file_is_reported) {
    g_log.clear();
    CHECK_EQ(stats_load(kStats, 4, file("nope.toml").string().c_str(), log_line), -1);
    CHECK(logged("cannot read"));
}

int main() { return run_all_tests(); }
