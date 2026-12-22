#include "garage.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <sstream>

#include "dmd.h"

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
            out.push_back({c[0], c[1], "UADMD/CARS.DMD", "UADMD/CARS.TMS", int(out.size()), {bio + ".TIM", bio + "B.TIM"}});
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
            out.push_back({c[0], c[1], "DMD/" + code + ".DMD", "TMS/" + code + ".TMS", 0, {}});
            if (code != "BB") out.back().bios.push_back("BIOS/" + code + "INFO.TIM");  // Dark Tooth has none
        }
    }
    return out;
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

std::string label_of(std::string key) {
    std::replace(key.begin(), key.end(), '_', ' ');
    if (!key.empty() && key[0] >= 'a' && key[0] <= 'z') key[0] = char(key[0] - 'a' + 'A');
    return key;
}
}  // namespace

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
        s.label = label_of(n.name.substr(dot + 1));
        s.original = n.value;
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
    const auto u16 = [&](size_t at) { return uint32_t(tim[at]) | uint32_t(tim[at + 1]) << 8; };
    if (tim.size() < 20 || tim[0] != 0x10 || tim[4] != 2) return false;
    const uint32_t w = u16(16), h = u16(18);
    if (!w || !h || w > 1024 || h > 512 || tim.size() < 20 + size_t(w) * h * 2) return false;
    out.width = int(w);
    out.height = int(h);
    out.pixels.resize(size_t(w) * h);
    for (size_t i = 0; i < out.pixels.size(); ++i) {
        const uint32_t v = u16(20 + i * 2);
        const auto up = [](uint32_t c) { return (c & 31) << 3 | (c & 31) >> 2; };
        out.pixels[i] = 0xFF000000u | up(v >> 10) << 16 | up(v >> 5) << 8 | up(v);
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
    read(which.textures, textures);  // without them it is drawn plain
    return read_dmd(model, textures, which.index, out, err);
}

}  // namespace nativetm::vehicles
