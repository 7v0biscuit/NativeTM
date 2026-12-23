#include "online.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>

namespace nativetm::vehicles {

namespace {

const char* const kGames[] = {"tm1", "tm2", "tm3", "tm4", "smallbrawl"};

bool known_game(const std::string& id) {
    return std::find(std::begin(kGames), std::end(kGames), id) != std::end(kGames);
}

const GarageVehicle* find_vehicle(const std::string& game, const std::string& id, std::vector<GarageVehicle>& all) {
    if (!known_game(game)) return nullptr;
    all = garage_vehicles(game);
    for (const GarageVehicle& v : all)
        if (v.id == id) return &v;
    return nullptr;
}

const char* title(const std::string& game) {
    return game == "tm1" ? "Twisted Metal" : game == "tm2" ? "Twisted Metal 2" : game == "tm3" ? "Twisted Metal III"
           : game == "tm4" ? "Twisted Metal 4" : "Small Brawl";
}

void add(uint64_t& h, const char* data, size_t n) {
    for (size_t i = 0; i < n; ++i) h = (h ^ uint8_t(data[i])) * 1099511628211ull;
    h = (h ^ n) * 1099511628211ull;
}

}  // namespace

std::string offer_line(const OnlineOffer& o) {
    if (!o.on) return "off";
    std::string out = "games=";
    for (size_t i = 0; i < o.games.size(); ++i) out += (i ? "," : "") + o.games[i];
    if (!o.vehicle.empty()) out += ";car=" + o.game + "/" + o.vehicle;
    if (o.any) out += ";any=" + std::to_string(o.seed);
    return out;
}

OnlineOffer read_offer(const std::string& line) {
    OnlineOffer o;
    std::istringstream parts(line);
    for (std::string part; std::getline(parts, part, ';');) {
        const size_t eq = part.find('=');
        const std::string key = part.substr(0, eq), value = eq == std::string::npos ? "" : part.substr(eq + 1);
        if (key == "games") {
            o.on = true;
            std::istringstream ids(value);
            for (std::string id; std::getline(ids, id, ',');)
                if (known_game(id) && std::find(o.games.begin(), o.games.end(), id) == o.games.end()) o.games.push_back(id);
        } else if (key == "car") {
            const size_t slash = value.find('/');
            std::vector<GarageVehicle> all;
            if (slash == std::string::npos || !find_vehicle(value.substr(0, slash), value.substr(slash + 1), all)) continue;
            o.game = value.substr(0, slash);
            o.vehicle = value.substr(slash + 1);
        } else if (key == "any") {
            o.any = true;
            o.seed = uint32_t(std::strtoull(value.c_str(), nullptr, 10));
        }
    }
    return o.on ? o : OnlineOffer{};
}

OnlineOffer offer_from(const std::string& imports, std::vector<std::string> games, uint32_t seed) {
    OnlineOffer o;
    o.on = true;
    o.games = std::move(games);
    o.any = any_vehicle(imports);
    o.seed = o.any ? seed : 0;
    for (const Import& i : parse_imports(imports))
        if (i.driver == Driver::player1) o.game = i.game, o.vehicle = i.vehicle;
    return o;
}

OnlineVehicles agree_on_vehicles(const OnlineOffer& player1, const OnlineOffer& player2, const std::string& game, bool rivals) {
    OnlineVehicles out;
    const OnlineOffer* const offers[2] = {&player1, &player2};
    const bool brought = !player1.vehicle.empty() || !player2.vehicle.empty();
    if (!player1.on || !player2.on) {
        if (brought) out.notes.push_back("one of you has imported vehicles turned off online, so you both drive the game's own");
        return out;
    }
    const auto has = [](const OnlineOffer& o, const std::string& id) { return std::find(o.games.begin(), o.games.end(), id) != o.games.end(); };
    for (int p = 0; p < 2; ++p) {
        const OnlineOffer& o = *offers[p];
        std::vector<GarageVehicle> all;
        const GarageVehicle* v = o.vehicle.empty() ? nullptr : find_vehicle(o.game, o.vehicle, all);
        if (!v || o.game == game) continue;
        const std::string who = "player " + std::to_string(p + 1);
        if (!has(player1, o.game) || !has(player2, o.game)) {
            out.notes.push_back(who + " can't bring " + v->name + ": you both need the disc of " + title(o.game));
            continue;
        }
        out.list.push_back({o.game, o.vehicle, p ? Driver::player2 : Driver::player1, {}, {}});
        out.notes.push_back(who + " drives " + v->name + " from " + title(o.game));
    }
    if (rivals && player1.any) {
        out.any.on = true;
        out.any.seed = player1.seed;
        for (const char* id : kGames)
            if (has(player1, id) && has(player2, id)) out.any.games.push_back(id);
        out.notes.push_back("the computer picks from every game you both have");
    }
    return out;
}

uint64_t imports_fingerprint(const std::vector<std::string>& made) {
    namespace fs = std::filesystem;
    uint64_t h = 1469598103934665603ull;
    for (const std::string& m : made) {
        const size_t eq = m.find('=');
        const std::string who = m.substr(0, eq), folder = eq == std::string::npos ? "" : m.substr(eq + 1);
        add(h, who.data(), who.size());
        if (who == "bosses") {
            add(h, folder.data(), folder.size());
            continue;
        }
        std::vector<std::string> files;
        std::error_code ec;
        for (const auto& e : fs::recursive_directory_iterator(folder, ec))
            if (e.is_regular_file(ec)) files.push_back(e.path().lexically_relative(folder).generic_string());
        std::sort(files.begin(), files.end());
        for (const std::string& name : files) {
            if (name == "engine.bin" || name == "shown.bin") continue;
            std::ifstream f(fs::path(folder) / name, std::ios::binary);
            const std::string bytes{std::istreambuf_iterator<char>(f), {}};
            add(h, name.data(), name.size());
            add(h, bytes.data(), bytes.size());
        }
    }
    return h;
}

}  // namespace nativetm::vehicles
