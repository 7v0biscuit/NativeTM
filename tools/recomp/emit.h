// Writing recompiled functions as C source files.
#pragma once
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "analysis.h"
#include "config.h"
#include "exe.h"

struct EmitOptions {
    std::vector<uint32_t> skip;        // functions replaced by a logging stub
    size_t functions_per_file = 200;
    // Empty for the main program. Otherwise the name of a block of code the
    // game unpacks at run time (an overlay): its functions are named
    // <module>_func_<address>, its table is <module>_lookup(), and each lookup
    // checks the code in RAM still matches what was recompiled.
    std::string module;
    // For the main program: overlay modules recomp_lookup() falls back to.
    std::vector<std::string> overlay_modules;
    // Functions a mod replaces (by name, such as func_8005E3A0): the
    // recompiled version is written as original_<name> for the mod to call.
    std::set<std::string> overrides;
    // More files for recomp_all.c to include (the mods' copies).
    std::vector<std::string> extra_sources;
    // For the main program: the game's default CPU speed (1-8), or 0 for the
    // runtime's own default. Written as recomp_cpu_speed.
    int cpu_speed = 0;
    // For the main program: the [result] reader, written as recomp_result.
    // over_bytes, over_addr, over_value, winner_bytes, winner_addr,
    // p1_bytes, p1_addr, p1_value, p2_bytes, p2_addr, p2_value
    uint32_t result[11] = {};
    // [imports]: load, textures, computer_textures, models, computer_models,
    // setup, setup_player, setup_computer, drivers, special, special_computer.
    uint32_t imports[11] = {};
    // For the main program: the [online] split view, written as recomp_online.
    uint32_t online[7] = {};  // split, when_bytes, when_addr, when_value, other_bytes, other_addr, other_value
    // For the main program: what a stats mod can change, resolved, written as
    // recomp_stats. The stores that set one go through rt_stat().
    std::vector<StatDef> stats;
    // For an overlay: functions whose run-time code check covers more than
    // the usual first bytes (start address -> bytes to check), because
    // another block holds a copy that differs further in.
    std::map<uint32_t, uint32_t> check_len;
};

// Checks each stat against the program and fills in its original number: the
// instruction must store a constant, or the address be in the program's data.
bool resolve_stats(const PsxExe& exe, std::vector<StatDef>& stats, std::string& err);
// The same for one kept in another of the disc's files, given that file.
bool resolve_file_stat(const std::vector<uint8_t>& file, StatDef& d);

// Writes recomp.h, recomp_funcs.c, recomp_code_NNN.c and recomp_all.c into out_dir.
bool emit_c(const PsxExe& exe, const std::vector<Function>& functions, const std::string& out_dir,
            const EmitOptions& options, std::string& err);
