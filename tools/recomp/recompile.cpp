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
    std::string before, after;  // what the copy gets around the mod's text
};

// Mods that replace the same function stack, in file name order: the last one
// is what the game calls, and each one's original_ is the mod before it.
void stack_mods(std::vector<ModFile>& mods) {
    std::map<std::string, std::vector<ModFile*>> by_name;
    for (ModFile& m : mods)
        for (const std::string& n : m.names) by_name[n].push_back(&m);
    const auto own = [](const ModFile& m, const std::string& n) {
        return m.copy.substr(0, m.copy.size() - 2) + "_" + n;
    };
    for (const auto& [name, chain] : by_name)
        for (size_t i = 0; chain.size() > 1 && i < chain.size(); ++i) {
            const auto rename = [&](const std::string& from, const std::string& to) {
                chain[i]->before += "void " + to + "(CPUContext* ctx);\n#define " + from + " " + to + "\n";
                chain[i]->after += "#undef " + from + "\n";
            };
            if (i > 0) rename("original_" + name, own(*chain[i - 1], name));
            if (i + 1 < chain.size()) rename(name, own(*chain[i], name));
        }
}

void read_mods(const std::string& dir, std::vector<ModFile>& mods) {
    std::error_code ec;
    if (dir.empty() || !fs::is_directory(dir, ec)) return;
    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(dir, ec))
        if (e.is_regular_file() && e.path().extension() == ".c") files.push_back(e.path());
    std::sort(files.begin(), files.end());
    std::set<std::string> copies;
    for (const fs::path& f : files) {
        std::ifstream in(f, std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        ModFile m{f, "mod_" + safe_stem(f) + ".c", mod_function_names(ss.str()), "", ""};
        for (int k = 2; !copies.insert(m.copy).second; ++k)
            m.copy = "mod_" + safe_stem(f) + "_" + std::to_string(k) + ".c";
        mods.push_back(std::move(m));
    }
    stack_mods(mods);
}

// Whether `n` bytes of block b at address a equal what `bytes` holds there.
bool same_bytes(const CodeBlock& b, uint32_t a, const uint8_t* bytes, uint32_t n) {
    if (a < b.base || a - b.base + n > b.bytes.size()) return false;
    return std::memcmp(b.bytes.data() + (a - b.base), bytes, n) == 0;
}

// Sorts captured blocks out against the main program and each other:
// - a target in the main program whose code is unchanged there is just a
//   function the tracing missed: it becomes an entry of the main program;
// - a block whose targets all lie past the program's end drops the copy of
//   the program in front of it;
// - blocks share targets they both hold the same code for.
void sort_out_blocks(const PsxExe& exe, std::vector<CodeBlock>& blocks, std::vector<uint32_t>& main_entries) {
    const uint32_t end = exe.t_addr + exe.t_size;
    constexpr uint32_t kSame = 64;
    std::vector<CodeBlock> kept;
    for (CodeBlock& b : blocks) {
        std::vector<uint32_t> targets;
        for (uint32_t t : b.targets) {
            uint32_t n = std::min<uint32_t>(kSame, end > t ? end - t : 0);
            if (exe.contains(t) && n >= 8 && same_bytes(b, t, exe.text.data() + (t - exe.t_addr), n))
                main_entries.push_back(t);
            else
                targets.push_back(t);
        }
        if (targets.empty()) continue;
        b.targets = targets;
        uint32_t lowest = *std::min_element(targets.begin(), targets.end());
        // Only an unchanged copy of the program goes: code the game unpacked
        // over its program stays in the block.
        bool copy = b.base >= exe.t_addr && b.base < end &&
                    same_bytes(b, b.base, exe.text.data() + (b.base - exe.t_addr), end - b.base);
        if (copy && lowest >= end) {
            b.bytes.erase(b.bytes.begin(), b.bytes.begin() + (end - b.base));
            b.base = end;
        }
        kept.push_back(std::move(b));
    }
    // Share targets, then merge blocks that became identical.
    std::vector<std::vector<uint32_t>> extra(kept.size());
    for (size_t i = 0; i < kept.size(); ++i)
        for (size_t j = 0; j < kept.size(); ++j) {
            if (i == j) continue;
            for (uint32_t t : kept[j].targets) {
                if (std::find(kept[i].targets.begin(), kept[i].targets.end(), t) != kept[i].targets.end()) continue;
                const CodeBlock& o = kept[j];
                // A short look: a wrong guess only costs a function whose code
                // check fails at run time, which then falls back to the other block.
                uint32_t n = std::min<uint32_t>(8, static_cast<uint32_t>(o.base + o.bytes.size() - t));
                if (n >= 8 && same_bytes(kept[i], t, o.bytes.data() + (t - o.base), n)) extra[i].push_back(t);
            }
        }
    blocks.clear();
    for (size_t i = 0; i < kept.size(); ++i) {
        CodeBlock& b = kept[i];
        for (uint32_t t : extra[i]) b.targets.push_back(t);
        std::sort(b.targets.begin(), b.targets.end());
        bool dup = false;
        for (CodeBlock& o : blocks)
            if (o.base == b.base && o.bytes == b.bytes) {
                for (uint32_t t : b.targets)
                    if (std::find(o.targets.begin(), o.targets.end(), t) == o.targets.end()) o.targets.push_back(t);
                dup = true;
                break;
            }
        if (!dup) blocks.push_back(std::move(b));
    }
}

}  // namespace

std::vector<std::string> mod_function_names(const std::string& source) {
    static const std::regex def(
        R"(\bvoid\s+((?:ovl_[0-9A-Fa-f]{8}_|unit_\w+?_)?func_[0-9A-Fa-f]{8})\s*\(\s*CPUContext\s*\*\s*\w*\s*\)\s*\{)");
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

bool recompile_program(const PsxExe& exe, const std::vector<uint32_t>& config_entries,
                       const std::vector<uint32_t>& skip, const std::vector<CodeBlock>& captured,
                       const std::string& out_dir, RecompileResult& result, std::string& err,
                       const std::string& mods_dir, int cpu_speed, const ResultReader& result_reader,
                       const OnlineView& online, const std::vector<StatDef>& stats, const ImportCalls& imports, const ModuleSet& modules) {
    result = RecompileResult{};
    std::vector<uint32_t> entries = config_entries;
    std::vector<CodeBlock> blocks = captured;
    sort_out_blocks(exe, blocks, entries);
    std::vector<ModFile> mods;
    read_mods(mods_dir, mods);

    EmitOptions main_options;
    main_options.skip = skip;
    main_options.cpu_speed = cpu_speed;
    main_options.result[0] = result_reader.over_bytes;
    main_options.result[1] = result_reader.over_addr;
    main_options.result[2] = result_reader.over_value;
    main_options.result[3] = result_reader.winner_bytes;
    main_options.result[4] = result_reader.winner_addr;
    main_options.result[5] = result_reader.p1_bytes;
    main_options.result[6] = result_reader.p1_addr;
    main_options.result[7] = result_reader.p1_value;
    main_options.result[8] = result_reader.p2_bytes;
    main_options.result[9] = result_reader.p2_addr;
    main_options.result[10] = result_reader.p2_value;
    main_options.online[0] = online.split;
    main_options.online[1] = online.when_bytes;
    main_options.online[2] = online.when_addr;
    main_options.online[3] = online.when_value;
    main_options.online[4] = online.other_bytes;
    main_options.online[5] = online.other_addr;
    main_options.online[6] = online.other_value;
    main_options.stats = stats;
    main_options.imports = imports;
    if (!resolve_stats(exe, main_options.stats, err)) return false;
    if (modules.placed) {
        main_options.placed = modules.placed;
        main_options.link = modules.link;
        main_options.waiting = modules.waiting;
        main_options.waiting_count = modules.waiting_count;
        main_options.names = modules.names;
        if (modules.link) entries.push_back(modules.link);
        entries.push_back(modules.placed);
        for (const auto& [at, name] : modules.names) entries.push_back(at);
        for (const CodeModule& m : modules.modules) main_options.units.push_back(&m);
    }
    std::vector<std::vector<Function>> unit_functions;
    for (const CodeModule* m : main_options.units) unit_functions.push_back(discover_functions(m->code, m->entries));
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

    // Copies of a function in several blocks that differ anywhere in its code
    // check all of it at run time, so the copy that matches RAM is the one run.
    std::vector<std::map<uint32_t, uint32_t>> check_len(parts.size());
    for (size_t i = 0; i < parts.size(); ++i)
        for (const Function& f : parts[i].functions)
            for (size_t j = 0; j < parts.size(); ++j) {
                if (i == j) continue;
                const PsxExe& a = parts[i].exe;
                const PsxExe& o = parts[j].exe;
                bool has = std::any_of(parts[j].functions.begin(), parts[j].functions.end(),
                                       [&](const Function& g) { return g.start == f.start; });
                if (!has) continue;
                bool same = o.contains(f.start) && o.contains(f.end - 4);
                for (uint32_t x = f.start; same && x < f.end; x += 4) same = a.word_at(x) == o.word_at(x);
                if (!same) check_len[i][f.start] = f.end - f.start;
            }

    // Every function a mod defines must be one this program has.
    std::set<std::string> known;
    for (const Function& f : functions) known.insert("func_" + hex8(f.start));
    for (const Block& part : parts)
        for (const Function& f : part.functions) known.insert(part.module + "_func_" + hex8(f.start));
    for (size_t i = 0; i < unit_functions.size(); ++i)
        for (const Function& f : unit_functions[i]) known.insert("unit_" + main_options.units[i]->name + "_func_" + hex8(f.start));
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

    for (size_t i = 0; i < parts.size(); ++i) {
        const Block& part = parts[i];
        EmitOptions options;
        options.module = part.module;
        options.check_len = check_len[i];
        options.overrides = overrides;
        options.stats = stats;  // those set by code from the disc
        if (imports.unpacked) options.imports = imports;
        if (!emit_c(part.exe, part.functions, (fs::path(out_dir) / options.module).string(), options, err))
            return false;
        result.blocks++;
        result.block_functions += part.functions.size();
    }

    std::set<std::string> units;
    for (size_t i = 0; i < unit_functions.size(); ++i) {
        EmitOptions options;
        options.movable = main_options.units[i];
        options.module = "unit_" + options.movable->name;
        options.names = options.movable->names;
        if (options.movable->name == imports.show.module) options.imports.show = imports.show;
        options.overrides = overrides;
        if (!emit_c(options.movable->code, unit_functions[i], (fs::path(out_dir) / options.module).string(), options, err)) return false;
        units.insert(options.module);
        result.modules++;
        result.module_functions += unit_functions[i].size();
    }

    std::error_code ec;
    // Mod copies: drop ones from earlier runs, then copy the current ones in.
    for (const auto& e : fs::directory_iterator(out_dir, ec)) {
        std::string n = e.path().filename().string();
        if (e.is_regular_file() && n.rfind("mod_", 0) == 0 && e.path().extension() == ".c") fs::remove(e.path(), ec);
    }
    for (const ModFile& m : mods) {
        if (m.before.empty()) {
            fs::copy_file(m.source, fs::path(out_dir) / m.copy, fs::copy_options::overwrite_existing, ec);
        } else {
            std::ifstream in(m.source, std::ios::binary);
            std::ofstream out(fs::path(out_dir) / m.copy, std::ios::binary);
            out << "#include \"recomp.h\"\n" << m.before << "#line 1 \"" << m.source.filename().string() << "\"\n"
                << in.rdbuf() << "\n" << m.after;
            if (!out.flush()) ec = std::make_error_code(std::errc::io_error);
        }
        if (ec) {
            err = "mods: cannot copy " + m.source.string() + ": " + ec.message();
            return false;
        }
        result.mods++;
    }

    // Remove overlay folders this run no longer writes.
    for (const auto& e : fs::directory_iterator(out_dir, ec)) {
        std::string n = e.path().filename().string();
        if (e.is_directory() && n.rfind("unit_", 0) == 0 && !units.count(n)) fs::remove_all(e.path(), ec);
        if (!e.is_directory() || n.rfind("ovl_", 0) != 0) continue;
        if (std::find(main_options.overlay_modules.begin(), main_options.overlay_modules.end(), n) ==
            main_options.overlay_modules.end())
            fs::remove_all(e.path(), ec);
    }
    return true;
}

static std::vector<std::string> module_files(const std::string& pattern, const std::vector<std::string>& paths) {
    // FOLDER/*.EXT, in any case.
    const auto upper = [](std::string t) {
        for (char& c : t) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        return t;
    };
    const size_t star = pattern.find('*');
    std::vector<std::string> out;
    if (star == std::string::npos) return out;
    const std::string before = upper(pattern.substr(0, star)), after = upper(pattern.substr(star + 1));
    for (const std::string& p : paths) {
        const std::string u = upper(p);
        if (u.size() < before.size() + after.size() || u.compare(0, before.size(), before) != 0 ||
            u.compare(u.size() - after.size(), after.size(), after) != 0 ||
            u.find('/', before.size()) != std::string::npos)
            continue;
        out.push_back(p);
    }
    std::sort(out.begin(), out.end());
    return out;
}

bool load_modules(const ModuleFiles& where, const PsxExe& exe, const std::vector<std::string>& paths,
                  const std::function<bool(const std::string&, std::vector<uint8_t>&)>& read, ModuleSet& out, std::string& err) {
    out = ModuleSet{};
    if (!where.placed) return true;
    std::vector<std::vector<uint8_t>> files;
    for (const std::string& p : module_files(where.files, paths)) {
        files.emplace_back();
        if (read(p, files.back())) continue;
        err = "cannot read " + p;
        return false;
    }
    out.modules = find_modules(files);
    out.placed = where.placed;
    out.link = where.link;
    out.waiting = where.waiting;
    out.waiting_count = where.waiting_count;
    const size_t colon = where.names.rfind(':');
    if (colon == std::string::npos) return true;
    std::vector<uint8_t> file;
    if (!read(where.names.substr(0, colon), file)) {
        err = "cannot read " + where.names.substr(0, colon);
        return false;
    }
    out.names = listed_functions(file, where.names.substr(colon + 1), exe);
    return true;
}
