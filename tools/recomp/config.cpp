#include "config.h"

#include <cstring>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "disc.h"

namespace fs = std::filesystem;

namespace {

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string strip_comment(const std::string& line) {
    bool in_string = false;
    for (size_t i = 0; i < line.size(); ++i) {
        if (line[i] == '"') in_string = !in_string;
        if (line[i] == '#' && !in_string) return line.substr(0, i);
    }
    return line;
}

bool parse_int(const std::string& text, uint32_t& out) {
    std::string t = trim(text);
    if (t.empty()) return false;
    try {
        size_t used = 0;
        unsigned long long v = std::stoull(t, &used, 0);
        if (used != t.size() || v > 0xFFFFFFFFull) return false;
        out = static_cast<uint32_t>(v);
        return true;
    } catch (...) {
        return false;
    }
}

bool parse_string(const std::string& text, std::string& out) {
    std::string t = trim(text);
    if (t.size() < 2 || t.front() != '"' || t.back() != '"') return false;
    out = t.substr(1, t.size() - 2);
    return true;
}

bool parse_list(const std::string& text, std::vector<uint32_t>& out) {
    std::string t = trim(text);
    if (t.size() < 2 || t.front() != '[' || t.back() != ']') return false;
    out.clear();
    std::stringstream ss(t.substr(1, t.size() - 2));
    std::string item;
    while (std::getline(ss, item, ',')) {
        if (trim(item).empty()) continue;
        uint32_t v;
        if (!parse_int(item, v)) return false;
        out.push_back(v);
    }
    return true;
}

bool parse_code_files(const std::string& text, std::vector<CodeFile>& out) {
    std::string t = trim(text);
    if (t.size() < 2 || t.front() != '[' || t.back() != ']') return false;
    out.clear();
    std::stringstream ss(t.substr(1, t.size() - 2));
    std::string item, one;
    while (std::getline(ss, item, ',')) {
        if (trim(item).empty()) continue;
        if (!parse_string(trim(item), one)) return false;
        const size_t gap = one.find(' ');
        CodeFile f;
        if (gap == std::string::npos || !parse_int(one.substr(0, gap), f.at) || f.at % 4) return false;
        f.file = trim(one.substr(gap));
        if (f.file.empty()) return false;
        out.push_back(f);
    }
    return true;
}

}  // namespace

static bool parse_signed(const std::string& s, int32_t& out) {
    uint32_t n = 0;
    const bool below = !s.empty() && s[0] == '-';
    if (!parse_int(below ? s.substr(1) : s, n)) return false;
    out = below ? -int32_t(n) : int32_t(n);
    return true;
}

std::string packets_place(const std::string& s) {
    const bool reg = s.size() >= 2 && s[0] == 'a' && s[1] >= '0' && s[1] <= '3';
    if (!reg) {
        uint32_t at = 0;
        return parse_int(s, at) && at >= 0x80000000u ? s + "u" : std::string();
    }
    const std::string base = "ctx->" + s.substr(0, 2);
    if (s.size() == 2) return base;
    uint32_t by = 0;
    return s[2] == '+' && parse_int(s.substr(3), by) ? base + " + " + std::to_string(by) + "u" : std::string();
}

void forget_addresses(RecompConfig& cfg) {
    RecompConfig kept;
    kept.name = cfg.name;
    kept.extracted_dir = cfg.extracted_dir;
    kept.exe_path = cfg.exe_path;
    kept.output_dir = cfg.output_dir;
    kept.cpu_speed = cfg.cpu_speed;
    cfg = kept;
}

bool load_config(const std::string& path, RecompConfig& out, std::string& err) {
    std::ifstream f(path);
    if (!f) {
        err = "cannot open config " + path;
        return false;
    }
    fs::path base = fs::path(path).parent_path();
    auto resolve = [&](const std::string& p) { return (base / fs::path(p)).lexically_normal().string(); };
    out = RecompConfig{};
    std::string executable;
    std::string section;
    std::string line;
    int line_no = 0;
    while (std::getline(f, line)) {
        ++line_no;
        std::string t = trim(strip_comment(line));
        if (t.empty()) continue;
        auto where = [&]() { return path + ":" + std::to_string(line_no) + ": "; };
        if (t.front() == '[' && t.back() == ']' && t.find('=') == std::string::npos) {
            section = trim(t.substr(1, t.size() - 2));
            continue;
        }
        size_t eq = t.find('=');
        if (eq == std::string::npos) {
            err = where() + "expected key = value";
            return false;
        }
        std::string key = section + "." + trim(t.substr(0, eq));
        std::string value = trim(t.substr(eq + 1));
        // Lists may continue over several lines until the closing bracket.
        while (!value.empty() && value.front() == '[' && value.back() != ']') {
            if (!std::getline(f, line)) break;
            ++line_no;
            value += " " + trim(strip_comment(line));
        }
        bool ok = true;
        std::string s;
        if (key == "game.name") ok = parse_string(value, out.name);
        else if (key == "game.extracted_dir") ok = parse_string(value, s) && (out.extracted_dir = resolve(s), true);
        else if (key == "game.executable") ok = parse_string(value, executable);
        else if (key == "game.program") ok = parse_string(value, out.program) && out.program.size() == 64;
        else if (key == "output.dir") ok = parse_string(value, s) && (out.output_dir = resolve(s), true);
        else if (key == "functions.entries") ok = parse_list(value, out.entries);
        else if (key == "functions.skip") ok = parse_list(value, out.skip);
        else if (key == "patches.code") ok = parse_list(value, out.code_patches);
        else if (key == "result.over" || key == "result.winner" || key == "result.winner_1" ||
                 key == "result.winner_2") {
            const bool winner = key == "result.winner";
            uint32_t bytes = 0, addr = 0, v = 0;
            ok = parse_string(value, s) && parse_result_field(s, !winner, bytes, addr, v);
            if (ok) set_result_field(out.result, key.substr(7), bytes, addr, v);
        }
        else if (key == "overlays.files") ok = parse_code_files(value, out.overlays);
        else if (key == "modules.files") ok = parse_string(value, out.modules.files) && out.modules.files.find("*.") != std::string::npos;
        else if (key == "modules.names") ok = parse_string(value, out.modules.names) && out.modules.names.find(':') != std::string::npos;
        else if (key == "modules.link") ok = parse_int(value, out.modules.link);
        else if (key == "modules.waiting") ok = parse_int(value, out.modules.waiting);
        else if (key == "modules.waiting_count") ok = parse_int(value, out.modules.waiting_count);
        else if (key == "modules.placed") ok = parse_int(value, out.modules.placed);
        else if (key == "online.split") {
            ok = parse_string(value, s) && (out.online.split = parse_split(s)) != 0;
        }
        else if (key == "online.split_when") {
            ok = parse_string(value, s) &&
                 parse_result_field(s, true, out.online.when_bytes, out.online.when_addr, out.online.when_value);
        }
        else if (key == "online.split_other_when") {
            ok = parse_string(value, s) &&
                 parse_result_field(s, true, out.online.other_bytes, out.online.other_addr, out.online.other_value);
        }
        else if (key == "logic.source") ok = parse_string(value, s) && (out.logic_source = resolve(s), true);
        else if (key == "halved.at") ok = parse_int(value, out.imports.halved.at);
        else if (key == "halved.corners") ok = parse_int(value, out.imports.halved.corners);
        else if (key == "halved.middles") ok = parse_int(value, out.imports.halved.middles);
        else if (key == "show.car") ok = parse_int(value, out.imports.show.car);
        else if (key == "show.from") ok = parse_list(value, out.imports.show.from);
        else if (key == "show.module") ok = parse_string(value, out.imports.show.module);
        else if (key == "show.only") ok = parse_int(value, out.imports.show.only);
        else if (key == "show.list") ok = parse_string(value, out.imports.show.list) && !packets_place(out.imports.show.list).empty();
        else if (key == "show.kind") ok = parse_int(value, out.imports.show.kind);
        else if (key == "show.when") ok = parse_int(value, out.imports.show.when);
        else if (key == "show.when_value") ok = parse_int(value, out.imports.show.when_value);
        else if (key == "show.packets") ok = parse_string(value, out.imports.show.packets) && !packets_place(out.imports.show.packets).empty();
        else if (key == "show.player") ok = parse_int(value, out.imports.show.player);
        else if (key == "show.second") ok = parse_int(value, out.imports.show.second);
        else if (key == "show.size") ok = parse_signed(value, out.imports.show.size);
        else if (key == "show.up") ok = parse_signed(value, out.imports.show.up);
        else if (key == "show.z_up") ok = parse_int(value, out.imports.show.z_up);
        else if (key == "show.name_at") ok = parse_int(value, out.imports.show.name_at);
        else if (key == "show.name_in")
            ok = parse_string(value, s) && (s == "v0" || s == "v1" || s == "a0" || s == "a1" || s == "a2" || s == "a3") && (out.imports.show.name_in = s, true);
        else if (key == "show.flat_name_page") ok = parse_int(value, out.imports.show.flat_name_page);
        else if (key == "show.flat_name_corner") ok = parse_int(value, out.imports.show.flat_name_corner);
        else if (key == "show.flat_page") ok = parse_int(value, out.imports.show.flat_page);
        else if (key == "show.flat_corner") ok = parse_int(value, out.imports.show.flat_corner);
        else if (key == "ranked.menu") ok = parse_string(value, out.ranked.menu);
        else if (key == "ranked.unpacks") ok = parse_string(value, s) && (s == "yes" || s == "no") && (out.ranked.unpacks = s == "yes", true);
        else if (key == "ranked.levels") {
            ok = parse_string(value, s);
            std::istringstream names(s);
            for (std::string name; std::getline(names, name, ',');) {
                name = trim(name);
                ok = ok && !name.empty();
                out.ranked.levels.push_back(name);
            }
            ok = ok && !out.ranked.levels.empty() && out.ranked.levels.size() <= 32;
        }
        else if (key == "imports.load") ok = parse_int(value, out.imports.load);
        else if (key == "imports.textures") ok = parse_int(value, out.imports.textures);
        else if (key == "imports.computer_textures") ok = parse_int(value, out.imports.computer_textures);
        else if (key == "imports.models") ok = parse_int(value, out.imports.models);
        else if (key == "imports.computer_models") ok = parse_int(value, out.imports.computer_models);
        else if (key == "imports.special") ok = parse_int(value, out.imports.special);
        else if (key == "imports.special_computer") ok = parse_int(value, out.imports.special_computer);
        else if (key == "imports.setup") ok = parse_int(value, out.imports.setup);
        else if (key == "imports.setup_player") ok = parse_int(value, out.imports.setup_player);
        else if (key == "imports.setup_computer") ok = parse_int(value, out.imports.setup_computer);
        else if (key == "imports.drivers") ok = parse_int(value, out.imports.drivers);
        else if (key == "imports.list") ok = parse_int(value, out.imports.list);
        else if (key == "imports.roster") ok = parse_int(value, out.imports.roster);
        else if (key == "imports.cars") ok = parse_int(value, out.imports.cars);
        else if (key == "imports.car_names") ok = parse_int(value, out.imports.car_names);
        else if (key == "imports.car_count") ok = parse_int(value, out.imports.car_count);
        else if (key == "imports.find") ok = parse_int(value, out.imports.find);
        else if (key == "imports.find_name") ok = parse_int(value, out.imports.find_name);
        else if (key == "imports.match") ok = parse_int(value, out.imports.match);
        else if (key == "imports.first_player") ok = parse_int(value, out.imports.first_player);
        else if (key == "imports.computers") ok = parse_int(value, out.imports.computers);
        else if (key == "imports.computer_count") ok = parse_int(value, out.imports.computer_count);
        else if (key == "imports.first_boss") ok = parse_int(value, out.imports.first_boss);
        else if (key == "imports.body") ok = parse_int(value, out.imports.body);
        else if (key == "imports.body_player") ok = parse_int(value, out.imports.body_player);
        else if (key == "imports.body_computer") ok = parse_int(value, out.imports.body_computer);
        else if (key == "imports.level") ok = parse_int(value, out.imports.level);
        else if (key == "imports.computer_size") ok = parse_int(value, out.imports.computer_size);
        else if (key == "imports.numbers") ok = parse_int(value, out.imports.numbers);
        else if (key == "imports.first_car") ok = parse_int(value, out.imports.first_car);
        else if (key == "imports.car_size") ok = parse_int(value, out.imports.car_size);
        else if (key == "imports.take") ok = parse_int(value, out.imports.take);
        else if (key == "imports.take_computer") ok = parse_int(value, out.imports.take_computer);
        else if (key == "imports.car_copy") ok = parse_int(value, out.imports.car_copy);
        else if (key == "imports.engine") ok = parse_int(value, out.imports.engine);
        else if (key == "imports.engine_from") ok = parse_int(value, out.imports.engine_from);
        else if (key == "imports.engine_kinds") ok = parse_int(value, out.imports.engine_kinds);
        else if (key == "imports.unpacked") ok = parse_int(value, out.imports.unpacked);
        else if (key == "imports.players") ok = parse_int(value, out.imports.players);
        else if (key == "imports.kinds") ok = parse_int(value, out.imports.kinds);
        else if (key == "imports.in_menu") ok = parse_int(value, out.imports.in_menu);
        else if (key == "imports.menu_value") ok = parse_int(value, out.imports.menu_value);
        else if (key == "imports.file") ok = parse_int(value, out.imports.file);
        else if (key == "imports.loaded") ok = parse_int(value, out.imports.loaded);
        else if (key == "imports.table") ok = parse_int(value, out.imports.table);
        else if (key == "imports.count") ok = parse_int(value, out.imports.count);
        else if (key == "imports.driver") ok = parse_int(value, out.imports.driver);
        else if (key == "imports.lookup") ok = parse_int(value, out.imports.lookup);
        else if (key == "imports.record") ok = parse_int(value, out.imports.record);
        else if (key == "imports.names") ok = parse_int(value, out.imports.names);
        else if (key == "imports.listed") ok = parse_list(value, out.imports.listed);
        else if (key == "imports.named") ok = parse_list(value, out.imports.named);
        else if (key == "runtime.cpu_speed") {
            uint32_t v = 0;
            ok = parse_int(value, v) && v >= 1 && v <= 8;
            if (ok) out.cpu_speed = static_cast<int>(v);
        }
        else if (section == "stats") {
            const std::string name = key.substr(6);
            ok = parse_string(value, s);
            for (const StatDef& d : out.stats) ok = ok && d.name != name;
            // One stat can be kept in several places, listed with commas.
            std::istringstream places(s + ",");
            for (std::string place; ok && std::getline(places, place, ',');) {
                StatDef def;
                ok = parse_stat(name, place, def);
                if (ok) out.stats.push_back(def);
            }
        }
        else {
            err = where() + "unknown setting '" + key + "'";
            return false;
        }
        if (!ok) {
            err = where() + "bad value for '" + key + "': " + value;
            return false;
        }
    }
    if ((out.online.split != 0) != (out.online.when_bytes != 0)) {
        err = path + ": [online] needs both split and split_when";
        return false;
    }
    if (out.online.other_bytes != 0 && out.online.split == 0) {
        err = path + ": [online] split_other_when needs split";
        return false;
    }
    if (out.ranked.menu.empty() != out.ranked.levels.empty()) {
        err = path + ": [ranked] needs both levels and menu";
        return false;
    }
    if (!result_reader_empty(out.result) && !result_reader_complete(out.result)) {
        err = path + ": [result] needs over, and either winner or both winner_1 and winner_2";
        return false;
    }
    if (!executable.empty()) out.exe_path = (fs::path(out.extracted_dir) / executable).lexically_normal().string();
    return true;
}

bool parse_stat(const std::string& name, const std::string& text, StatDef& out) {
    size_t dots = 0;
    for (char c : name) {
        if (c == '.') ++dots;
        else if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
    }
    if (dots != 1 || name.front() == '.' || name.back() == '.') return false;
    out = StatDef{};
    out.name = name;
    const bool store = text.compare(0, 4, "set ") == 0;
    uint32_t value = 0;
    // A third word names a file on the disc: "s32 0x91DC DATA/AXEL.MR".
    std::istringstream in(text);
    std::string width, where, file, rest;
    in >> width >> where >> file;
    std::string number;  // where a file's code loads the number
    if (store && !file.empty()) {
        number = file;
        file.clear();
        if (!(in >> file)) return false;
    }
    if (in >> rest) return false;
    for (char c : file)
        if (!std::isalnum(static_cast<unsigned char>(c)) && !std::strchr("/._-", c)) return false;
    out.file = file;
    if (!file.empty() && !store) {  // an offset, not an address
        char* end = nullptr;
        const unsigned long offset = std::strtoul(where.c_str(), &end, 0);
        if (*end || offset > 0x7FFFFFFFul || !parse_result_field(width + " 0x80010000", false, out.bytes, out.addr, value))
            return false;
        out.addr = static_cast<uint32_t>(offset);
        return true;
    }
    if (!parse_result_field((store ? "u32" : width) + " " + where, false, out.bytes, out.addr, value)) return false;
    if (!store) return true;
    out.bytes = 0;
    if (file.empty()) return true;
    char* end = nullptr;
    const unsigned long offset = std::strtoul(number.c_str(), &end, 0);
    out.offset = static_cast<uint32_t>(offset);
    return !*end && offset <= 0x7FFFFFFFul && offset % 4 == 0;
}

uint32_t parse_split(const std::string& s) { return s == "top-bottom" ? 1 : s == "left-right" ? 2 : 0; }

bool result_reader_empty(const ResultReader& r) {
    return !r.over_bytes && !r.winner_bytes && !r.p1_bytes && !r.p2_bytes;
}

bool result_reader_complete(const ResultReader& r) {
    const bool split = r.p1_bytes || r.p2_bytes;
    if (!r.over_bytes) return false;
    if (r.winner_bytes) return !split;
    return r.p1_bytes && r.p2_bytes;
}

void set_result_field(ResultReader& r, const std::string& name, uint32_t bytes, uint32_t addr, uint32_t v) {
    if (name == "over") { r.over_bytes = bytes; r.over_addr = addr; r.over_value = v; }
    else if (name == "winner") { r.winner_bytes = bytes; r.winner_addr = addr; }
    else if (name == "winner_1") { r.p1_bytes = bytes; r.p1_addr = addr; r.p1_value = v; }
    else if (name == "winner_2") { r.p2_bytes = bytes; r.p2_addr = addr; r.p2_value = v; }
}

bool parse_result_field(const std::string& text, bool want_value, uint32_t& bytes, uint32_t& addr, uint32_t& value) {
    std::istringstream in(text);
    std::string width, where, eq, rest;
    if (!(in >> width >> where)) return false;
    uint32_t size = 0, sign = 0;
    if (width == "u8" || width == "s8") size = 1;
    else if (width == "u16" || width == "s16") size = 2;
    else if (width == "u32" || width == "s32") size = 4;
    else return false;
    if (width[0] == 's') sign = RECOMP_COND_SIGNED;
    bytes = size | sign;
    char* end = nullptr;
    const unsigned long a = std::strtoul(where.c_str(), &end, 0);
    if (!end || *end || a > 0xFFFFFFFFul) return false;
    addr = static_cast<uint32_t>(a);
    // Main RAM only (KUSEG, KSEG0 or KSEG1 views of the first 2 MiB), aligned.
    const uint32_t phys = addr & 0x1FFFFFFFu;
    const uint32_t segment = addr >> 29;
    if (phys >= 0x200000u || (segment != 0 && segment != 4 && segment != 5)) return false;
    if (phys < 0x10000u || addr % size) return false;
    if (want_value) {
        static const char* const ops[] = {"==", "!=", "<", "<=", ">", ">="};
        if (!(in >> eq >> rest)) return false;
        uint32_t op = 6;
        for (uint32_t i = 0; i < 6; ++i)
            if (eq == ops[i]) op = i;
        if (op == 6) return false;
        bytes |= op << RECOMP_COND_OP_SHIFT;
        const bool negative = !rest.empty() && rest[0] == '-';
        if (negative && !sign) return false;  // an unsigned size has no negative values
        const unsigned long v = std::strtoul(rest.c_str() + (negative ? 1 : 0), &end, 0);
        if (!end || *end || v > 0xFFFFFFFFul || (negative && v > 0x80000000ul)) return false;
        value = negative ? static_cast<uint32_t>(0u - static_cast<uint32_t>(v)) : static_cast<uint32_t>(v);
    }
    return !(in >> rest);
}

bool resolve_exe_path(RecompConfig& cfg, std::string& err) {
    if (!cfg.exe_path.empty()) return true;
    fs::path cnf = fs::path(cfg.extracted_dir) / "SYSTEM.CNF";
    std::ifstream f(cnf);
    if (!f) {
        err = "cannot read " + cnf.string() +
              " - run `nativetm-recomp extract <your disc> " + cfg.extracted_dir + "` first";
        return false;
    }
    std::stringstream ss;
    ss << f.rdbuf();
    std::string boot = boot_exe_from_system_cnf(ss.str());
    if (boot.empty()) {
        err = cnf.string() + " has no BOOT line; set game.executable in the config";
        return false;
    }
    cfg.exe_path = (fs::path(cfg.extracted_dir) / boot).lexically_normal().string();
    return true;
}
