#include <filesystem>
#include <fstream>

#include "../testing.h"
#include "config.h"

namespace fs = std::filesystem;

namespace {
fs::path write_config(const std::string& name, const std::string& body) {
    fs::path dir = fs::temp_directory_path() / ("nativetm_cfg_" + name);
    fs::remove_all(dir);
    fs::create_directories(dir / "games" / "x");
    fs::path p = dir / "games" / "x" / "config.toml";
    std::ofstream(p) << body;
    return p;
}
}  // namespace

TEST(parses_sections_strings_and_hex_lists) {
    auto p = write_config("full",
        "# NativeTM game config\n"
        "[game]\n"
        "name = \"Test Game\"   # trailing comment\n"
        "extracted_dir = \"../../extracted/x\"\n"
        "executable = \"MAIN.EXE\"\n"
        "\n"
        "[output]\n"
        "dir = \"../../generated/x\"\n"
        "\n"
        "[functions]\n"
        "entries = [0x80010000, 0x80020010,\n"
        "           2148007936]\n"
        "skip = []\n");
    RecompConfig c;
    std::string err;
    CHECK(load_config(p.string(), c, err));
    CHECK_EQ(c.name, std::string("Test Game"));
    fs::path root = p.parent_path().parent_path().parent_path();
    CHECK(fs::path(c.extracted_dir).lexically_normal() == (root / "extracted" / "x").lexically_normal());
    CHECK(fs::path(c.exe_path).lexically_normal() == (root / "extracted" / "x" / "MAIN.EXE").lexically_normal());
    CHECK(fs::path(c.output_dir).lexically_normal() == (root / "generated" / "x").lexically_normal());
    CHECK_EQ(c.entries.size(), size_t(3));
    if (c.entries.size() == 3) {
        CHECK_EQ(c.entries[0], 0x80010000u);
        CHECK_EQ(c.entries[1], 0x80020010u);
        CHECK_EQ(c.entries[2], 0x80080000u);
    }
    CHECK(c.skip.empty());
}

TEST(finds_executable_through_system_cnf) {
    auto p = write_config("cnf", "[game]\nextracted_dir = \"disc\"\n[output]\ndir = \"out\"\n");
    fs::path disc = p.parent_path() / "disc";
    fs::create_directories(disc);
    std::ofstream(disc / "SYSTEM.CNF") << "BOOT = cdrom:\\ABC_123.45;1\r\n";
    RecompConfig c;
    std::string err;
    CHECK(load_config(p.string(), c, err));
    CHECK(c.exe_path.empty());
    CHECK(resolve_exe_path(c, err));
    CHECK(fs::path(c.exe_path).lexically_normal() == (disc / "ABC_123.45").lexically_normal());
}

TEST(reports_missing_system_cnf) {
    auto p = write_config("nocnf", "[game]\nextracted_dir = \"nowhere\"\n[output]\ndir = \"out\"\n");
    RecompConfig c;
    std::string err;
    CHECK(load_config(p.string(), c, err));
    CHECK(!resolve_exe_path(c, err));
    CHECK(err.find("extract") != std::string::npos);
}

TEST(rejects_unknown_keys_and_bad_values) {
    RecompConfig c;
    std::string err;
    CHECK(!load_config(write_config("typo", "[game]\nextracted_dri = \"x\"\n").string(), c, err));
    CHECK(err.find("extracted_dri") != std::string::npos);
    CHECK(!load_config(write_config("badnum", "[functions]\nentries = [0xZZ]\n").string(), c, err));
    CHECK(!load_config(write_config("noeq", "[game]\nname\n").string(), c, err));
}

TEST(missing_file_is_an_error) {
    RecompConfig c;
    std::string err;
    CHECK(!load_config("/nonexistent/config.toml", c, err));
    CHECK(!err.empty());
}

TEST(parses_code_patches) {
    auto p = write_config("patches",
        "[patches]\n"
        "# address, replacement word\n"
        "code = [0x800FFA58, 0x24030000]\n");
    RecompConfig c;
    std::string err;
    CHECK(load_config(p.string(), c, err));
    CHECK_EQ(c.code_patches.size(), size_t(2));
    CHECK_EQ(c.code_patches[0], 0x800FFA58u);
    CHECK_EQ(c.code_patches[1], 0x24030000u);
}

TEST(parses_a_stat_kept_in_several_places) {
    auto p = write_config("statplaces",
        "[stats]\n"
        "van.armor = \"s32 0x100 DATA/VANA.MR, s32 0x104 DATA/VANB.MR\"\n"
        "van.speed = \"s32 0x80012000\"\n");
    RecompConfig c;
    std::string err;
    CHECK(load_config(p.string(), c, err));
    CHECK_EQ(c.stats.size(), size_t(3));
    CHECK_EQ(c.stats[0].name, std::string("van.armor"));
    CHECK_EQ(c.stats[1].name, std::string("van.armor"));
    CHECK_EQ(c.stats[1].file, std::string("DATA/VANB.MR"));
    CHECK_EQ(c.stats[1].addr, 0x104u);
    CHECK_EQ(c.stats[2].name, std::string("van.speed"));
}

TEST(parses_stats) {
    auto p = write_config("stats",
        "[stats]\n"
        "truck.armor = \"set 0x80010020\"   # where the game sets it\n"
        "weapons.missile = \"s32 0x80012000\"\n");
    RecompConfig c;
    std::string err;
    CHECK(load_config(p.string(), c, err));
    CHECK_EQ(c.stats.size(), size_t(2));
    CHECK_EQ(c.stats[0].name, std::string("truck.armor"));
    CHECK_EQ(c.stats[0].bytes, 0u);  // an instruction that sets it
    CHECK_EQ(c.stats[0].addr, 0x80010020u);
    CHECK_EQ(c.stats[1].name, std::string("weapons.missile"));
    CHECK_EQ(c.stats[1].bytes, 4u | uint32_t(RECOMP_COND_SIGNED));
    CHECK_EQ(c.stats[1].addr, 0x80012000u);
    CHECK(!load_config(write_config("st1", "[stats]\narmor = \"set 0x80010020\"\n").string(), c, err));       // no group
    CHECK(!load_config(write_config("st2", "[stats]\na.b = \"set 0x80010022\"\n").string(), c, err));         // not aligned
    CHECK(!load_config(write_config("st3", "[stats]\na.B-c = \"set 0x80010020\"\n").string(), c, err));       // bad name
    CHECK(!load_config(write_config("st4", "[stats]\na.b = \"set 0x80010020\"\na.b = \"set 0x80010024\"\n").string(), c, err));
}

TEST(parses_the_runtime_cpu_speed) {
    auto p = write_config("speed", "[runtime]\ncpu_speed = 8\n");
    RecompConfig c;
    std::string err;
    CHECK(load_config(p.string(), c, err));
    CHECK_EQ(c.cpu_speed, 8);
    RecompConfig d;
    CHECK(load_config(write_config("nospeed", "[game]\nname = \"x\"\n").string(), d, err));
    CHECK_EQ(d.cpu_speed, 0);  // not set: the runtime's own default
    CHECK(!load_config(write_config("fast", "[runtime]\ncpu_speed = 9\n").string(), d, err));
    CHECK(!load_config(write_config("slow", "[runtime]\ncpu_speed = 0\n").string(), d, err));
}

TEST(result_conditions_take_signed_sizes_and_comparisons) {
    auto p = write_config("result_cmp",
        "[result]\n"
        "over = \"u8 0x801F0010 != 3\"\n"
        "winner_1 = \"s16 0x801F0020 < 0\"\n"
        "winner_2 = \"s32 0x801F0024 >= -2\"\n");
    RecompConfig c;
    std::string err;
    CHECK(load_config(p.string(), c, err));
    CHECK_EQ(c.result.over_bytes, 1u | (uint32_t(RECOMP_COND_NE) << RECOMP_COND_OP_SHIFT));
    CHECK_EQ(c.result.over_value, 3u);
    CHECK_EQ(c.result.p1_bytes, 2u | RECOMP_COND_SIGNED | (uint32_t(RECOMP_COND_LT) << RECOMP_COND_OP_SHIFT));
    CHECK_EQ(c.result.p1_value, 0u);
    CHECK_EQ(c.result.p2_bytes, 4u | RECOMP_COND_SIGNED | (uint32_t(RECOMP_COND_GE) << RECOMP_COND_OP_SHIFT));
    CHECK_EQ(c.result.p2_value, uint32_t(-2));
    // A comparison needs a value, and an unsigned size takes no minus sign.
    CHECK(!load_config(write_config("result_bad1", "[result]\nover = \"u8 0x801F0010 <\"\nwinner = \"u8 0x801F0011\"\n").string(), c, err));
    CHECK(!load_config(write_config("result_bad2", "[result]\nover = \"u8 0x801F0010 == -1\"\nwinner = \"u8 0x801F0011\"\n").string(), c, err));
    CHECK(!load_config(write_config("result_bad3", "[result]\nover = \"u8 0x801F0010 =< 1\"\nwinner = \"u8 0x801F0011\"\n").string(), c, err));
}

TEST(parses_the_result_reader) {
    auto p = write_config("result",
        "[result]\n"
        "over = \"u16 0x801F0010 == 3\"   # the match has ended\n"
        "winner = \"u32 0x801F0020\"\n");
    RecompConfig c;
    std::string err;
    CHECK(load_config(p.string(), c, err));
    CHECK_EQ(c.result.over_bytes, 2u);
    CHECK_EQ(c.result.over_addr, 0x801F0010u);
    CHECK_EQ(c.result.over_value, 3u);
    CHECK_EQ(c.result.winner_bytes, 4u);
    CHECK_EQ(c.result.winner_addr, 0x801F0020u);
    RecompConfig d;
    CHECK(load_config(write_config("noresult", "[game]\nname = \"x\"\n").string(), d, err));
    CHECK_EQ(d.result.over_bytes, 0u);  // no reader
    CHECK(!load_config(write_config("badw", "[result]\nover = \"u24 0x801F0000 == 1\"\n").string(), d, err));
    CHECK(!load_config(write_config("badeq", "[result]\nover = \"u8 0x801F0000\"\n").string(), d, err));
    CHECK(!load_config(write_config("badaddr", "[result]\nwinner = \"u8 0x00000010\"\n").string(), d, err));
    // One condition per controller instead of a winner value.
    RecompConfig e;
    CHECK(load_config(write_config("perplayer",
        "[result]\n"
        "over = \"u8 0x8017BA58 == 6\"\n"
        "winner_1 = \"u8 0x8019CB70 == 1\"\n"
        "winner_2 = \"u16 0x8019CB30 == 2\"\n").string(), e, err));
    CHECK_EQ(e.result.winner_bytes, 0u);
    CHECK_EQ(e.result.p1_bytes, 1u);
    CHECK_EQ(e.result.p1_addr, 0x8019CB70u);
    CHECK_EQ(e.result.p1_value, 1u);
    CHECK_EQ(e.result.p2_bytes, 2u);
    CHECK_EQ(e.result.p2_addr, 0x8019CB30u);
    CHECK_EQ(e.result.p2_value, 2u);
    CHECK(!load_config(write_config("onlyone", "[result]\nover = \"u8 0x801F0000 == 1\"\n"
                                    "winner_1 = \"u8 0x801F0010 == 1\"\n").string(), d, err));
    CHECK(!load_config(write_config("mixed", "[result]\nover = \"u8 0x801F0000 == 1\"\n"
                                    "winner = \"u8 0x801F0001\"\nwinner_1 = \"u8 0x801F0010 == 1\"\n"
                                    "winner_2 = \"u8 0x801F0020 == 1\"\n").string(), d, err));
    CHECK(!load_config(write_config("noeq", "[result]\nover = \"u8 0x801F0000 == 1\"\n"
                                    "winner_1 = \"u8 0x801F0010\"\nwinner_2 = \"u8 0x801F0020 == 1\"\n").string(), d, err));
    // Both halves are needed.
    CHECK(!load_config(write_config("half", "[result]\nover = \"u8 0x801F0000 == 1\"\n").string(), d, err));
}

TEST(parses_where_vehicles_are_loaded) {
    RecompConfig c;
    std::string err;
    CHECK(load_config(write_config("imports",
        "[imports]\nload = 0x80010000\ntextures = 0x80010010\ncomputer_textures = 0x80010020\n"
        "models = 0x80010030\ncomputer_models = 0x80010040\nspecial = 0x80010050\nspecial_computer = 0x80010060\n").string(), c, err));
    CHECK_EQ(c.imports.special, 0x80010050u);
    CHECK_EQ(c.imports.special_computer, 0x80010060u);
    CHECK_EQ(c.imports.load, 0x80010000u);
    CHECK_EQ(c.imports.textures, 0x80010010u);
    CHECK_EQ(c.imports.computer_textures, 0x80010020u);
    CHECK_EQ(c.imports.models, 0x80010030u);
    CHECK_EQ(c.imports.computer_models, 0x80010040u);
}

TEST(parses_the_online_view) {
    RecompConfig c;
    std::string err;
    CHECK(load_config(write_config("online",
        "[online]\n"
        "split = \"top-bottom\"\n"
        "split_when = \"u8 0x8017BA58 == 17\"   # in the arena\n").string(), c, err));
    CHECK_EQ(c.online.split, 1u);
    CHECK_EQ(c.online.when_bytes, 1u);
    CHECK_EQ(c.online.when_addr, 0x8017BA58u);
    CHECK_EQ(c.online.when_value, 17u);
    RecompConfig d;
    CHECK(load_config(write_config("onlinelr", "[online]\nsplit = \"left-right\"\n"
                                   "split_when = \"u16 0x801F0000 == 2\"\n").string(), d, err));
    CHECK_EQ(d.online.split, 2u);
    RecompConfig e;
    CHECK(load_config(write_config("noonline", "[game]\nname = \"x\"\n").string(), e, err));
    CHECK_EQ(e.online.split, 0u);
    CHECK(!load_config(write_config("splitonly", "[online]\nsplit = \"top-bottom\"\n").string(), e, err));
    CHECK(!load_config(write_config("whenonly", "[online]\nsplit_when = \"u8 0x801F0000 == 1\"\n").string(), e, err));
    CHECK(!load_config(write_config("diag", "[online]\nsplit = \"diagonal\"\n"
                                    "split_when = \"u8 0x801F0000 == 1\"\n").string(), e, err));
}

TEST(parses_the_other_split_and_the_ranked_menu) {
    RecompConfig c;
    std::string err;
    CHECK(load_config(write_config("ranked",
        "[online]\nsplit = \"top-bottom\"\nsplit_when = \"u8 0x80100000 == 3\"\n"
        "split_other_when = \"u8 0x80100004 == 1\"\n"
        "[ranked]\nlevels = \"Dockyard, Old Town\"\nmenu = \"cross, right xlevel\"\n").string(), c, err));
    CHECK_EQ(c.online.other_addr, 0x80100004u);
    CHECK_EQ(c.ranked.levels.size(), size_t(2));
    CHECK(c.ranked.levels[1] == "Old Town" && c.ranked.menu == "cross, right xlevel");
    CHECK(!load_config(write_config("nomenu", "[ranked]\nlevels = \"A\"\n").string(), c, err));
    CHECK(!load_config(write_config("nolevels", "[ranked]\nmenu = \"cross\"\n").string(), c, err));
    CHECK(!load_config(write_config("gap", "[ranked]\nmenu = \"cross\"\nlevels = \"A,,B\"\n").string(), c, err));
    CHECK(!load_config(write_config("otheronly", "[online]\nsplit_other_when = \"u8 0x80100000 == 3\"\n").string(), c, err));
}

TEST(parses_halved_ground) {
    RecompConfig c;
    std::string err;
    CHECK(load_config(write_config("halved", "[halved]\nat = 0x80010000\ncorners = 0x80010010\nmiddles = 0x80010020\n").string(), c, err));
    CHECK(c.imports.halved.at == 0x80010000u && c.imports.halved.corners == 0x80010010u && c.imports.halved.middles == 0x80010020u);
    forget_addresses(c);
    CHECK(c.imports.halved.at == 0u);
}

TEST(parses_the_game_logic_file) {
    RecompConfig c;
    std::string err;
    const fs::path cfg = write_config("logic", "[logic]\nsource = \"logic.c\"\n");
    CHECK(load_config(cfg.string(), c, err));
    CHECK(fs::path(c.logic_source) == (cfg.parent_path() / "logic.c").lexically_normal());
}

TEST(parses_modules_and_named_cars) {
    RecompConfig c;
    std::string err;
    CHECK(load_config(write_config("modules",
        "[modules]\nfiles = \"DATA/*.MR\"\nplaced = 0x80010000\nlink = 0x80010010\nwaiting = 0x80050000\n"
        "waiting_count = 0x80050004\nnames = \"DATA/MAIN.MR:os\"\n"
        "[imports]\ncars = 0x80010020\ncar_names = 0x80050010\nplayers = 0x80050020\ncar_count = 0x80050030\nfind = 0x80010030\n").string(), c, err));
    CHECK(c.modules.files == "DATA/*.MR" && c.modules.names == "DATA/MAIN.MR:os");
    CHECK(c.modules.placed == 0x80010000u && c.modules.link == 0x80010010u);
    CHECK(c.modules.waiting == 0x80050000u && c.modules.waiting_count == 0x80050004u);
    CHECK(c.imports.cars == 0x80010020u && c.imports.car_names == 0x80050010u && c.imports.players == 0x80050020u);
    CHECK(c.imports.car_count == 0x80050030u && c.imports.find == 0x80010030u);
    CHECK(load_config(write_config("matches",
        "[imports]\nmatch = 0x80010040\nfirst_player = 0x80050040\ncomputers = 0x80050050\ncomputer_count = 0x80050060\nfirst_boss = 16\n"
        "numbers = 0x80010050\nfirst_car = 0x80060000\ncar_size = 0x2000\nfind = 0x80010030\nfind_name = 1\nunpacked = 1\ntake = 0x80010060\ntake_computer = 0x80010070\ncar_copy = 0x82\nengine = 0x80010074\nengine_from = 0x80010078\nengine_kinds = 3\n").string(), c, err));
    CHECK(c.imports.match == 0x80010040u && c.imports.first_player == 0x80050040u && c.imports.computers == 0x80050050u);
    CHECK(c.imports.first_boss == 16u && c.imports.computer_count == 0x80050060u && c.imports.numbers == 0x80010050u && c.imports.first_car == 0x80060000u);
    CHECK(c.imports.car_size == 0x2000u && c.imports.find_name == 1u && c.imports.unpacked == 1u);
    CHECK(c.imports.take == 0x80010060u && c.imports.take_computer == 0x80010070u && c.imports.car_copy == 0x82u);
    CHECK(c.imports.engine == 0x80010074u && c.imports.engine_from == 0x80010078u && c.imports.engine_kinds == 3u);
    CHECK(load_config(write_config("bodies",
        "[imports]\nbody = 0x80010080\nbody_player = 0x80010090\nbody_computer = 0x800100A0\nlevel = 0x80018000\ncomputers = 0x80050050\ncomputer_size = 0x560\n").string(), c, err));
    CHECK(c.imports.body == 0x80010080u && c.imports.body_player == 0x80010090u && c.imports.body_computer == 0x800100A0u);
    CHECK(c.imports.level == 0x80018000u && c.imports.computer_size == 0x560u);
    CHECK(load_config(write_config("show",
        "[show]\nmodule = \"menu\"\ncar = 0x80010090\nfrom = [0x80010094, 0x80010098]\nkind = 0x232D\nonly = 0x80050010\nwhen = 0x80050020\nwhen_value = 2\n"
        "packets = \"a2\"\nlist = \"a1\"\nplayer = 0x80050030\nsecond = 3\nsize = 300\nup = -60\nz_up = 1\nname_at = 0x8001009C\nname_in = \"a1\"\n"
        "flat_page = 0x1A\nflat_corner = 0x0020001D\nflat_name_page = 0x14\nflat_name_corner = 0x00410096\n").string(), c, err));
    const ShownCar& show = c.imports.show;
    CHECK(show.module == "menu" && show.car == 0x80010090u && show.from.size() == 2 && show.kind == 0x232Du && show.only == 0x80050010u);
    CHECK(show.when == 0x80050020u && show.when_value == 2u && show.packets == "a2" && show.list == "a1" && show.player == 0x80050030u && show.second == 3u);
    CHECK(show.size == 300 && show.up == -60 && show.z_up == 1u && show.name_at == 0x8001009Cu && show.name_in == "a1");
    CHECK(show.flat_page == 0x1Au && show.flat_corner == 0x0020001Du && show.flat_name_page == 0x14u && show.flat_name_corner == 0x00410096u);
    CHECK_EQ(packets_place("a0+8"), std::string("ctx->a0 + 8u"));
    CHECK_EQ(packets_place("a3"), std::string("ctx->a3"));
    CHECK_EQ(packets_place("0x80050000"), std::string("0x80050000u"));
    for (const char* wrong : {"", "s0", "a4", "a0-8", "a0+", "12"}) CHECK(packets_place(wrong).empty());
    CHECK(!load_config(write_config("showwrong", "[show]\npackets = \"s0\"\n").string(), c, err));
    CHECK(!load_config(write_config("shownowhere", "[show]\nname_in = \"sp\"\n").string(), c, err));
    CHECK(!load_config(write_config("nostar", "[modules]\nfiles = \"DATA\"\n").string(), c, err));
    CHECK(!load_config(write_config("nogroup", "[modules]\nnames = \"DATA/MAIN.MR\"\n").string(), c, err));
}

TEST(parses_code_files) {
    RecompConfig c;
    std::string err;
    CHECK(load_config(write_config("overlays", "[overlays]\nfiles = [\"0x80165F68 BIN/MENU.BIN\",\n  \"0x801A2CA8 BIN/ONE.BIN\"]\n").string(), c, err));
    CHECK(c.overlays.size() == 2 && c.overlays[0].at == 0x80165F68u && c.overlays[1].at == 0x801A2CA8u);
    CHECK(c.overlays.size() == 2 && c.overlays[0].file == "BIN/MENU.BIN" && c.overlays[1].file == "BIN/ONE.BIN");
    for (const char* wrong : {"[\"BIN/MENU.BIN\"]", "[\"0x80165F69 BIN/MENU.BIN\"]", "[\"0x80165F68\"]", "\"0x80165F68 A\""})
        CHECK(!load_config(write_config("overlayswrong", std::string("[overlays]\nfiles = ") + wrong + "\n").string(), c, err));
}

TEST(another_release_keeps_nothing_that_is_an_address) {
    const std::string hash(64, 'a');
    auto p = write_config("release", "[game]\nname = \"G\"\nprogram = \"" + hash + "\"\n[functions]\nentries = [0x80010000]\n[patches]\ncode = [0x80010000, 0]\n");
    RecompConfig c;
    std::string err;
    CHECK(load_config(p.string(), c, err));
    CHECK_EQ(c.program, hash);
    forget_addresses(c);
    CHECK_EQ(c.name, std::string("G"));
    CHECK(c.entries.empty());
    CHECK(c.code_patches.empty());
    CHECK(c.program.empty());
    CHECK(!load_config(write_config("shorthash", "[game]\nprogram = \"abc\"\n").string(), c, err));
}

int main() { return run_all_tests(); }
