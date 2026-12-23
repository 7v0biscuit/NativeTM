#include "unlocks.h"

#include <fstream>
#include <map>
#include <sstream>
#include <utility>

#include "unlocks_data.h"  // kBuiltInUnlocks: unlocks.txt, embedded at build time

namespace {
struct Unlock {
    int level, tier;
    std::string name;
};
std::map<std::pair<int, int>, Unlock> g_unlocks;  // (kind, id) -> unlock
bool g_loaded = false;

void ensure_loaded() {
    if (g_loaded) return;
    std::string err;
    parse_unlocks(kBuiltInUnlocks, err);  // checked by the tests
}
}  // namespace

bool parse_unlocks(const std::string& text, std::string& err) {
    std::map<std::pair<int, int>, Unlock> list;
    std::istringstream in(text);
    std::string line;
    int n = 0;
    while (std::getline(in, line)) {
        ++n;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        std::istringstream f(line);
        std::string level, kind, id, name;
        if (!std::getline(f, level, '\t') || !std::getline(f, kind, '\t') || !std::getline(f, id, '\t') ||
            !std::getline(f, name) || name.empty()) {
            err = "unlocks line " + std::to_string(n) + ": expected level, kind, id and name";
            return false;
        }
        const int k = kind == "icon" ? 0 : kind == "colour" ? 1 : kind == "title" ? 2 : -1;
        int lv = 0, i = 0, tier = 0;
        static const char* const ranks[] = {"bronze", "silver", "gold", "platinum", "diamond", "champion"};
        for (int r = 0; r < 6; ++r)
            if (level == ranks[r]) tier = r + 1;
        try {
            lv = tier ? 1 : std::stoi(level);
            i = std::stoi(id);
        } catch (...) {
            lv = -1;
        }
        if (k < 0 || lv < 1 || i < 0 || (i == 0 && (lv != 1 || tier)) || list.count({k, i})) {
            err = "unlocks line " + std::to_string(n) + ": bad or repeated entry";
            return false;
        }
        list[{k, i}] = {lv, tier, name};
    }
    for (int k = 0; k < 3; ++k)
        if (!list.count({k, 0})) {
            err = "the unlocks list needs id 0 of every kind";
            return false;
        }
    g_unlocks = std::move(list);
    g_loaded = true;
    return true;
}

bool load_unlocks(const std::string& path, std::string& err) {
    std::ifstream f(path);
    if (!f) {
        err = "cannot read " + path;
        return false;
    }
    std::stringstream s;
    s << f.rdbuf();
    return parse_unlocks(s.str(), err);
}

int unlock_tier(UnlockKind kind, int id) {
    ensure_loaded();
    auto it = g_unlocks.find({int(kind), id});
    return it == g_unlocks.end() ? 0 : it->second.tier;
}

int unlock_level(UnlockKind kind, int id) {
    ensure_loaded();
    auto it = g_unlocks.find({int(kind), id});
    return it == g_unlocks.end() ? -1 : it->second.level;
}

const char* unlock_name(UnlockKind kind, int id) {
    ensure_loaded();
    auto it = g_unlocks.find({int(kind), id});
    return it == g_unlocks.end() ? "" : it->second.name.c_str();
}
