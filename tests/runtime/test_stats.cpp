// Stats mods: a text file that changes vehicles and weapons.
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "../testing.h"
#include "psx_runtime.h"
#include "stats.h"

namespace fs = std::filesystem;
extern "C" RecompFunc recomp_lookup(uint32_t) { return nullptr; }
extern "C" const uint32_t recomp_entry_pc = 0x80010000;

namespace {
const RecompStat kStats[] = {{"truck.armor", 0, 0x80010008u, 115},
                             {"truck.top_speed", 0, 0x8001000Cu, 90},
                             {"weapons.missile", 4u, 0x80012000u, 12},
                             {"weapons.mine", 2u, 0x80012004u, 15}};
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

TEST(a_missing_file_is_reported) {
    g_log.clear();
    CHECK_EQ(stats_load(kStats, 4, file("nope.toml").string().c_str(), log_line), -1);
    CHECK(logged("cannot read"));
}

int main() { return run_all_tests(); }
