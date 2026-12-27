// Per-game recompiler configuration (a small TOML subset).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "import_calls.h"
#include "../../src/runtime/recomp_cond.h"

// [result]: where the game keeps a match's result (see RecompResultReader in
// psx_runtime.h). All zero when the config has no [result] section.
struct ResultReader {
    uint32_t over_bytes = 0, over_addr = 0, over_value = 0;
    uint32_t winner_bytes = 0, winner_addr = 0;
    // winner_1 / winner_2: one condition per controller, for games with no
    // single winner value (used when winner_bytes is 0).
    uint32_t p1_bytes = 0, p1_addr = 0, p1_value = 0;
    uint32_t p2_bytes = 0, p2_addr = 0, p2_value = 0;
};

// Whether a reader is complete: over plus either winner or both winner_N.
// Empty readers are fine (no [result]); half-filled ones are errors.
bool result_reader_complete(const ResultReader& r);
bool result_reader_empty(const ResultReader& r);

// Sets one field by its [result] name: over, winner, winner_1 or winner_2.
void set_result_field(ResultReader& r, const std::string& name, uint32_t bytes, uint32_t addr, uint32_t v);

// Parses "u8|u16|u32|s8|s16|s32 0xADDRESS" (and, with want_value, " OP VALUE",
// OP one of == != < <= > >=; a negative VALUE needs a signed size).
bool parse_result_field(const std::string& text, bool want_value, uint32_t& bytes, uint32_t& addr, uint32_t& value);

// [online]: how the game splits the screen (see RecompOnlineView in
// psx_runtime.h). All zero when the config has no [online] section.
// [modules]: code the game links into memory itself.
struct ModuleFiles {
    std::string files;    // where on the disc, such as DATA/*.MR
    uint32_t placed = 0;  // the function that links one; a0 is where it is
    // The function that links a whole module file (a3), and where it keeps the
    // functions to start once all are linked: a pointer to the list, its length.
    uint32_t link = 0, waiting = 0, waiting_count = 0;
    std::string names;    // where the main program's functions are listed: FILE:GROUP
};

// [overlays]: files = ["0xADDRESS BIN/FILE.BIN", ...]: code the game reads
// from the disc into that place as it is.
struct CodeFile {
    uint32_t at = 0;
    std::string file;
};

struct OnlineView {
    uint32_t split = 0;  // 1 top-bottom, 2 left-right
    uint32_t when_bytes = 0, when_addr = 0, when_value = 0;
    uint32_t other_bytes = 0, other_addr = 0, other_value = 0;  // split_other_when
};
// "top-bottom" -> 1, "left-right" -> 2, else 0.
uint32_t parse_split(const std::string& s);

// [stats]: a number a stats mod can change (see RecompStat in psx_runtime.h):
// group.stat = "s32 0xOFFSET PATH" for one in a disc file,
// "set 0xADDRESS" for the instruction that stores it, or
// "s32 0xADDRESS" (any size) for one in the program's data. A file name after
// it means the number is on the disc: "s32 0xOFFSET CARS/A.CAR", or, set by
// code the game loads from there, "set 0xADDRESS 0xOFFSET BIN/GAME.BIN". Several places for
// one stat are separated by commas; each becomes a StatDef with that name.
struct StatDef {
    std::string name;
    uint32_t bytes = 0;  // 0: set by the instruction at addr
    uint32_t addr = 0;
    int32_t original = 0;  // filled in by resolve_stats(), or at launch for one in a file
    std::string file;      // the disc file it is in, addr bytes in; empty: the program
    uint32_t offset = 0;   // bytes 0 and a file: where in it the number is loaded
};
bool parse_stat(const std::string& name, const std::string& text, StatDef& out);

// [ranked]: how a ranked match gets through the game's menus to a level
// (the steps are in src/runtime/menu_script.h). None: not in ranked play.
struct RankedMenu {
    std::vector<std::string> levels;  // in the game's order; "-" for one that is locked
    std::string menu;
    bool unpacks = false;  // levels bring code of their own: each PC runs every level once first
};

struct RecompConfig {
    std::string name;
    std::string extracted_dir;  // folder written by `nativetm-recomp extract`
    std::string exe_path;       // empty until resolved: found through SYSTEM.CNF
    std::string output_dir;     // where generated C goes
    std::vector<uint32_t> entries;  // extra function entry points
    std::vector<uint32_t> skip;     // functions replaced by a logging stub
    std::string program;                 // SHA-256 of the program the addresses here are for, empty for any
    std::vector<uint32_t> code_patches;  // (address, replacement instruction) pairs
    int cpu_speed = 0;  // [runtime] cpu_speed: this game's default --cpu-speed (1-8); 0 = runtime default
    ResultReader result;
    OnlineView online;
    std::vector<StatDef> stats;
    ImportCalls imports;
    ModuleFiles modules;
    std::vector<CodeFile> overlays;
    RankedMenu ranked;
    // [logic] source: a C file that comes with NativeTM for this game and is
    // built in under any player mods, such as the corrections that keep its
    // game logic right at 60 updates a second. It holds program addresses, so
    // another release of the game drops it.
    std::string logic_source;
};

// For another release of the game: forgets everything that is an address in
// the program, and keeps what holds for all of them.
void forget_addresses(RecompConfig& cfg);

// Reads a config file. Supported syntax: [section], key = "string" | integer |
// 0xhex | [list of integers] (may span lines), and # comments. Relative paths
// are resolved against the config file's folder.
bool load_config(const std::string& path, RecompConfig& out, std::string& err);

// Fills exe_path from extracted_dir/SYSTEM.CNF when the config did not name it.
bool resolve_exe_path(RecompConfig& cfg, std::string& err);
