#include "garage.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <sstream>

#include "car.h"
#include "dmd.h"
#include "mr.h"
#include "psxcar.h"
#include "vram.h"

namespace nativetm::vehicles {

std::vector<GarageVehicle> garage_vehicles(const std::string& game) {
    std::vector<GarageVehicle> out;
    if (game == "tm1") {
        static const char* const cars[][2] = {
            {"sweet_tooth", "Sweet Tooth"}, {"yellow_jacket", "Yellow Jacket"}, {"darkside", "Darkside"},
            {"hammerhead", "Hammerhead"},   {"outlaw", "Outlaw"},               {"crimson_fury", "Crimson Fury"},
            {"warthog", "Warthog"},         {"mr_grimm", "Mr. Grimm"},          {"pit_viper", "Pit Viper"},
            {"thumper", "Thumper"},         {"spectre", "Spectre"},             {"road_kill", "Road Kill"}};
        static const char* const page[] = {"01", "02", "03", "11", "04", "06", "08", "09", "07", "05", "10", "12"};
        for (const auto& c : cars) {
            const std::string bio = std::string("UABIOS/SCNDB") + page[out.size()];
            out.push_back({c[0], c[1], "UADMD/CARS.DMD", "UADMD/CARS.TMS", int(out.size()), {bio + ".TIM", bio + "B.TIM"}, {}});
        }
    } else if (game == "tm2") {
        static const char* const cars[][3] = {
            {"axel", "Axel", "AX"},          {"grasshopper", "Grasshopper", "PV"}, {"hammerhead", "Hammerhead", "HH"},
            {"mr_grimm", "Mr. Grimm", "MG"}, {"mr_slam", "Mr. Slam", "FL"},        {"outlaw_2", "Outlaw 2", "OT"},
            {"roadkill", "Roadkill", "RK"},  {"shadow", "Shadow", "HS"},           {"spectre", "Spectre", "SP"},
            {"thumper", "Thumper", "TH"},    {"twister", "Twister", "IR"},         {"warthog", "Warthog", "WH"},
            {"sweet_tooth", "Sweet Tooth", "ST"}, {"minion", "Minion", "MN"},      {"dark_tooth", "Dark Tooth", "BB"}};
        for (const auto& c : cars) {
            const std::string code = c[2];
            out.push_back({c[0], c[1], "DMD/" + code + ".DMD", "TMS/" + code + ".TMS", 0, {}, {}});
            if (code != "BB") out.back().bios.push_back("BIOS/" + code + "INFO.TIM");  // Dark Tooth has none
        }
    } else if (game == "tm3") {
        static const char* const cars[][3] = {
            {"auger", "Auger", "AUGER"},          {"axel", "Axel", "AXEL"},
            {"club_kid", "Club Kid", "CLUBKID"},  {"firestarter", "Firestarter", "FIRE"},
            {"flower_power", "Flower Power", "FPOWER"}, {"hammerhead", "Hammerhead", "HAMMER"},
            {"mr_grimm", "Mr. Grimm", "GRIMM"},   {"outlaw", "Outlaw", "OUTLAW"},
            {"roadkill", "Roadkill", "RDKILL"},   {"spectre", "Spectre", "SPECTRE"},
            {"thumper", "Thumper", "THUMPER"},    {"warthog", "Warthog", "WARTHOG"},
            {"sweet_tooth", "Sweet Tooth", "SWEET"}, {"minion", "Minion", "MINION"},
            {"darkside", "Darkside", "DARKSIDE"}, {"primeval", "Primeval", "PRIMEVAL"}};
        for (const auto& c : cars) {
            const std::string file = c[2];
            out.push_back({c[0], c[1], "CARS/" + file + ".CAR", "", 0, {}, {"CARS/" + file + ".CAR"}});
            if (file != "DARKSIDE" && file != "PRIMEVAL") out.back().bios.push_back("MENU/I" + file + ".TIM");  // the bosses have none
        }
    } else if (game == "tm4") {
        static const char* const cars[][3] = {
            {"sweet_tooth", "Sweet Tooth", "STOOTH"}, {"orbital", "Orbital", "ORBITAL"},
            {"pizza_boy", "Pizza Boy", "PIZZA"},      {"capt_grimm", "Capt. Grimm", "PIRATE"},
            {"calypso", "Calypso", "CALYPSO"},        {"quatro", "Quatro", "QUATRO"},
            {"goggle_eyes", "Goggle Eyes", "GOGGLE"}, {"meter_maid", "Meter Maid", "MAID"},
            {"gen_warthog", "Gen. Warthog", "TANK"},  {"microblast", "Microblast", "TOY"},
            {"trash_man", "Trash Man", "TRASH"},      {"the_joneses", "The Joneses", "WAGON"},
            {"drag_queen", "Drag Queen", "DRAG"},     {"mr_zombie", "Mr. Zombie", "ZOMBIE"},
            {"crusher", "Crusher", "CRUSHER"},        {"moon_buggy", "Moon Buggy", "MOON"},
            {"rc_car", "RC Car", "RCCAR"},            {"super_auger", "Super Auger", "AUGER"},
            {"super_axel", "Super Axel", "AXEL"},     {"super_thumper", "Super Thumper", "THUMP"},
            {"super_slamm", "Super Slamm", "SLAM"},   {"minion", "Minion", "MINION"}};
        for (const auto& c : cars) {
            const std::string file = c[2];
            out.push_back({c[0], c[1], "DATA/" + file + ".MR", "", 0, {"DATA/MENU/" + file + ".TIM"}, {"DATA/" + file + ".MR"}});
        }
        // The bodies players build their own cars from.
        static const char* const bodies[][3] = {
            {"custom_small", "Custom small car", "SMA"},   {"custom_medium", "Custom medium car", "MEDA"},
            {"custom_large", "Custom large car", "LRGA"},  {"custom_suv", "Custom SUV", "SUVA"},
            {"custom_van", "Custom van", "VANA"},          {"custom_caddy", "Custom caddy", "CADA"},
            {"custom_diablo", "Custom diablo", "DIABA"},   {"custom_mini", "Custom mini", "MINIA"},
            {"custom_vette", "Custom vette", "VETTA"}};
        for (const auto& c : bodies) {
            const std::string file = std::string("DATA/") + c[2] + ".MR";
            out.push_back({c[0], c[1], file, "", 0, {}, {file}});
        }
    } else if (game == "smallbrawl") {
        static const char* const cars[][4] = {
            {"axel", "Axel", "AX", "AXEL"},             {"crimson_fury", "Crimson Fury", "CF", "CRMS"}, {"darkside", "Darkside", "DS", "DARK"},
            {"hammerhead", "Hammerhead", "HH", "HAMR"}, {"mime", "Mime", "MM", "MIME"},                 {"mr_grimm", "Mr. Grimm", "MG", "GRIM"},
            {"slam", "Slam", "MS", "SLAM"},             {"outlaw", "Outlaw", "OL", "OTLW"},             {"piecemeal", "Piecemeal", "PM", "PIEC"},
            {"shadow", "Shadow", "SH", "SHDW"},         {"spectre", "Spectre", "SP", "SPCT"},           {"sweet_tooth", "Sweet Tooth", "ST", "SWET"},
            {"thumper", "Thumper", "TP", "THMP"},       {"trapper", "Trapper", "TR", "TRAP"},           {"twister", "Twister", "TW", "TWIS"},
            {"warthog", "Warthog", "WH", "WART"},       {"boss_piecemeal", "Boss Piecemeal", "PB", "PIEC"},
            {"boss_trapper", "Boss Trapper", "TB", "TRAP"}};
        for (const auto& c : cars) {
            const std::string code = c[2];
            out.push_back({c[0], c[1], "CAR/" + code + ".PSX", "", 0, {}, {"SNDVH/" + std::string(c[3]) + ".VH", "SNDVB/" + std::string(c[3]) + ".VB"}});
            if (code != "PB" && code != "TB") out.back().bios.push_back("SHL/CARI/" + code + "INFO.TIM");
        }
    }
    return out;
}

bool is_boss(const std::string& game, const std::string& vehicle) {
    static const std::map<std::string, std::vector<std::string>> bosses = {
        {"tm2", {"minion", "dark_tooth"}},
        {"tm3", {"minion", "darkside", "primeval"}},
        {"tm4", {"crusher", "moon_buggy", "rc_car", "super_auger", "super_axel", "super_thumper", "super_slamm", "minion"}},
        {"smallbrawl", {"boss_trapper", "boss_piecemeal"}}};
    const auto found = bosses.find(game);
    return found != bosses.end() && std::find(found->second.begin(), found->second.end(), vehicle) != found->second.end();
}

namespace {
std::string trimmed(std::string s) {
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (!s.empty() && space(s.back())) s.pop_back();
    size_t i = 0;
    while (i < s.size() && space(s[i])) ++i;
    return s.substr(i);
}

std::map<std::string, long long> changes(const std::string& text) {
    std::map<std::string, long long> out;
    std::istringstream in(text);
    std::string line, group;
    while (std::getline(in, line)) {
        line = trimmed(line.substr(0, line.find('#')));
        if (line.size() > 1 && line.front() == '[' && line.back() == ']') {
            group = trimmed(line.substr(1, line.size() - 2));
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string number = trimmed(line.substr(eq + 1));
        char* end = nullptr;
        const long long v = std::strtoll(number.c_str(), &end, 10);
        if (number.empty() || *end) continue;
        out[group + "." + trimmed(line.substr(0, eq))] = v;
    }
    return out;
}

}  // namespace

std::string stat_label(std::string key) {
    std::replace(key.begin(), key.end(), '_', ' ');
    if (!key.empty() && key[0] >= 'a' && key[0] <= 'z') key[0] = char(key[0] - 'a' + 'A');
    return key;
}

std::vector<GarageStat> garage_stats(const std::string& vehicle, const std::vector<NamedNumber>& originals,
                                     const std::string& stats_file) {
    const auto changed = changes(stats_file);
    const auto now = [&](const NamedNumber& n) {
        const auto it = changed.find(n.name);
        return it == changed.end() ? n.value : it->second;
    };
    std::map<std::string, long long> highest;  // per kind of stat, over the vehicles
    for (const NamedNumber& n : originals) {
        const size_t dot = n.name.find('.');
        if (dot == std::string::npos) continue;
        long long& h = highest[n.name.substr(dot)];
        h = std::max({h, n.value, now(n)});
    }
    std::vector<GarageStat> out;
    for (const NamedNumber& n : originals) {
        const size_t dot = n.name.find('.');
        if (dot == std::string::npos || n.name.substr(0, dot) != vehicle) continue;
        if (!out.empty() && out.back().name == n.name) continue;  // kept in several places
        GarageStat s;
        s.name = n.name;
        s.label = stat_label(n.name.substr(dot + 1));
        s.original = n.value;
        s.low = n.value >= 0 ? std::max(0LL, n.low) : n.low;
        s.high = n.high;
        s.value = now(n);
        const long long top = highest[n.name.substr(dot)];
        s.share = top > 0 ? std::clamp(float(double(s.value) / double(top)), 0.f, 1.f) : 0.f;
        out.push_back(std::move(s));
    }
    return out;
}

int changed_numbers(const std::vector<NamedNumber>& originals, const std::string& stats_file) {
    const auto changed = changes(stats_file);
    int n = 0;
    std::string last;
    for (const NamedNumber& o : originals) {
        const auto it = changed.find(o.name);
        if (o.name != last && it != changed.end() && it->second != o.value) ++n;
        last = o.name;
    }
    return n;
}

std::string with_number(const std::string& stats_file, const std::string& name, long long value, long long original) {
    const size_t dot = name.find('.');
    const std::string group = name.substr(0, dot), key = name.substr(dot + 1);
    const std::string line = (value == original ? "#" : "") + key + " = " + std::to_string(value);
    std::vector<std::string> lines;
    std::istringstream in(stats_file);
    for (std::string l; std::getline(in, l);) lines.push_back(l);
    // The last live line for it counts, as when the file is read; failing
    // that, one with a # in front; failing that, the end of its group.
    long live = -1, off = -1, end = -1;
    std::string at;
    for (size_t i = 0; i < lines.size(); ++i) {
        std::string l = trimmed(lines[i]);
        if (l.size() > 1 && l.front() == '[' && l.find(']') != std::string::npos) at = trimmed(l.substr(1, l.find(']') - 1));
        if (at != group) continue;
        if (!l.empty()) end = long(i);
        const bool note = !l.empty() && l[0] == '#';
        if (note) l = trimmed(l.substr(1));
        const size_t eq = l.find('=');
        if (eq == std::string::npos || trimmed(l.substr(0, eq)) != key) continue;
        (note ? off : live) = long(i);
    }
    const long where = live >= 0 ? live : off;
    if (where >= 0) {
        const std::string was = lines[size_t(where)];
        const size_t note = was.find('#', was.find('='));  // keep a note written after the number
        lines[size_t(where)] = line + (note == std::string::npos ? "" : "  " + trimmed(was.substr(note)));
    } else if (end >= 0) {
        lines.insert(lines.begin() + end + 1, line);
    } else {
        if (!lines.empty() && !trimmed(lines.back()).empty()) lines.push_back("");
        lines.push_back("[" + group + "]");
        lines.push_back(line);
    }
    std::string out;
    for (const std::string& l : lines) out += l + "\n";
    return out;
}

std::string stats_template(const std::vector<NamedNumber>& originals) {
    std::string out = "# Remove the # in front of a line and change its number.\n", group, last;
    for (const NamedNumber& n : originals) {
        const size_t dot = n.name.find('.');
        if (dot == std::string::npos || n.name == last) continue;
        if (n.name.substr(0, dot) != group) out += "\n[" + (group = n.name.substr(0, dot)) + "]\n";
        out += "#" + n.name.substr(dot + 1) + " = " + std::to_string(n.value) + "\n";
        last = n.name;
    }
    return out;
}

bool read_page(const std::vector<uint8_t>& tim, Page& out) {
    const Bytes b{tim};
    const uint32_t flags = b.u32(4), kind = flags & 7;
    if (b.u32(0) != 0x10 || kind > 2) return false;
    size_t o = 8, palette = 0;
    if (flags & 8) {
        palette = o + 12;
        o += b.u32(o);
    }
    if (kind != 2 && (!palette || !b.has(palette, kind == 0 ? 32 : 512))) return false;
    const size_t w = b.u16(o + 8), h = b.u16(o + 10), per = kind == 0 ? 4 : kind == 1 ? 2 : 1;
    if (!w || !h || w > 1024 || h > 512 || !b.has(o + 12, w * h * 2)) return false;
    out.width = int(w * per);
    out.height = int(h);
    out.pixels.resize(w * per * h);
    for (size_t i = 0; i < out.pixels.size(); ++i) {
        uint16_t c = b.u16(o + 12 + i / per * 2);
        if (per > 1) c = b.u16(palette + size_t(texel_of(c, int(i % per), int(16 / per))) * 2);
        out.pixels[i] = colour15(c) | 0xFF000000u;  // clear is black here
    }
    return true;
}

bool load_garage_car(const GarageVehicle& which, const std::function<bool(const std::string&, std::vector<uint8_t>&)>& read,
                     Vehicle& out, std::string& err) {
    std::vector<uint8_t> model, textures;
    if (!read(which.model, model)) {
        err = "the disc has no " + which.model;
        return false;
    }
    const auto ends = [&](const char* with) {
        const std::string end = with;
        return which.model.size() > end.size() && which.model.compare(which.model.size() - end.size(), end.size(), end) == 0;
    };
    if (ends(".CAR")) return read_car(model, out, err);
    if (ends(".MR")) return read_mr_car(model, out, err);
    if (ends(".PSX")) return read_psx_car(model, out, err);
    read(which.textures, textures);  // without them it is drawn plain
    return read_dmd(model, textures, which.index, out, err);
}

std::vector<Sound> garage_sounds(const GarageVehicle& which,
                                 const std::function<bool(const std::string&, std::vector<uint8_t>&)>& read) {
    std::vector<Sound> out;
    std::vector<uint8_t> bank, body;
    if (which.sounds.empty() || !read(which.sounds[0], bank)) return out;
    if (which.sounds.size() > 1) {
        if (read(which.sounds[1], body)) read_vh(bank, body, out);
        return out;
    }
    MrNode root;
    if (read_mr(bank, root)) {
        if (const std::vector<uint8_t>* vab = root.value("car.vab")) read_vab(*vab, 0, out);
    } else {
        read_vab(bank, Bytes{bank}.u32(20), out);  // the last part of a .CAR
    }
    return out;
}

}  // namespace nativetm::vehicles
