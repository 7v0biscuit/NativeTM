#include "recompile.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>

#include "analysis.h"
#include "emit.h"

namespace fs = std::filesystem;

namespace {

uint32_t le32(const std::vector<uint8_t>& v, size_t at) {
    return v[at] | (v[at + 1] << 8) | (v[at + 2] << 16) | (uint32_t(v[at + 3]) << 24);
}

uint32_t checksum(const CodeBlock& b) {
    uint32_t h = 2166136261u ^ b.base;
    for (uint8_t c : b.bytes) {
        h ^= c;
        h *= 16777619u;
    }
    return h;
}

std::string module_name(const CodeBlock& b) {
    char name[32];
    std::snprintf(name, sizeof name, "ovl_%08X", checksum(b));
    return name;
}

}  // namespace

bool load_code_blocks(const std::string& dir, std::vector<CodeBlock>& out, std::string& err) {
    out.clear();
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return true;
    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        std::string n = e.path().filename().string();
        if (n.rfind("ovl_", 0) == 0 && e.path().extension() == ".bin") files.push_back(e.path());
    }
    std::sort(files.begin(), files.end());
    std::map<std::pair<uint32_t, uint32_t>, size_t> seen;  // (base, checksum) -> index
    for (const fs::path& p : files) {
        std::ifstream f(p, std::ios::binary);
        std::vector<uint8_t> v((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (v.size() < 20 || std::memcmp(v.data(), "NTMOVL1", 8) != 0 || le32(v, 16) != v.size() - 20 ||
            (le32(v, 12) & 3) != 0) {
            err = p.string() + " is not a captured code block";
            return false;
        }
        CodeBlock b;
        uint32_t target = le32(v, 8);
        b.base = le32(v, 12);
        b.bytes.assign(v.begin() + 20, v.end());
        if (target < b.base || target - b.base >= b.bytes.size()) {
            err = p.string() + ": the target is outside the block";
            return false;
        }
        auto key = std::make_pair(b.base, checksum(b));
        auto it = seen.find(key);
        if (it != seen.end()) {
            out[it->second].targets.push_back(target);
            continue;
        }
        b.targets.push_back(target);
        seen[key] = out.size();
        out.push_back(std::move(b));
    }
    return true;
}

bool recompile_program(const PsxExe& exe, const std::vector<uint32_t>& entries, const std::vector<uint32_t>& skip,
                       const std::vector<CodeBlock>& blocks, const std::string& out_dir, RecompileResult& result,
                       std::string& err) {
    result = RecompileResult{};
    EmitOptions main_options;
    main_options.skip = skip;
    for (const CodeBlock& b : blocks) main_options.overlay_modules.push_back(module_name(b));

    std::vector<Function> functions = discover_functions(exe, entries);
    if (!emit_c(exe, functions, out_dir, main_options, err)) return false;
    result.functions = functions.size();

    for (const CodeBlock& b : blocks) {
        PsxExe block;
        block.pc0 = b.targets.front();
        block.gp0 = exe.gp0;
        block.t_addr = b.base;
        block.t_size = static_cast<uint32_t>(b.bytes.size());
        block.text = b.bytes;
        std::vector<uint32_t> block_entries = b.targets;
        for (uint32_t e : entries)
            if (block.contains(e)) block_entries.push_back(e);
        std::vector<Function> fs_block = discover_functions(block, block_entries);
        EmitOptions options;
        options.module = module_name(b);
        if (!emit_c(block, fs_block, (fs::path(out_dir) / options.module).string(), options, err)) return false;
        result.blocks++;
        result.block_functions += fs_block.size();
    }

    // Remove overlay folders this run no longer writes.
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(out_dir, ec)) {
        std::string n = e.path().filename().string();
        if (!e.is_directory() || n.rfind("ovl_", 0) != 0) continue;
        if (std::find(main_options.overlay_modules.begin(), main_options.overlay_modules.end(), n) ==
            main_options.overlay_modules.end())
            fs::remove_all(e.path(), ec);
    }
    return true;
}
