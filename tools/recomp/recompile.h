// Recompiling a program, plus any code blocks captured while it ran.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "exe.h"

// A block of code the game unpacked into RAM at run time, saved by the runtime
// (rt_capture_code) the first time the game jumped into it.
struct CodeBlock {
    uint32_t base = 0;
    std::vector<uint8_t> bytes;
    std::vector<uint32_t> targets;  // addresses the game jumped to
};

// Reads every ovl_*.bin in dir. Captures of the same bytes at the same address
// become one block with several targets. A missing dir means no blocks.
bool load_code_blocks(const std::string& dir, std::vector<CodeBlock>& out, std::string& err);

struct RecompileResult {
    size_t functions = 0;  // in the main program
    size_t blocks = 0;
    size_t block_functions = 0;
};

// Recompiles exe (patches already applied) and each block into out_dir; each
// block goes in out_dir/ovl_<checksum>/. Overlay folders from earlier runs
// that are no longer needed are removed.
bool recompile_program(const PsxExe& exe, const std::vector<uint32_t>& entries, const std::vector<uint32_t>& skip,
                       const std::vector<CodeBlock>& blocks, const std::string& out_dir, RecompileResult& result,
                       std::string& err);
