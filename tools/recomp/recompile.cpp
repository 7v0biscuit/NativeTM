#include "recompile.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <cctype>
#include <map>
#include <regex>
#include <set>
#include <sstream>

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

namespace {

// The source with comments and string literals blanked out.
std::string code_only(const std::string& src) {
    std::string out = src;
    for (size_t i = 0; i < out.size(); ++i) {
        if (out[i] == '/' && i + 1 < out.size() && out[i + 1] == '*') {
            size_t e = out.find("*/", i + 2);
            e = e == std::string::npos ? out.size() : e + 2;
            for (size_t k = i; k < e; ++k) if (out[k] != '\n') out[k] = ' ';
            i = e - 1;
        } else if (out[i] == '/' && i + 1 < out.size() && out[i + 1] == '/') {
            while (i < out.size() && out[i] != '\n') out[i++] = ' ';
        } else if (out[i] == '"' || out[i] == '\'') {
            char q = out[i];
            for (++i; i < out.size() && out[i] != q && out[i] != '\n'; ++i) {
                if (out[i] == '\\' && i + 1 < out.size()) out[i++] = ' ';
                out[i] = ' ';
            }
        }
    }
    return out;
}

std::string hex8(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof(b), "%08X", v);
    return b;
}

// A file name made of letters, digits and underscores.
std::string safe_stem(const fs::path& p) {
    std::string s = p.stem().string();
    for (char& c : s)
        if (!std::isalnum(static_cast<unsigned char>(c))) c = '_';
    return s;
}

struct ModFile {
    fs::path source;
    std::string copy;  // file name in the output folder
    std::vector<std::string> names;
};

bool read_mods(const std::string& dir, std::vector<ModFile>& mods, std::string& err) {
    std::error_code ec;
    if (dir.empty() || !fs::is_directory(dir, ec)) return true;
    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(dir, ec))
        if (e.is_regular_file() && e.path().extension() == ".c") files.push_back(e.path());
    std::sort(files.begin(), files.end());
    std::set<std::string> copies, defined;
    for (const fs::path& f : files) {
        std::ifstream in(f, std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        ModFile m{f, "mod_" + safe_stem(f) + ".c", mod_function_names(ss.str())};
        if (!copies.insert(m.copy).second) {
            err = "mods: two mod files have the same name once made safe: " + m.copy;
            return false;
        }
        for (const std::string& n : m.names)
            if (!defined.insert(n).second) {
                err = "mods: " + n + " is replaced by more than one mod (again in " + f.filename().string() + ")";
                return false;
            }
        mods.push_back(std::move(m));
    }
    return true;
}

}  // namespace

std::vector<std::string> mod_function_names(const std::string& source) {
    static const std::regex def(
        R"(\bvoid\s+((?:ovl_[0-9A-Fa-f]{8}_)?func_[0-9A-Fa-f]{8})\s*\(\s*CPUContext\s*\*\s*\w*\s*\)\s*\{)");
    std::vector<std::string> names;
    std::string code = code_only(source);
    for (auto it = std::sregex_iterator(code.begin(), code.end(), def); it != std::sregex_iterator(); ++it)
        names.push_back((*it)[1].str());
    return names;
}

bool mod_template(const std::string& generated_dir, const std::string& function, std::string& out,
                  std::string& err) {
    // The name as the recompiled code spells it: func_ + address in capitals.
    std::string name = function;
    std::string prefix;
    size_t f = name.rfind("func_");
    if (f != std::string::npos) {
        prefix = name.substr(0, f);
        name = name.substr(f + 5);
    } else if (name.rfind("0x", 0) == 0 || name.rfind("0X", 0) == 0) {
        name = name.substr(2);
    }
    for (char& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    name = prefix + "func_" + name;

    fs::path dir(generated_dir);
    if (!prefix.empty()) dir /= prefix.substr(0, prefix.size() - 1);
    std::error_code ec;
    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        std::string n = e.path().filename().string();
        if (n.rfind("recomp_code_", 0) == 0) files.push_back(e.path());
    }
    std::sort(files.begin(), files.end());
    for (const fs::path& p : files) {
        std::ifstream in(p, std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        std::string code = ss.str();
        for (const std::string& def : {"void " + name + "(CPUContext* ctx) {\n",
                                       "void original_" + name + "(CPUContext* ctx) {\n"}) {
            size_t at = code.find(def);
            if (at == std::string::npos) continue;
            size_t end = code.find("\n}\n", at);
            if (end == std::string::npos) break;
            std::string body = code.substr(at + def.size(), end + 3 - (at + def.size()));
            out = "/* A mod for " + name + ", copied from the recompiled code.\n"
                  "   Edit it, then rebuild: this replaces the game's version.\n"
                  "   original_" + name + "(ctx) runs the unchanged one. */\n"
                  "#include \"recomp.h\"\n\n"
                  "void " + name + "(CPUContext* ctx) {\n" + body;
            return true;
        }
    }
    err = "no recompiled function " + name + " in " + dir.string();
    return false;
}

bool recompile_program(const PsxExe& exe, const std::vector<uint32_t>& entries, const std::vector<uint32_t>& skip,
                       const std::vector<CodeBlock>& blocks, const std::string& out_dir, RecompileResult& result,
                       std::string& err, const std::string& mods_dir) {
    result = RecompileResult{};
    std::vector<ModFile> mods;
    if (!read_mods(mods_dir, mods, err)) return false;

    EmitOptions main_options;
    main_options.skip = skip;
    for (const CodeBlock& b : blocks) main_options.overlay_modules.push_back(module_name(b));
    std::vector<Function> functions = discover_functions(exe, entries);

    struct Block {
        PsxExe exe;
        std::vector<Function> functions;
        std::string module;
    };
    std::vector<Block> parts;
    for (const CodeBlock& b : blocks) {
        Block part;
        part.exe.pc0 = b.targets.front();
        part.exe.gp0 = exe.gp0;
        part.exe.t_addr = b.base;
        part.exe.t_size = static_cast<uint32_t>(b.bytes.size());
        part.exe.text = b.bytes;
        std::vector<uint32_t> block_entries = b.targets;
        for (uint32_t e : entries)
            if (part.exe.contains(e)) block_entries.push_back(e);
        part.functions = discover_functions(part.exe, block_entries);
        part.module = module_name(b);
        parts.push_back(std::move(part));
    }

    // Every function a mod defines must be one this program has.
    std::set<std::string> known;
    for (const Function& f : functions) known.insert("func_" + hex8(f.start));
    for (const Block& part : parts)
        for (const Function& f : part.functions) known.insert(part.module + "_func_" + hex8(f.start));
    std::set<std::string> overrides;
    for (const ModFile& m : mods)
        for (const std::string& n : m.names) {
            std::string upper = n.substr(0, n.size() - 8);
            for (char c : n.substr(n.size() - 8)) upper += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            if (!known.count(upper)) {
                err = "mods: " + m.source.filename().string() + " replaces " + n +
                      ", which is not a function of this game (names use the address in capitals, "
                      "as in the recompiled code)";
                return false;
            }
            overrides.insert(upper);
        }
    main_options.overrides = overrides;
    for (const ModFile& m : mods) main_options.extra_sources.push_back(m.copy);

    if (!emit_c(exe, functions, out_dir, main_options, err)) return false;
    result.functions = functions.size();

    for (const Block& part : parts) {
        EmitOptions options;
        options.module = part.module;
        options.overrides = overrides;
        if (!emit_c(part.exe, part.functions, (fs::path(out_dir) / options.module).string(), options, err))
            return false;
        result.blocks++;
        result.block_functions += part.functions.size();
    }

    std::error_code ec;
    // Mod copies: drop ones from earlier runs, then copy the current ones in.
    for (const auto& e : fs::directory_iterator(out_dir, ec)) {
        std::string n = e.path().filename().string();
        if (e.is_regular_file() && n.rfind("mod_", 0) == 0 && e.path().extension() == ".c") fs::remove(e.path(), ec);
    }
    for (const ModFile& m : mods) {
        fs::copy_file(m.source, fs::path(out_dir) / m.copy, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            err = "mods: cannot copy " + m.source.string() + ": " + ec.message();
            return false;
        }
        result.mods++;
    }

    // Remove overlay folders this run no longer writes.
    for (const auto& e : fs::directory_iterator(out_dir, ec)) {
        std::string n = e.path().filename().string();
        if (!e.is_directory() || n.rfind("ovl_", 0) != 0) continue;
        if (std::find(main_options.overlay_modules.begin(), main_options.overlay_modules.end(), n) ==
            main_options.overlay_modules.end())
            fs::remove_all(e.path(), ec);
    }
    return true;
}
