// Recompiling a program, plus any code blocks captured while it ran.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "config.h"
#include "exe.h"
#include "modules.h"

// A block of code the game unpacked into RAM at run time, saved by the runtime
// (rt_capture_code) the first time the game jumped into it.
struct CodeBlock {
    uint32_t base = 0;
    std::vector<uint8_t> bytes;
    std::vector<uint32_t> targets;  // addresses the game jumped to
    bool from_disc = false;         // a whole code file, at the address the game reads it to
};

// Reads every ovl_*.bin in dir. Captures of the same bytes at the same address
// become one block with several targets. A missing dir means no blocks.
bool load_code_blocks(const std::string& dir, std::vector<CodeBlock>& out, std::string& err);

// Adds each code file as a block; room left empty at its end is dropped.
bool load_code_files(const std::vector<CodeFile>& files, const std::function<bool(const std::string&, std::vector<uint8_t>&)>& read,
                     std::vector<CodeBlock>& out, std::string& err);

struct RecompileResult {
    size_t functions = 0;  // in the main program
    size_t blocks = 0;
    size_t block_functions = 0;
    size_t mods = 0;       // mod files built in
    size_t built_in = 0;   // files that come with NativeTM for the game, built in under the mods
    size_t modules = 0, module_functions = 0;
};

// The recompiled functions a mod's C source defines (replaces), such as
// func_8005E3A0 or ovl_1A2B3C4D_func_800D8CD0, in the order they appear.
std::vector<std::string> mod_function_names(const std::string& source);

// A new mod's source for one recompiled function, copied from the code in
// generated_dir (by name, such as func_8005E3A0, or by address) so it can be
// edited. False with the reason in err when there is no such function.
bool mod_template(const std::string& generated_dir, const std::string& function, std::string& out,
                  std::string& err);

// Recompiles exe (patches already applied) and each block into out_dir; each
// block goes in out_dir/ovl_<checksum>/. Overlay folders from earlier runs
// that are no longer needed are removed. Each *.c file in mods_dir (if set)
// is copied in as mod_<name>.c, and the functions it defines replace the
// recompiled ones, which stay available as original_<name>. Each file in
// built_in is built in first, as mod_built_in_<name>.c, so a player's mod of
// the same function wraps it; it does not count as one of the player's mods.
bool recompile_program(const PsxExe& exe, const std::vector<uint32_t>& entries, const std::vector<uint32_t>& skip,
                       const std::vector<CodeBlock>& blocks, const std::string& out_dir, RecompileResult& result,
                       std::string& err, const std::string& mods_dir = "", int cpu_speed = 0,
                       const ResultReader& result_reader = ResultReader{},
                       const OnlineView& online = OnlineView{}, const std::vector<StatDef>& stats = {},
                       const ImportCalls& imports = ImportCalls{}, const ModuleSet& modules = {},
                       const std::vector<std::string>& built_in = {});

// Finds a game's modules, given every path on its disc and a way to read one.
bool load_modules(const ModuleFiles& where, const PsxExe& exe, const std::vector<std::string>& paths,
                  const std::function<bool(const std::string&, std::vector<uint8_t>&)>& read, ModuleSet& out, std::string& err);
