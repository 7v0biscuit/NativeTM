// nativetm-recomp: extracts PlayStation discs and recompiles their executables to C.
#include <cstdio>
#include <cstring>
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
                 "  nativetm-recomp recompile <config.toml> [--captures <dir>]\n"
                 "  nativetm-recomp recompile --exe <file> --out <dir> [--entry 0xADDRESS]...\n");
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
              const std::string& captures_dir) {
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
    if (!load_code_blocks(captures_dir, blocks, err) ||
        !recompile_program(exe, entries, skip, blocks, out_dir, result, err)) {
        std::fprintf(stderr, "recompile: %s\n", err.c_str());
        return 1;
    }
    std::printf("Recompiled %s: %zu functions, entry %08X -> %s\n", exe_path.c_str(), result.functions, exe.pc0,
                out_dir.c_str());
    if (result.blocks)
        std::printf("Recompiled %zu captured code blocks: %zu functions\n", result.blocks, result.block_functions);
    return 0;
}

int cmd_recompile(int argc, char** argv) {
    if (argc >= 3 && std::strncmp(argv[2], "--", 2) != 0) {
        std::string captures;
        if (argc == 5 && std::strcmp(argv[3], "--captures") == 0) captures = argv[4];
        else if (argc != 3) return usage();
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
        return recompile(cfg.exe_path, cfg.output_dir, cfg.entries, cfg.skip, cfg.code_patches, captures);
    }
    std::string exe, out;
    std::vector<uint32_t> entries;
    for (int i = 2; i < argc; ++i) {
        std::string a = argv[i];
        if (i + 1 >= argc) return usage();
        if (a == "--exe") exe = argv[++i];
        else if (a == "--out") out = argv[++i];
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
    return recompile(exe, out, entries, {}, {}, "");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return usage();
    std::string cmd = argv[1];
    if (cmd == "extract" && argc == 4) return extract_disc(argv[2], argv[3]);
    if (cmd == "recompile") return cmd_recompile(argc, argv);
    return usage();
}
