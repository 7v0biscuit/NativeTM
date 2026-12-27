// nativetm-recomp: extracts PlayStation discs and recompiles their executables to C.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "analysis.h"
#include "config.h"
#include "disc.h"
#include "emit.h"
#include "exe.h"
#include "recompile.h"

namespace {

int usage() {
    std::fprintf(stderr,
                 "usage:\n"
                 "  nativetm-recomp extract <disc.cue|disc.bin|disc.iso> <out-dir>\n"
                 "  nativetm-recomp recompile <config.toml> [--captures <dir>] [--mods <dir>]\n"
                 "  nativetm-recomp recompile --exe <file> --out <dir> [--entry 0xADDRESS]... [--mods <dir>]\n"
                 "        [--result-over \"u8 0xADDRESS == N\" --result-winner \"u8 0xADDRESS\"]\n"
                 "        [--result-winner-1 \"u8 0xADDRESS == N\" --result-winner-2 \"u8 0xADDRESS == N\"]\n"
                 "        [--online-split top-bottom|left-right --online-split-when \"u8 0xADDRESS == N\"]\n"
                 "  nativetm-recomp new-mod <generated-dir> <func_ADDRESS|0xADDRESS> <mod.c>\n");
    return 2;
}

bool parse_address(const char* s, uint32_t& out) {
    try {
        size_t used = 0;
        unsigned long long v = std::stoull(s, &used, 0);
        if (used != std::strlen(s) || v > 0xFFFFFFFFull) return false;
        out = static_cast<uint32_t>(v);
        return true;
    } catch (...) {
        return false;
    }
}

int recompile(const std::string& exe_path, const std::string& out_dir, const std::vector<uint32_t>& entries,
              const std::vector<uint32_t>& skip, const std::vector<uint32_t>& patches,
              const std::string& captures_dir, const std::string& mods_dir, int cpu_speed = 0,
              const ResultReader& reader = ResultReader{}, const OnlineView& online = OnlineView{},
              const std::vector<StatDef>& stats = {}, const ImportCalls& imports = ImportCalls{}, const ModuleFiles& modules = {},
              const std::vector<CodeFile>& files = {}, const std::string& logic_source = "") {
    std::string err;
    std::vector<uint8_t> data;
    PsxExe exe;
    if (!load_file(exe_path, data, err) || !parse_psx_exe(data, exe, err)) {
        std::fprintf(stderr, "recompile: %s: %s\n", exe_path.c_str(), err.c_str());
        return 1;
    }
    if (!apply_code_patches(exe, patches, err)) {
        std::fprintf(stderr, "recompile: %s\n", err.c_str());
        return 1;
    }
    if (!patches.empty()) std::printf("Applied %zu code patches\n", patches.size() / 2);
    std::vector<CodeBlock> blocks;
    RecompileResult result;
    ModuleSet units;
    // Next to the program, as it was extracted.
    const std::filesystem::path root = std::filesystem::path(exe_path).parent_path();
    std::vector<std::string> paths;
    std::error_code ec;
    if (modules.placed)
        for (const auto& e : std::filesystem::recursive_directory_iterator(root, ec))
            if (e.is_regular_file()) paths.push_back(e.path().lexically_relative(root).generic_string());
    const auto read = [&](const std::string& p, std::vector<uint8_t>& to) { return load_file((root / p).string(), to, err); };
    if (!load_modules(modules, exe, paths, read, units, err) || !load_code_blocks(captures_dir, blocks, err) ||
        !load_code_files(files, read, blocks, err) ||
        !recompile_program(exe, entries, skip, blocks, out_dir, result, err, mods_dir, cpu_speed, reader, online,
                           stats, imports, units, logic_source.empty() ? std::vector<std::string>{} : std::vector<std::string>{logic_source})) {
        std::fprintf(stderr, "recompile: %s\n", err.c_str());
        return 1;
    }
    std::printf("Recompiled %s: %zu functions, entry %08X -> %s\n", exe_path.c_str(), result.functions, exe.pc0,
                out_dir.c_str());
    if (result.modules) std::printf("Recompiled %zu code modules: %zu functions\n", result.modules, result.module_functions);
    if (result.blocks)
        std::printf("Recompiled %zu code blocks: %zu functions\n", result.blocks, result.block_functions);
    if (result.mods) std::printf("Built in %zu mods from %s\n", result.mods, mods_dir.c_str());
    return 0;
}

int cmd_recompile(int argc, char** argv) {
    if (argc >= 3 && std::strncmp(argv[2], "--", 2) != 0) {
        std::string captures, mods;
        for (int i = 3; i < argc; i += 2) {
            if (i + 1 >= argc) return usage();
            if (std::strcmp(argv[i], "--captures") == 0) captures = argv[i + 1];
            else if (std::strcmp(argv[i], "--mods") == 0) mods = argv[i + 1];
            else return usage();
        }
        RecompConfig cfg;
        std::string err;
        if (!load_config(argv[2], cfg, err) || !resolve_exe_path(cfg, err)) {
            std::fprintf(stderr, "recompile: %s\n", err.c_str());
            return 1;
        }
        if (cfg.output_dir.empty()) {
            std::fprintf(stderr, "recompile: %s does not set output.dir\n", argv[2]);
            return 1;
        }
        return recompile(cfg.exe_path, cfg.output_dir, cfg.entries, cfg.skip, cfg.code_patches, captures, mods, cfg.cpu_speed,
                         cfg.result, cfg.online, cfg.stats, cfg.imports, cfg.modules, cfg.overlays, cfg.logic_source);
    }
    std::string exe, out, mods;
    std::vector<uint32_t> entries;
    ResultReader reader;
    OnlineView online;
    for (int i = 2; i < argc; ++i) {
        std::string a = argv[i];
        if (i + 1 >= argc) return usage();
        if (a == "--exe") exe = argv[++i];
        else if (a == "--out") out = argv[++i];
        else if (a == "--mods") mods = argv[++i];
        else if (a == "--result-over" || a == "--result-winner" || a == "--result-winner-1" ||
                 a == "--result-winner-2") {
            uint32_t bytes = 0, addr = 0, v = 0;
            const bool winner = a == "--result-winner";
            if (!parse_result_field(argv[++i], !winner, bytes, addr, v)) {
                std::fprintf(stderr, "recompile: bad %s value %s\n", a.c_str(), argv[i]);
                return 2;
            }
            std::string name = a.substr(9);  // over, winner, winner-1, winner-2
            for (char& c : name) if (c == '-') c = '_';
            set_result_field(reader, name, bytes, addr, v);
        }
        else if (a == "--online-split") {
            online.split = parse_split(argv[++i]);
            if (!online.split) {
                std::fprintf(stderr, "recompile: --online-split takes top-bottom or left-right, not %s\n", argv[i]);
                return 2;
            }
        }
        else if (a == "--online-split-when") {
            if (!parse_result_field(argv[++i], true, online.when_bytes, online.when_addr, online.when_value)) {
                std::fprintf(stderr, "recompile: bad --online-split-when value %s\n", argv[i]);
                return 2;
            }
        }
        else if (a == "--entry") {
            uint32_t v;
            if (!parse_address(argv[++i], v)) {
                std::fprintf(stderr, "recompile: bad address %s\n", argv[i]);
                return 2;
            }
            entries.push_back(v);
        } else {
            return usage();
        }
    }
    if (exe.empty() || out.empty()) return usage();
    if (!result_reader_empty(reader) && !result_reader_complete(reader)) {
        std::fprintf(stderr, "recompile: --result-over needs --result-winner, or both --result-winner-1 and "
                             "--result-winner-2\n");
        return 2;
    }
    if ((online.split != 0) != (online.when_bytes != 0)) {
        std::fprintf(stderr, "recompile: --online-split and --online-split-when go together\n");
        return 2;
    }
    return recompile(exe, out, entries, {}, {}, "", mods, 0, reader, online);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return usage();
    std::string cmd = argv[1];
    if (cmd == "extract" && argc == 4) return extract_disc(argv[2], argv[3]);
    if (cmd == "recompile") return cmd_recompile(argc, argv);
    if (cmd == "new-mod" && argc == 5) {
        std::string text, err;
        if (std::filesystem::exists(argv[4])) {
            std::fprintf(stderr, "new-mod: %s already exists\n", argv[4]);
            return 1;
        }
        if (!mod_template(argv[2], argv[3], text, err)) {
            std::fprintf(stderr, "new-mod: %s\n", err.c_str());
            return 1;
        }
        std::ofstream(argv[4], std::ios::binary) << text;
        std::printf("Wrote %s\n", argv[4]);
        return 0;
    }
    return usage();
}
