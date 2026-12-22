#include "imported.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <sstream>

#include "garage.h"
#include "port.h"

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

// Twisted Metal keeps its cars at 32 times Twisted Metal 2's size; the others
// have sizes of their own, so theirs are made as long as its cars usually are.
float scale_for(const std::string& game, const Vehicle& car) {
    if (game == "tm1") return 1.f / 32;
    const float length = car.high.y - car.low.y;
    return length > 0 ? 134.f / length : 1.f;
}

bool write(const std::filesystem::path& file, const std::vector<uint8_t>& data) {
    std::ofstream out(file, std::ios::binary);
    out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
    return bool(out);
}

}  // namespace

bool takes_imports(const std::string& game) { return game == "tm2"; }

std::vector<Import> parse_imports(const std::string& text) {
    std::vector<Import> out;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        const std::string t = trim(line.substr(0, line.find('#')));
        const size_t eq = t.find('=');
        const std::string name = trim(t.substr(0, eq)), who = eq == std::string::npos ? "" : trim(t.substr(eq + 1));
        const size_t slash = name.find('/');
        if (slash == std::string::npos) continue;
        Import i{name.substr(0, slash), name.substr(slash + 1), Driver::nobody};
        GarageVehicle v;
        if (!find(i.game, i.vehicle, v)) continue;
        out.push_back(i);
        set_driver(out, out.size() - 1,
                   who == "1" ? Driver::player1 : who == "2" ? Driver::player2 : who == "computer" ? Driver::computer : Driver::nobody);
    }
    return out;
}

std::string imports_text(const std::vector<Import>& list) {
    static const char* const who[] = {"", "1", "2", "computer"};
    std::string out = "# Vehicles from the other games, and who drives each: 1, 2, computer or nobody.\n";
    for (const Import& i : list) out += i.game + "/" + i.vehicle + " = " + who[int(i.driver)] + "\n";
    return out;
}

bool add_import(std::vector<Import>& list, const std::string& game, const std::string& vehicle) {
    bool taken[2] = {false, false};
    for (const Import& i : list) {
        if (i.game == game && i.vehicle == vehicle) return false;
        if (i.driver == Driver::player1) taken[0] = true;
        if (i.driver == Driver::player2) taken[1] = true;
    }
    list.push_back({game, vehicle, !taken[0] ? Driver::player1 : !taken[1] ? Driver::player2 : Driver::computer});
    return true;
}

void set_driver(std::vector<Import>& list, size_t which, Driver driver) {
    if (which >= list.size()) return;
    if (driver == Driver::player1 || driver == Driver::player2)
        for (Import& i : list)
            if (i.driver == driver) i.driver = Driver::nobody;
    list[which].driver = driver;
}

std::vector<std::string> make_imports(const std::vector<Import>& list, const std::string& game, const ReadGameFile& read,
                                      const std::filesystem::path& dir, const std::function<void(const std::string&)>& log) {
    std::vector<std::string> out, computer;
    if (!takes_imports(game)) return out;
    struct Host {
        std::string dmd_name, tms_name;
        std::vector<uint8_t> dmd, tms;
    };
    std::vector<Host> hosts;
    uint32_t skin = 0;
    for (const Import& i : list) {
        ++skin;
        if (i.driver == Driver::nobody) continue;
        GarageVehicle which;
        if (!find(i.game, i.vehicle, which)) continue;
        Vehicle car;
        std::string err;
        if (!load_garage_car(which, [&](const std::string& p, std::vector<uint8_t>& o) { return read(i.game, p, o); }, car, err)) {
            log(which.name + " can't be imported: " + err);
            continue;
        }
        if (hosts.empty())
            for (const GarageVehicle& v : garage_vehicles(game)) {
                Host h{std::filesystem::path(v.model).filename().string(), std::filesystem::path(v.textures).filename().string(), {}, {}};
                if (read(game, v.model, h.dmd) && read(game, v.textures, h.tms)) hosts.push_back(std::move(h));
            }
        const std::filesystem::path folder = dir / (i.game + "-" + i.vehicle);
        std::error_code ec;
        std::filesystem::create_directories(folder, ec);
        int made = 0;
        for (const Host& h : hosts) {
            std::vector<uint8_t> dmd, tms;
            std::filesystem::remove(folder / h.dmd_name, ec);
            std::filesystem::remove(folder / h.tms_name, ec);
            if (port_to_tm2(car, scale_for(i.game, car), 0x4E540000u + skin, h.dmd, h.tms, dmd, tms, err) &&
                write(folder / h.dmd_name, dmd) && write(folder / h.tms_name, tms))
                ++made;
        }
        if (!made) {
            log(which.name + " can't be imported: " + (err.empty() ? "its files can't be written" : err));
            continue;
        }
        if (i.driver == Driver::computer) computer.push_back(folder.string());
        else out.push_back((i.driver == Driver::player1 ? "1=" : "2=") + folder.string());
    }
    // The computer's are shared out over the kinds of car it drives.
    for (size_t k = 0; !computer.empty() && k < 8; ++k)
        out.push_back("c" + std::to_string(k + 1) + "=" + computer[k % computer.size()]);
    return out;
}

}  // namespace nativetm::vehicles
