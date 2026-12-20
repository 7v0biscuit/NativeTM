// Per-game recompiler configuration (a small TOML subset).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct RecompConfig {
    std::string name;
    std::string extracted_dir;  // folder written by `nativetm-recomp extract`
    std::string exe_path;       // empty until resolved: found through SYSTEM.CNF
    std::string output_dir;     // where generated C goes
    std::vector<uint32_t> entries;  // extra function entry points
    std::vector<uint32_t> skip;     // functions replaced by a logging stub
    std::vector<uint32_t> code_patches;  // (address, replacement instruction) pairs
    int cpu_speed = 0;  // [runtime] cpu_speed: this game's default --cpu-speed (1-8); 0 = runtime default
};

// Reads a config file. Supported syntax: [section], key = "string" | integer |
// 0xhex | [list of integers] (may span lines), and # comments. Relative paths
// are resolved against the config file's folder.
bool load_config(const std::string& path, RecompConfig& out, std::string& err);

// Fills exe_path from extracted_dir/SYSTEM.CNF when the config did not name it.
bool resolve_exe_path(RecompConfig& cfg, std::string& err);
