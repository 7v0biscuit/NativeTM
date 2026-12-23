#include "imported.h"

#include "engine.h"
#include "shown.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>

#include "garage.h"
#include "mr.h"
#include "painted.h"
#include "port.h"
#include "psxcar.h"

namespace nativetm::vehicles {
namespace {

const char* const kGames[] = {"tm1", "tm2", "tm3", "tm4", "smallbrawl"};

bool find(const std::string& game, const std::string& vehicle, GarageVehicle& out) {
    if (std::find(std::begin(kGames), std::end(kGames), game) == std::end(kGames)) return false;
    for (const GarageVehicle& v : garage_vehicles(game))
        if (v.id == vehicle) {
            out = v;
            return true;
        }
    return false;
}

std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

// How long an ordinary car is in each game's own units.
float usual_length(const std::string& game) {
    return game == "tm1" ? 4000.f : game == "tm2" ? 125.f : game == "smallbrawl" ? 265.f : 300.f;
}

float length_of(const Vehicle& car) {
    Vec3 from, to;
    car.body(from, to);
    return to.y - from.y;
}

// A long car stays a long one, but no longer than the new game's levels take.
float scale_for(const std::string& from, const std::string& to, const Vehicle& car) {
    const float scale = usual_length(to) / usual_length(from), length = length_of(car);
    return length > 0 ? std::min(scale, usual_length(to) * 1.6f / length) : scale;
}

bool write(const std::filesystem::path& file, const std::vector<uint8_t>& data) {
    std::ofstream out(file, std::ios::binary);
    out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
    return bool(out);
}

// The nearest to each vehicle's own. One of the same name is that driver's.
const std::map<std::string, const char*>& nearest_specials() {
    static const std::map<std::string, const char*> table = {
        {"tm1/yellow_jacket", "sweet_tooth"}, {"tm1/darkside", "roadkill"}, {"tm1/hammerhead", "grasshopper"},
        {"tm1/outlaw", "outlaw_2"}, {"tm1/crimson_fury", "roadkill"}, {"tm1/pit_viper", "spectre"}, {"tm1/road_kill", "roadkill"},
        {"tm3/auger", "axel"}, {"tm3/club_kid", "twister"}, {"tm3/firestarter", "thumper"}, {"tm3/flower_power", "mr_grimm"},
        {"tm3/hammerhead", "grasshopper"}, {"tm3/outlaw", "outlaw_2"}, {"tm3/darkside", "grasshopper"}, {"tm3/primeval", "minion"},
        {"tm4/orbital", "outlaw_2"}, {"tm4/pizza_boy", "roadkill"}, {"tm4/capt_grimm", "mr_grimm"}, {"tm4/calypso", "minion"},
        {"tm4/quatro", "warthog"}, {"tm4/goggle_eyes", "spectre"}, {"tm4/meter_maid", "roadkill"}, {"tm4/gen_warthog", "warthog"},
        {"tm4/microblast", "warthog"}, {"tm4/trash_man", "sweet_tooth"}, {"tm4/the_joneses", "warthog"}, {"tm4/drag_queen", "spectre"},
        {"tm4/mr_zombie", "mr_grimm"}, {"tm4/crusher", "axel"}, {"tm4/moon_buggy", "outlaw_2"}, {"tm4/super_auger", "axel"},
        {"tm4/super_axel", "axel"}, {"tm4/super_thumper", "thumper"}, {"tm4/super_slamm", "grasshopper"},
        {"smallbrawl/crimson_fury", "roadkill"}, {"smallbrawl/darkside", "grasshopper"}, {"smallbrawl/hammerhead", "grasshopper"},
        {"smallbrawl/mime", "twister"}, {"smallbrawl/slam", "axel"}, {"smallbrawl/outlaw", "outlaw_2"}, {"smallbrawl/piecemeal", "sweet_tooth"},
        {"smallbrawl/shadow", "spectre"}, {"smallbrawl/trapper", "sweet_tooth"}, {"smallbrawl/boss_trapper", "sweet_tooth"},
        {"smallbrawl/boss_piecemeal", "sweet_tooth"}};
    return table;
}

// The same for Twisted Metal III.
const std::map<std::string, const char*>& nearest_specials_3() {
    static const std::map<std::string, const char*> table = {
        {"tm1/yellow_jacket", "sweet_tooth"}, {"tm1/darkside", "hammerhead"}, {"tm1/crimson_fury", "spectre"}, {"tm1/pit_viper", "firestarter"},
        {"tm1/road_kill", "roadkill"},
        {"tm2/grasshopper", "flower_power"}, {"tm2/mr_slam", "axel"}, {"tm2/outlaw_2", "outlaw"}, {"tm2/shadow", "mr_grimm"},
        {"tm2/twister", "club_kid"}, {"tm2/minion", "warthog"}, {"tm2/dark_tooth", "sweet_tooth"},
        {"tm4/orbital", "outlaw"}, {"tm4/pizza_boy", "roadkill"}, {"tm4/capt_grimm", "mr_grimm"}, {"tm4/calypso", "warthog"},
        {"tm4/quatro", "warthog"}, {"tm4/goggle_eyes", "spectre"}, {"tm4/meter_maid", "roadkill"}, {"tm4/gen_warthog", "warthog"},
        {"tm4/microblast", "warthog"}, {"tm4/trash_man", "sweet_tooth"}, {"tm4/the_joneses", "warthog"}, {"tm4/drag_queen", "spectre"},
        {"tm4/mr_zombie", "mr_grimm"}, {"tm4/crusher", "axel"}, {"tm4/moon_buggy", "outlaw"}, {"tm4/super_auger", "auger"},
        {"tm4/super_axel", "axel"}, {"tm4/super_thumper", "thumper"}, {"tm4/super_slamm", "axel"}, {"tm4/minion", "warthog"},
        {"smallbrawl/crimson_fury", "spectre"}, {"smallbrawl/darkside", "hammerhead"}, {"smallbrawl/mime", "club_kid"},
        {"smallbrawl/slam", "axel"}, {"smallbrawl/piecemeal", "sweet_tooth"}, {"smallbrawl/shadow", "mr_grimm"},
        {"smallbrawl/trapper", "sweet_tooth"}, {"smallbrawl/twister", "club_kid"}, {"smallbrawl/boss_trapper", "sweet_tooth"},
        {"smallbrawl/boss_piecemeal", "sweet_tooth"}};
    return table;
}

const std::map<std::string, const char*>& nearest_specials_4() {
    static const std::map<std::string, const char*> table = {
        {"tm1/yellow_jacket", "sweet_tooth"}, {"tm1/darkside", "calypso"},        {"tm1/hammerhead", "moon_buggy"},   {"tm1/outlaw", "rc_car"},
        {"tm1/crimson_fury", "meter_maid"},   {"tm1/warthog", "gen_warthog"},     {"tm1/mr_grimm", "mr_zombie"},      {"tm1/pit_viper", "goggle_eyes"},
        {"tm1/thumper", "super_thumper"},     {"tm1/spectre", "mr_zombie"},       {"tm1/road_kill", "pizza_boy"},     {"tm2/axel", "super_axel"},
        {"tm2/grasshopper", "drag_queen"},    {"tm2/hammerhead", "moon_buggy"},   {"tm2/mr_grimm", "mr_zombie"},      {"tm2/mr_slam", "super_axel"},
        {"tm2/outlaw_2", "rc_car"},           {"tm2/roadkill", "pizza_boy"},      {"tm2/shadow", "mr_zombie"},        {"tm2/spectre", "mr_zombie"},
        {"tm2/thumper", "super_thumper"},     {"tm2/minion", "gen_warthog"},      {"tm3/minion", "gen_warthog"},          {"tm2/twister", "the_joneses"},     {"tm2/warthog", "gen_warthog"},     {"tm2/dark_tooth", "sweet_tooth"},
        {"tm3/auger", "moon_buggy"},          {"tm3/axel", "super_axel"},         {"tm3/club_kid", "quatro"},         {"tm3/firestarter", "drag_queen"},
        {"tm3/flower_power", "goggle_eyes"},  {"tm3/mr_grimm", "mr_zombie"},      {"tm3/hammerhead", "moon_buggy"},   {"tm3/outlaw", "rc_car"},
        {"tm3/roadkill", "pizza_boy"},        {"tm3/spectre", "mr_zombie"},       {"tm3/thumper", "super_thumper"},   {"tm3/warthog", "gen_warthog"},
        {"tm3/darkside", "calypso"},          {"tm3/primeval", "calypso"},        {"smallbrawl/axel", "super_axel"},  {"smallbrawl/crimson_fury", "meter_maid"},
        {"smallbrawl/darkside", "calypso"},   {"smallbrawl/hammerhead", "moon_buggy"}, {"smallbrawl/mime", "quatro"}, {"smallbrawl/mr_grimm", "mr_zombie"},
        {"smallbrawl/slam", "super_axel"},    {"smallbrawl/outlaw", "rc_car"},    {"smallbrawl/piecemeal", "sweet_tooth"}, {"smallbrawl/shadow", "mr_zombie"},
        {"smallbrawl/spectre", "mr_zombie"},  {"smallbrawl/thumper", "super_thumper"}, {"smallbrawl/trapper", "the_joneses"}, {"smallbrawl/twister", "the_joneses"},
        {"smallbrawl/warthog", "gen_warthog"}, {"smallbrawl/boss_trapper", "the_joneses"}, {"smallbrawl/boss_piecemeal", "sweet_tooth"}};
    return table;
}

const std::map<std::string, const char*>& nearest_specials_5() {
    static const std::map<std::string, const char*> table = {
        {"tm1/yellow_jacket", "sweet_tooth"}, {"tm1/pit_viper", "mime"}, {"tm1/road_kill", "crimson_fury"},
        {"tm2/grasshopper", "hammerhead"}, {"tm2/mr_slam", "slam"}, {"tm2/outlaw_2", "outlaw"},
        {"tm2/roadkill", "crimson_fury"}, {"tm2/minion", "warthog"}, {"tm2/dark_tooth", "sweet_tooth"},
        {"tm3/auger", "piecemeal"}, {"tm3/club_kid", "mime"}, {"tm3/firestarter", "thumper"},
        {"tm3/flower_power", "mr_grimm"}, {"tm3/primeval", "warthog"}, {"tm3/minion", "warthog"},
        {"tm3/roadkill", "crimson_fury"},
        {"tm4/orbital", "outlaw"}, {"tm4/pizza_boy", "crimson_fury"}, {"tm4/capt_grimm", "mr_grimm"},
        {"tm4/calypso", "warthog"}, {"tm4/quatro", "mime"}, {"tm4/goggle_eyes", "spectre"},
        {"tm4/meter_maid", "crimson_fury"}, {"tm4/gen_warthog", "warthog"}, {"tm4/microblast", "warthog"},
        {"tm4/trash_man", "trapper"}, {"tm4/the_joneses", "twister"}, {"tm4/drag_queen", "thumper"},
        {"tm4/mr_zombie", "shadow"}, {"tm4/crusher", "piecemeal"}, {"tm4/moon_buggy", "outlaw"},
        {"tm4/super_auger", "piecemeal"}, {"tm4/super_axel", "axel"}, {"tm4/super_thumper", "thumper"},
        {"tm4/super_slamm", "slam"}, {"tm4/rc_car", "outlaw"},
        {"smallbrawl/boss_trapper", "trapper"}, {"smallbrawl/boss_piecemeal", "piecemeal"}};
    return table;
}

// And for the first, by vehicle: they are alike in every game that has them.
const std::map<std::string, const char*>& nearest_specials_1() {
    static const std::map<std::string, const char*> table = {
        {"axel", "hammerhead"}, {"grasshopper", "pit_viper"}, {"mr_slam", "hammerhead"}, {"outlaw_2", "outlaw"},
        {"roadkill", "road_kill"}, {"shadow", "spectre"}, {"twister", "crimson_fury"}, {"minion", "warthog"},
        {"dark_tooth", "sweet_tooth"}, {"auger", "hammerhead"}, {"club_kid", "crimson_fury"}, {"firestarter", "thumper"},
        {"flower_power", "pit_viper"}, {"primeval", "mr_grimm"}, {"orbital", "outlaw"}, {"pizza_boy", "road_kill"},
        {"capt_grimm", "mr_grimm"}, {"calypso", "warthog"}, {"quatro", "crimson_fury"}, {"goggle_eyes", "pit_viper"},
        {"meter_maid", "road_kill"}, {"gen_warthog", "warthog"}, {"microblast", "warthog"}, {"trash_man", "sweet_tooth"},
        {"the_joneses", "yellow_jacket"}, {"drag_queen", "thumper"}, {"mr_zombie", "spectre"}, {"crusher", "hammerhead"},
        {"moon_buggy", "outlaw"}, {"super_auger", "hammerhead"}, {"super_axel", "hammerhead"}, {"super_thumper", "thumper"},
        {"super_slamm", "hammerhead"}, {"rc_car", "outlaw"}, {"mime", "yellow_jacket"}, {"slam", "hammerhead"},
        {"piecemeal", "sweet_tooth"}, {"trapper", "yellow_jacket"}, {"boss_trapper", "yellow_jacket"},
        {"boss_piecemeal", "sweet_tooth"}};
    return table;
}

const Special* find_special(const std::string& game, const std::string& id) {
    for (const Special& s : import_specials(game))
        if (id == s.id) return &s;
    return nullptr;
}
bool known_special(const std::string& id) {
    for (const char* game : kGames)
        if (find_special(game, id)) return true;
    return false;
}

}  // namespace

const std::vector<Special>& import_specials(const std::string& game) {
    // Hammerhead's, Mr. Slam's and Shadow's only work from their own cars.
    static const std::vector<Special> two = {
        {"sweet_tooth", "Sweet Tooth's napalm", 0x10}, {"outlaw_2", "Outlaw 2's lightning", 0x30}, {"warthog", "Warthog's rockets", 0x40},
        {"mr_grimm", "Mr. Grimm's soul", 0x50}, {"grasshopper", "Grasshopper's leap", 0x60}, {"thumper", "Thumper's flames", 0x70},
        {"spectre", "Spectre's homing missile", 0x80}, {"roadkill", "Roadkill's blades", 0x90}, {"twister", "Twister's whirlwind", 0xA0},
        {"axel", "Axel's shockwave", 0xB0}, {"minion", "Minion's missiles", 0xE0}};
    static const std::vector<Special> three = {
        {"auger", "Auger's drill", 0},           {"axel", "Axel's shockwave", 1},      {"club_kid", "Club Kid's special", 2},
        {"firestarter", "Firestarter's flames", 3}, {"flower_power", "Flower Power's special", 4}, {"mr_grimm", "Mr. Grimm's special", 5},
        {"hammerhead", "Hammerhead's special", 6}, {"outlaw", "Outlaw's lightning", 8},  {"roadkill", "Roadkill's special", 9},
        {"spectre", "Spectre's missile", 10},    {"sweet_tooth", "Sweet Tooth's special", 11}, {"thumper", "Thumper's special", 12},
        {"warthog", "Warthog's missiles", 13}};
    // The code isn't used: a car's special is in its file.
    static const std::vector<Special> four = {
        {"orbital", "Orbital's Teleorb", 0},      {"meter_maid", "Meter Maid's Energy Ray", 1}, {"quatro", "Quatro's Microwave", 2},
        {"super_thumper", "Super Thumper's Megafire", 3}, {"drag_queen", "Drag Queen's Flames", 4}, {"goggle_eyes", "Goggle Eyes' Greentox", 5},
        {"the_joneses", "The Joneses' Hornets", 6}, {"pizza_boy", "Pizza Boy's Blades", 7},     {"mr_zombie", "Mr. Zombie's Zombie", 8},
        {"super_axel", "Super Axel's Supernova", 9}, {"rc_car", "R/C Car's Ray Gun", 10},       {"moon_buggy", "Moon Buggy's Quasars", 11},
        {"calypso", "Calypso's Nuke", 12},        {"gen_warthog", "Gen. Warthog's Ion Blast", 13}, {"sweet_tooth", "Sweet Tooth's Henchmen", 14}};
    static const std::vector<Special> small = {
        {"axel", "Axel's special", 0},           {"crimson_fury", "Crimson Fury's special", 1}, {"darkside", "Darkside's special", 2},
        {"hammerhead", "Hammerhead's special", 3}, {"mime", "Mime's special", 4},             {"mr_grimm", "Mr. Grimm's special", 5},
        {"slam", "Slam's special", 6},           {"outlaw", "Outlaw's special", 7},           {"piecemeal", "Piecemeal's special", 8},
        {"shadow", "Shadow's special", 9},      {"spectre", "Spectre's special", 10},        {"sweet_tooth", "Sweet Tooth's special", 11},
        {"thumper", "Thumper's special", 12},    {"trapper", "Trapper's special", 13},        {"twister", "Twister's special", 14},
        {"warthog", "Warthog's special", 15}};
    // Numbered as the cars are in a level.
    static const std::vector<Special> one = {
        {"sweet_tooth", "Sweet Tooth's special", 10}, {"yellow_jacket", "Yellow Jacket's special", 20}, {"darkside", "Darkside's special", 30},
        {"hammerhead", "Hammerhead's special", 40},   {"outlaw", "Outlaw's special", 50},               {"crimson_fury", "Crimson Fury's special", 60},
        {"warthog", "Warthog's special", 70},         {"mr_grimm", "Mr. Grimm's special", 80},          {"pit_viper", "Pit Viper's special", 90},
        {"thumper", "Thumper's special", 100},        {"spectre", "Spectre's special", 110},            {"road_kill", "Road Kill's special", 120}};
    static const std::vector<Special> none;
    return game == "tm1" ? one : game == "tm2" ? two : game == "tm3" ? three : game == "tm4" ? four : game == "smallbrawl" ? small : none;
}

const Special* special_of(const Import& which, const std::string& game) {
    if (const Special* s = find_special(game, which.special)) return s;
    if (const Special* s = find_special(game, which.vehicle)) return s;
    const auto& table = game == "tm1" ? nearest_specials_1() : game == "tm3" ? nearest_specials_3() : game == "tm4" ? nearest_specials_4()
                        : game == "smallbrawl" ? nearest_specials_5() : nearest_specials();
    const auto near = table.find(game == "tm1" ? which.vehicle : which.game + "/" + which.vehicle);
    return find_special(game, near != table.end() ? near->second : game == "tm1" ? "road_kill" : game == "smallbrawl" ? "crimson_fury" : "roadkill");
}

bool takes_imports(const std::string& game) {
    return std::find(std::begin(kGames), std::end(kGames), game) != std::end(kGames);
}

std::vector<Import> parse_imports(const std::string& text) {
    std::vector<Import> out;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        const std::string t = trim(line.substr(0, line.find('#')));
        const size_t eq = t.find('=');
        const std::string name = trim(t.substr(0, eq)), who = eq == std::string::npos ? "" : trim(t.substr(eq + 1));
        const size_t slash = name.find('/'), dot = name.find('.');
        if (slash == std::string::npos) continue;
        if (dot != std::string::npos) {
            if (name.substr(dot + 1) == "special") {
                for (Import& i : out)
                    if (i.game + "/" + i.vehicle == name.substr(0, dot) && known_special(who)) i.special = who;
                continue;
            }
            char* end = nullptr;
            const long long value = std::strtoll(who.c_str(), &end, 10);
            for (Import& i : out)
                if (!who.empty() && !*end && dot + 1 < name.size() && i.game + "/" + i.vehicle == name.substr(0, dot))
                    i.numbers.push_back({name.substr(dot + 1), value});
            continue;
        }
        Import i{name.substr(0, slash), name.substr(slash + 1), Driver::nobody, {}, {}};
        GarageVehicle v;
        if (!find(i.game, i.vehicle, v)) continue;
        out.push_back(i);
        set_driver(out, out.size() - 1,
                   who == "1" ? Driver::player1 : who == "2" ? Driver::player2 : who == "computer" ? Driver::computer : Driver::nobody);
    }
    return out;
}

bool any_vehicle(const std::string& text) {
    std::istringstream in(text);
    bool any = false;
    for (std::string line; std::getline(in, line);) {
        const std::string t = trim(line.substr(0, line.find('#')));
        const size_t eq = t.find('=');
        if (eq != std::string::npos && trim(t.substr(0, eq)) == "computer") any = trim(t.substr(eq + 1)) == "any";
    }
    return any;
}

std::string imports_text(const std::vector<Import>& list, bool any) {
    static const char* const who[] = {"", "1", "2", "computer"};
    std::string out = "# Vehicles from the other games, and who drives each: 1, 2, computer or nobody.\n";
    if (any) out += "computer = any\n";
    for (const Import& i : list) {
        const std::string name = i.game + "/" + i.vehicle;
        out += name + " = " + who[int(i.driver)] + "\n";
        if (!i.special.empty()) out += name + ".special = " + i.special + "\n";
        for (const auto& n : i.numbers) out += name + "." + n.first + " = " + std::to_string(n.second) + "\n";
    }
    return out;
}

bool add_import(std::vector<Import>& list, const std::string& game, const std::string& vehicle) {
    bool taken[2] = {false, false};
    for (const Import& i : list) {
        if (i.game == game && i.vehicle == vehicle) return false;
        if (i.driver == Driver::player1) taken[0] = true;
        if (i.driver == Driver::player2) taken[1] = true;
    }
    list.push_back({game, vehicle, !taken[0] ? Driver::player1 : !taken[1] ? Driver::player2 : Driver::computer, {}, {}});
    return true;
}

namespace {

// The game's bosses: whose vehicle, the game's own number for that car where
// it has one, and the files the car is loaded from.
struct Boss {
    const char* id;
    int code;
    std::vector<std::string> files;
};
const std::vector<Boss>& bosses_of(const std::string& game) {
    static const std::vector<Boss> two = {{"minion", 13, {"MN.DMD", "MN.TMS"}}, {"dark_tooth", 14, {"BB.DMD", "BB.TMS"}}};
    static const std::vector<Boss> three = {{"minion", 7, {"7.CAR"}}, {"darkside", 14, {"14.CAR"}}, {"primeval", 15, {"15.CAR"}}};
    static const std::vector<Boss> four = {{"crusher", -1, {"CRUSHER.MR"}},   {"moon_buggy", -1, {"MOON.MR"}},     {"rc_car", -1, {"RCCAR.MR"}},
                                           {"super_auger", -1, {"AUGER.MR"}}, {"super_axel", -1, {"AXEL.MR"}},     {"super_thumper", -1, {"THUMP.MR"}},
                                           {"super_slamm", -1, {"SLAM.MR"}},  {"minion", -1, {"MINION.MR"}}};
    static const std::vector<Boss> small = {{"boss_trapper", -1, {"TB.PSX"}}, {"boss_piecemeal", -1, {"PB.PSX", "PBG.PSX"}}};
    static const std::vector<Boss> one = {{"minion", -1, {"MINION"}}};
    static const std::vector<Boss> none;
    return game == "tm1" ? one : game == "tm2" ? two : game == "tm3" ? three : game == "tm4" ? four : game == "smallbrawl" ? small : none;
}

// Numbers that come out the same on every PC.
struct Dice {
    uint32_t state;
    size_t below(size_t n) {
        state += 0x9E3779B9u;
        uint32_t z = state;
        z = (z ^ z >> 16) * 0x85EBCA6Bu;
        z = (z ^ z >> 13) * 0xC2B2AE35u;
        return size_t((z ^ z >> 16) % uint32_t(n));
    }
    void shuffle(std::vector<Import>& v) {
        for (size_t i = v.size(); i > 1; --i) std::swap(v[i - 1], v[below(i)]);
    }
};

}  // namespace

Picks pick_any(const std::string& game, const std::vector<Import>& list, const AnyVehicle& any) {
    std::vector<Import> cars, bosses;
    for (const char* from : {"tm1", "tm2", "tm3", "tm4", "smallbrawl"}) {
        if (from != game && std::find(any.games.begin(), any.games.end(), from) == any.games.end()) continue;
        for (const GarageVehicle& v : garage_vehicles(from)) {
            Import i{from, from == game ? "" : v.id, Driver::computer, {}, {}};
            for (const Import& known : list)
                if (known.game == i.game && known.vehicle == i.vehicle) i.numbers = known.numbers, i.special = known.special;
            (is_boss(from, v.id) ? bosses : cars).push_back(i);
        }
    }
    Dice dice{any.seed};
    dice.shuffle(cars);
    dice.shuffle(bosses);
    Picks out;
    for (size_t k = 0; k < 8 && k < cars.size(); ++k) out.drivers.push_back(cars[k]);
    size_t next = 0;
    for (const Boss& b : bosses_of(game))
        if (next < bosses.size()) {
            const Import& pick = bosses[next++];
            if (!pick.vehicle.empty()) out.bosses.push_back({b.id, pick});
        }
    return out;
}

void set_driver(std::vector<Import>& list, size_t which, Driver driver) {
    if (which >= list.size()) return;
    if (driver == Driver::player1 || driver == Driver::player2)
        for (Import& i : list)
            if (i.driver == driver) i.driver = Driver::nobody;
    list[which].driver = driver;
}

namespace {

struct Kind {
    long long middle = 0, low = 0, high = 0, bottom = 0, top = 0;
    int count = 0;
};
// One kind of number over a game's vehicles. The bosses don't count.
Kind kind_of(const std::string& game, const std::vector<NamedNumber>& all, const std::string& stat) {
    std::vector<long long> v;
    Kind k;
    std::string last;
    for (const NamedNumber& n : all) {
        const size_t dot = n.name.find('.');
        if (dot == std::string::npos || n.name.substr(dot + 1) != stat || n.name == last) continue;
        last = n.name;
        k.low = n.low, k.high = n.high;
        const std::string who = n.name.substr(0, dot);
        if (is_boss(game, who)) continue;
        v.push_back(n.value);
    }
    if (v.empty()) return k;
    std::sort(v.begin(), v.end());
    k.count = int(v.size());
    k.middle = v[v.size() / 2];
    k.bottom = v.front();
    k.top = v.back();
    return k;
}

}  // namespace

std::vector<GarageStat> imported_stats(const Import& which, const std::string& game, const std::vector<NamedNumber>& own_game,
                                       const std::vector<NamedNumber>& new_game) {
    // What to go by for each, first found first.
    static const std::vector<std::pair<std::string, std::vector<std::string>>> from = {
        {"armor", {"armor"}},       {"top_speed", {"top_speed", "engine_power"}}, {"acceleration", {"acceleration", "engine_power"}},
        {"braking", {"braking"}},   {"steering", {"steering"}},                   {"grip", {"grip", "grip_back"}},
        {"grip_front", {"grip_front", "grip"}}, {"grip_back", {"grip_back", "grip"}},
        {"engine_power", {"engine_power", "top_speed"}}, {"ram_damage_given", {"ram_damage_given", "ram_damage"}},
        {"ram_damage_taken", {"ram_damage_taken"}}, {"ram_damage", {"ram_damage", "ram_damage_given"}}, {"weight", {"weight"}}};
    std::vector<GarageStat> out;
    for (const auto& [stat, sources] : from) {
        const Kind to = kind_of(game, new_game, stat);
        if (!to.count) continue;
        long long value = to.middle;
        for (const std::string& s : sources) {
            const auto own = std::find_if(own_game.begin(), own_game.end(), [&](const NamedNumber& n) { return n.name == which.vehicle + "." + s; });
            const Kind k = kind_of(which.game, own_game, s);
            if (own == own_game.end() || k.middle <= 0) continue;
            value = (2 * own->value * to.middle + k.middle) / (2 * k.middle);
            break;
        }
        value = std::clamp(value, to.bottom, to.top);  // no better than the game's best, no worse than its worst
        GarageStat g;
        g.name = stat;
        g.label = stat_label(stat);
        g.low = std::max(0LL, to.low), g.high = to.high;
        g.original = g.value = std::clamp(value, g.low, g.high);
        for (const auto& n : which.numbers)
            if (n.first == stat) g.value = std::clamp(n.second, g.low, g.high);
        g.share = std::clamp(float(double(g.value) / double(std::max({1LL, to.top, g.original, g.value}))), 0.f, 1.f);
        out.push_back(g);
    }
    // A shot of its special keeps its standing too, near what the special it
    // fires does here. The games count shots differently, so a driver this
    // game has as well simply does what theirs does.
    // Twisted Metal III has one number for all the cars that fire it.
    const Special* special = game == "tm3" || game == "smallbrawl" ? nullptr : special_of(which, game);
    const auto damage_of = [](const std::vector<NamedNumber>& all, const std::string& who) {
        return std::find_if(all.begin(), all.end(), [&](const NamedNumber& n) {
            return n.name == who + ".special_damage" || n.name == who + ".special_damage_1";
        });
    };
    const auto here = special ? damage_of(new_game, special->id) : new_game.end();
    if (here != new_game.end() && here->value > 0) {
        const auto own = damage_of(own_game, which.vehicle);
        const long long middle = kind_of(which.game, own_game, own != own_game.end() ? own->name.substr(own->name.find('.') + 1) : "").middle;
        GarageStat g;
        g.name = "special_damage";
        g.label = stat_label(g.name);
        g.low = std::max(0LL, here->low), g.high = here->high;
        g.original = here->value;
        if (own != own_game.end() && own->value > 0 && middle > 0 && which.vehicle != special->id)
            g.original = std::clamp((2 * own->value * here->value + middle) / (2 * middle), (here->value + 1) / 2, here->value * 3 / 2);
        g.original = g.value = std::clamp(g.original, g.low, g.high);
        for (const auto& n : which.numbers)
            if (n.first == g.name) g.value = std::clamp(n.second, g.low, g.high);
        const Kind to = kind_of(game, new_game, g.name);
        g.share = std::clamp(float(double(g.value) / double(std::max({1LL, to.top, g.original, g.value}))), 0.f, 1.f);
        out.push_back(g);
    }
    return out;
}

namespace {

// A vehicle for Twisted Metal 2 is built on each of the game's own cars.
struct Host {
    std::string dmd_name, tms_name;
    std::vector<uint8_t> dmd, tms;
};

bool make_sorted(const Import& i, const Vehicle& car, uint32_t skin, std::vector<Host>& hosts, const Boss* boss, const std::string& game, const ReadGameFile& read,
                 const std::filesystem::path& folder, std::string& err) {
    if (hosts.empty())
        for (const GarageVehicle& v : garage_vehicles(game)) {
            Host h{std::filesystem::path(v.model).filename().string(), std::filesystem::path(v.textures).filename().string(), {}, {}};
            if (read(game, v.model, h.dmd) && read(game, v.textures, h.tms)) hosts.push_back(std::move(h));
        }
    int made = 0;
    std::error_code ec;
    for (const Host& h : hosts) {
        if (boss && h.dmd_name != boss->files[0]) continue;
        std::vector<uint8_t> dmd, tms;
        std::filesystem::remove(folder / h.dmd_name, ec);
        std::filesystem::remove(folder / h.tms_name, ec);
        if (port_to_tm2(car, scale_for(i.game, game, car), 0x4E540000u + skin, h.dmd, h.tms, dmd, tms, err) && write(folder / h.dmd_name, dmd) &&
            write(folder / h.tms_name, tms))
            ++made;
    }
    return made > 0;
}

// The same driver's car in Twisted Metal III, for how an imported one handles.
std::string driver_in_3(const std::string& vehicle) {
    static const std::map<std::string, const char*> others = {
        {"road_kill", "roadkill"}, {"outlaw_2", "outlaw"}, {"dark_tooth", "sweet_tooth"}, {"capt_grimm", "mr_grimm"}, {"gen_warthog", "warthog"},
        {"super_auger", "auger"}, {"super_axel", "axel"}, {"super_thumper", "thumper"}, {"crusher", "auger"}, {"pizza_boy", "mr_grimm"},
        {"meter_maid", "mr_grimm"}};
    const auto other = others.find(vehicle);
    const std::string id = other == others.end() ? vehicle : other->second;
    for (const GarageVehicle& v : garage_vehicles("tm3"))
        if (v.id == id) return v.model;
    return "CARS/RDKILL.CAR";
}

// One for the first game is a body to put over any of its cars, whose levels
// have them a good deal smaller than the car select's file does.
bool make_body(const Import& i, const Vehicle& car, const std::filesystem::path& folder, std::string& err) {
    std::error_code ec;
    std::filesystem::remove(folder / "body.bin", ec);
    std::vector<uint8_t> out;
    return port_to_tm1(car, scale_for(i.game, "tm1", car) / 32, out, err) && write(folder / "body.bin", out);
}

// One for Twisted Metal III is a car file of its own.
bool make_painted(const std::string& from, const GarageVehicle& which, const Vehicle& car, const std::vector<GarageStat>& stats, const Boss* boss,
                  const ReadGameFile& read, const std::filesystem::path& folder, std::string& err) {
    std::error_code ec;
    const std::string to = boss ? boss->files[0] : "car.bin";
    std::filesystem::remove(folder / to, ec);
    std::vector<uint8_t> host, out;
    if (!read("tm3", driver_in_3(boss ? boss->id : which.id), host)) {
        err = "Twisted Metal III's disc can't be read";
        return false;
    }
    CarNumbers own;  // a boss keeps its own
    for (const GarageStat& s : boss ? std::vector<GarageStat>() : stats)
        for (const auto& [name, to] : {std::pair<const char*, long long*>{"armor", &own.armor}, {"engine_power", &own.engine_power},
                                       {"ram_damage_given", &own.ram_damage_given}, {"ram_damage_taken", &own.ram_damage_taken}})
            if (s.name == name) *to = s.value;
    PaintedCar painted;
    return paint_car(car, length_of(car) * scale_for(from, "tm3", car), 640, 0, 192, 64, painted, err) && write_car(painted, own, host, out, err) &&
           write(folder / to, out);
}

// One for Twisted Metal 4 is a car file of its own too, made from that of the
// car whose special it has.
bool make_named(const Import& i, const Vehicle& car, const std::vector<GarageStat>& stats, const Boss* boss, const ReadGameFile& read,
                const std::filesystem::path& folder, std::string& err) {
    std::error_code ec;
    const std::string to = boss ? boss->files[0] : "car.bin";
    std::filesystem::remove(folder / to, ec);
    const Special* special = special_of(i, "tm4");
    std::string from;
    for (const GarageVehicle& v : garage_vehicles("tm4"))
        if (boss ? v.id == boss->id : special && v.id == special->id) from = v.model;
    std::vector<uint8_t> host, out;
    if (from.empty() || !read("tm4", from, host)) {
        err = "Twisted Metal 4's disc can't be read";
        return false;
    }
    static const std::map<std::string, const char*> places = {
        {"armor", "healthEnergyMax"}, {"engine_power", "physics/maxAxleTorque"}, {"ram_damage_given", "physics/damageGiveFactor"},
        {"ram_damage_taken", "physics/damageReceiveFactor"}, {"grip_front", "physics/frictionAdvantageFront"},
        {"grip_back", "physics/frictionAdvantageBack"}, {"special_damage", "special damage"}};
    std::vector<std::pair<std::string, long long>> numbers;
    for (const GarageStat& s : boss ? std::vector<GarageStat>() : stats)
        if (const auto place = places.find(s.name); place != places.end()) numbers.push_back({place->second, s.value});
    PaintedCar painted;
    return paint_car(car, length_of(car) * scale_for(i.game, "tm4", car), 640, 0, 192, 64, painted, err, true) &&
           write_mr_car(painted, numbers, host, out, err) && write(folder / to, out);
}

// One for Small Brawl is two car files: the game has smaller ones for half of
// its levels.
bool make_small(const Import& i, const Vehicle& car, const Boss* boss, const ReadGameFile& read, const std::filesystem::path& folder, std::string& err) {
    const Special* special = special_of(i, "smallbrawl");
    std::string code;
    for (const GarageVehicle& v : garage_vehicles("smallbrawl"))
        if (special && v.id == special->id) code = std::filesystem::path(v.model).stem().string();
    std::vector<std::pair<std::string, std::string>> files{{"CAR/" + code + ".PSX", "car.bin"}, {"CRG/" + code + "G.PSX", "small.bin"}};
    if (boss) {
        files.clear();
        for (const std::string& f : boss->files) files.push_back({(files.empty() ? "CAR/" : "CRG/") + f, f});
        code = boss->id;
    }
    for (const auto& [from, to] : files) {
        std::error_code ec;
        std::filesystem::remove(folder / to, ec);
        std::vector<uint8_t> host, out;
        if (code.empty() || !read("smallbrawl", from, host)) {
            err = "Small Brawl's disc can't be read";
            return false;
        }
        if (!write_psx_car(car, length_of(car) * scale_for(i.game, "smallbrawl", car), host, out, err) || !write(folder / to, out)) return false;
    }
    return true;
}

// Its engine sound, in place of that of the game's own car it counts as. A
// vehicle whose game plays no engines keeps that one.
void make_engine(const Import& i, const Boss* boss, const std::string& game, uint32_t skin, const ReadGameFile& read,
                 const std::filesystem::path& folder) {
    std::error_code ec;
    std::filesystem::remove(folder / "engine.bin", ec);
    if (boss && game != "tm4") return;  // nothing tells which boss an engine is for
    const Special* special = special_of(i, game);
    const std::string counts_as = boss ? boss->id : special ? special->id : "";
    Engine own, host;
    const auto from = [&](const std::string& g) { return [&read, g](const std::string& p, std::vector<uint8_t>& o) { return read(g, p, o); }; };
    if (!read_engine(i.game, i.vehicle, from(i.game), own) || !read_engine(game, counts_as, from(game), host)) return;
    std::string tag;
    if (game == "tm4") {  // each car has its own there, so it is told by its file
        char text[16];
        std::snprintf(text, sizeof text, "NTMENG%06u", unsigned(skin % 1000000));
        tag = text;
        const std::filesystem::path path = folder / (boss ? boss->files[0] : "car.bin");
        std::ifstream f(path, std::ios::binary);
        std::vector<uint8_t> car((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        f.close();
        if (!tag_engine(car, tag) || !write(path, car)) return;
    }
    write(folder / "engine.bin", engine_file(own, host, tag));
}

// Twisted Metal 4's own drivers, as its list has them.
std::vector<std::string> own_drivers(const ReadGameFile& read) {
    std::vector<uint8_t> file;
    MrTree root;
    std::vector<std::string> out;
    if (!read("tm4", "DATA/MAIN.MR", file) || !read_mr_tree(file, root)) return out;
    MrTree* list = &root;
    for (const char* name : {"objects", "car", "characters"}) list = list ? list->child(name) : nullptr;
    if (list)
        for (const MrTree& c : list->children) out.push_back(c.name.c_str());  // without the padding
    return out;
}

// Twisted Metal 4 has a list of all its drivers in DATA/MAIN.MR. This is one
// with ours added, each with the name of its car's file.
bool add_drivers(const std::vector<std::pair<std::string, std::string>>& drivers, const ReadGameFile& read, const std::filesystem::path& folder) {
    std::vector<uint8_t> file;
    MrTree root;
    if (!read("tm4", "DATA/MAIN.MR", file) || !read_mr_tree(file, root)) return false;
    MrTree* list = &root;
    for (const char* name : {"objects", "car", "characters"}) list = list ? list->child(name) : nullptr;
    if (!list || list->children.empty() || list->children.size() + drivers.size() > 255) return false;
    for (const auto& [name, own] : drivers) {
        MrTree one = list->children.front();
        MrTree& added = list->add(name);
        one.name = added.name;
        std::vector<uint8_t> text(own.begin(), own.end());
        text.resize(text.size() / 4 * 4 + 4, 0);
        one.set("filename", 2, std::move(text));
        added = std::move(one);
    }
    std::error_code ec;
    std::filesystem::create_directories(folder / "DATA", ec);
    return write(folder / "DATA" / "MAIN.MR", write_mr_tree(root));
}

// As the games' screens can show it: capitals, digits, spaces and full stops.
std::string shown_name(const std::string& name) {
    std::string out;
    for (char c : name) {
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '.') out += c;
    }
    // There is room for about 13; the first word is the least telling.
    if (out.size() > 13 && out.find(' ') != std::string::npos) out = out.substr(out.find(' ') + 1);
    return out.substr(0, 13);
}

}  // namespace

std::vector<std::string> make_imports(const std::vector<Import>& list, const std::string& game, const ReadGameFile& read,
                                      const ReadGameNumbers& numbers, const std::filesystem::path& dir, const std::function<void(const std::string&)>& log,
                                      const AnyVehicle& any) {
    std::vector<std::string> out, computer, bosses;
    if (!takes_imports(game)) return out;
    std::vector<Host> hosts;
    uint32_t skin = 0;
    std::vector<std::pair<std::string, std::string>> drivers;
    const std::vector<std::string> others = game == "tm4" ? own_drivers(read) : std::vector<std::string>();
    std::vector<std::filesystem::path> ready;
    // The folder it is in, or nothing.
    const auto make = [&](const Import& i, const Boss* boss) -> std::string {
        ++skin;
        GarageVehicle which;
        if (!find(i.game, i.vehicle, which)) return {};
        Vehicle car;
        std::string err;
        if (!load_garage_car(which, [&](const std::string& p, std::vector<uint8_t>& o) { return read(i.game, p, o); }, car, err)) {
            log(which.name + " can't be imported: " + err);
            return {};
        }
        const std::filesystem::path folder = dir / (i.game + "-" + i.vehicle + (boss ? "-as-" + std::string(boss->id) : ""));
        if (std::find(ready.begin(), ready.end(), folder) != ready.end()) return folder.string();  // someone else drives it too
        std::error_code ec;
        std::filesystem::create_directories(folder, ec);
        const std::vector<GarageStat> stats = imported_stats(i, game, numbers(i.game), numbers(game));
        if (!(game == "tm1"   ? make_body(i, car, folder, err)
              : game == "tm3" ? make_painted(i.game, which, car, stats, boss, read, folder, err)
              : game == "tm4" ? make_named(i, car, stats, boss, read, folder, err)
              : game == "smallbrawl" ? make_small(i, car, boss, read, folder, err)
                            : make_sorted(i, car, skin, hosts, boss, game, read, folder, err))) {
            log(which.name + " can't be imported: " + (err.empty() ? "its files can't be written" : err));
            return {};
        }
        make_engine(i, boss, game, skin, read, folder);
        std::string own;
        if (boss) {
            for (const std::string& f : boss->files) own += "replaces = " + f + "\n";
            write(folder / "numbers.txt", std::vector<uint8_t>(own.begin(), own.end()));
            return folder.string();
        }
        std::vector<uint8_t> shown;
        std::filesystem::remove(folder / "shown.bin", ec);
        if (i.driver != Driver::computer &&
            shown_file(car, game, length_of(car) * scale_for(i.game, game, car) / usual_length(game) * kShownLength, shown, err))
            write(folder / "shown.bin", shown);
        const Special* special = special_of(i, game);
        own += "name = " + shown_name(which.name) + "\n";
        if (game == "tm4") {
            // Told apart from the game's own drivers, and each other, by spaces.
            std::string driver = which.name;
            const auto taken = [&](const std::string& n) {
                const auto same = [&](const auto& d) { return d.first == n; };
                return std::find(others.begin(), others.end(), n) != others.end() ||
                       std::any_of(drivers.begin(), drivers.end(), same);
            };
            while (taken(driver)) driver += ' ';
            drivers.push_back({driver, "ntm" + std::to_string(skin)});
            own += "driver = " + driver + "\nfile = " + std::to_string(skin) + "\n";
        }
        if (game == "smallbrawl") own += "file = 1\nsmall = 1\n";
        for (const GarageStat& s : stats) own += s.name + " = " + std::to_string(s.value) + "\n";
        if (special) own += "special = " + std::to_string(special->code) + "\n";
        write(folder / "numbers.txt", std::vector<uint8_t>(own.begin(), own.end()));
        ready.push_back(folder);
        return folder.string();
    };
    const std::vector<Boss>& places = bosses_of(game);
    std::vector<Import> for_bosses;
    for (const Import& i : list) {
        if (i.driver == Driver::nobody) continue;
        if (i.driver == Driver::computer && any.on) continue;
        if (i.driver == Driver::computer && is_boss(i.game, i.vehicle)) {
            for_bosses.push_back(i);
            continue;
        }
        const std::string folder = make(i, nullptr);
        if (folder.empty()) continue;
        if (i.driver == Driver::computer) computer.push_back(folder);
        else out.push_back((i.driver == Driver::player1 ? "1=" : "2=") + folder);
    }
    if (any.on) {
        const Picks picks = pick_any(game, list, any);
        for (const Import& i : picks.drivers) computer.push_back(i.vehicle.empty() ? "" : make(i, nullptr));
        for (const auto& [id, i] : picks.bosses)
            for (const Boss& b : places)
                if (id == b.id)
                    if (const std::string folder = make(i, &b); !folder.empty()) bosses.push_back(folder);
    }
    // The player's own picks for the bosses are shared out over them all.
    for (size_t k = 0; !for_bosses.empty() && k < places.size(); ++k)
        if (const std::string folder = make(for_bosses[k % for_bosses.size()], &places[k]); !folder.empty()) bosses.push_back(folder);
    if (!drivers.empty()) {
        const std::filesystem::path files = dir / "files";
        if (!add_drivers(drivers, read, files)) {
            log("no vehicles can be imported: Twisted Metal 4's list of drivers can't be read");
            return {};
        }
        out.push_back("files=" + files.string());
    }
    // The computer's are shared out over the kinds of car it drives.
    bool drives = false;
    for (size_t k = 0; !computer.empty() && k < 8; ++k)
        if (const std::string& folder = computer[k % computer.size()]; !folder.empty()) {
            out.push_back("c" + std::to_string(k + 1) + "=" + folder);
            drives = true;
        }
    if (drives || !bosses.empty()) {
        std::string which;
        for (const Boss& b : places) {
            GarageVehicle v;
            if (find(game, b.id, v)) which += (which.empty() ? "" : b.code >= 0 ? "," : "|") + (b.code >= 0 ? std::to_string(b.code) : v.name);
        }
        out.push_back("bosses=" + which);
    }
    for (size_t k = 0; k < bosses.size() && k < 8; ++k) out.push_back("b" + std::to_string(k + 1) + "=" + bosses[k]);
    return out;
}

}  // namespace nativetm::vehicles
