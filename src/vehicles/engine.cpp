#include "engine.h"

#include <algorithm>
#include <cmath>
#include <map>

#include "mr.h"
#include "vram.h"

namespace nativetm::vehicles {
namespace {

// Where the sounds of a VAB bank start; [0] isn't used.
std::vector<size_t> starts_of(const std::vector<uint8_t>& bank) {
    const Bytes b{bank};
    std::vector<size_t> out{0};
    if (!b.has(0, 0x820) || b.u32(0) != 0x56414270) return out;
    const size_t programs = b.u16(18), count = b.u16(22), table = 0x820 + programs * 512;
    if (programs > 128 || count > 254 || !b.has(table, 512)) return out;
    size_t at = table + 512;
    for (size_t i = 1; i <= count; ++i) {
        out.push_back(at);
        at += size_t(b.u16(table + i * 2)) * 8;
    }
    return out;
}

// The engine in a Twisted Metal 4 car's bank: the sound of its first program.
// The rest are its special.
size_t engine_in(const std::vector<uint8_t>& bank, double& rate) {
    const std::vector<size_t> starts = starts_of(bank);
    const Bytes b{bank};
    const size_t tone = 0x820;
    if (starts.size() < 2 || b.u16(18) == 0 || bank[32] == 0) return 0;
    const size_t sound = b.u16(tone + 22);
    if (sound == 0 || sound >= starts.size() || !b.has(starts[sound], 48)) return 0;
    // The game plays note 60 while the car stands still.
    rate = 44100.0 * std::pow(2.0, (60.0 - bank[tone + 4] - bank[tone + 5] / 128.0) / 12.0);
    return starts[sound];
}

bool take(const std::vector<uint8_t>& bank, size_t at, double rate, Engine& out) {
    if (at + 16 > bank.size()) return false;
    const Sound s = read_samples(bank, at, bank.size());
    if (!s.loops || s.samples.size() < 200) return false;
    out.samples = s.samples;
    out.loop = 0;
    for (size_t k = 0; k * 28 < s.samples.size(); ++k)
        if (bank[at + k * 16 + 1] & 4) out.loop = k * 28;
    out.rate = rate;
    return true;
}

double loudness(const Engine& e) {
    double sum = 0;
    for (int16_t v : e.samples) sum += double(v) * v;
    return std::sqrt(sum / double(std::max<size_t>(1, e.samples.size())));
}

}  // namespace

bool read_engine(const std::string& game, const std::string& vehicle, const ReadFile& read, Engine& out) {
    std::vector<uint8_t> file;
    if (game == "tm4") {
        MrNode root;
        for (const GarageVehicle& v : garage_vehicles(game))
            if (v.id == vehicle && read(v.model, file) && read_mr(file, root))
                if (const std::vector<uint8_t>* bank = root.value("car.vab")) {
                    double rate = 0;
                    const size_t at = engine_in(*bank, rate);
                    return at && take(*bank, at, rate, out);
                }
        return false;
    }
    if (game == "tm3") {
        // The rest have the first of the three.
        static const std::map<std::string, size_t> others = {{"auger", 5},       {"minion", 5},       {"sweet_tooth", 5}, {"warthog", 5},
                                                             {"club_kid", 4},    {"flower_power", 4}, {"mr_grimm", 4}};
        const auto other = others.find(vehicle);
        if (!read("TM3.VAB", file)) return false;
        const std::vector<size_t> starts = starts_of(file);
        const size_t sound = other == others.end() ? 3 : other->second;
        return sound < starts.size() && take(file, starts[sound], 16900, out);
    }
    if (game == "smallbrawl") return read("SNDVB/GNRL.VB", file) && take(file, 0x1AAB0, 12430, out);
    return false;
}

std::vector<uint8_t> engine_file(const Engine& own, const Engine& host, const std::string& tag) {
    std::vector<uint8_t> f;
    const auto num = [&](uint32_t v, int n) {
        for (int i = 0; i < n; ++i) f.push_back(uint8_t(v >> (8 * i)));
    };
    const double louder = std::clamp(loudness(host) / std::max(1.0, loudness(own)), 0.1, 4.0);
    num(0x454D544E, 4);  // "NTME"
    num(uint32_t(std::clamp(own.rate / host.rate, 0.1, 8.0) * 65536), 4);
    num(uint32_t(own.samples.size()), 4), num(uint32_t(own.loop), 4);
    for (size_t i = 0; i < 12; ++i) f.push_back(i < tag.size() ? uint8_t(tag[i]) : 0);
    for (int16_t v : own.samples) num(uint16_t(int16_t(std::clamp(v * louder, -32768.0, 32767.0))), 2);
    return f;
}

bool tag_engine(std::vector<uint8_t>& car_file, const std::string& tag) {
    MrTree tree;
    if (tag.size() != 12 || !read_mr_tree(car_file, tree)) return false;
    MrValue* value = tree.value("car.vab");
    std::vector<uint8_t> bank = tree.contents("car.vab");
    double rate = 0;
    const size_t at = value ? engine_in(bank, rate) : 0;
    if (!at) return false;
    std::copy(tag.begin(), tag.end(), bank.begin() + std::ptrdiff_t(at + 18));  // in the second block, after its two settings
    tree.set("car.vab", value->type, bank);
    car_file = write_mr_tree(tree);
    return true;
}

}  // namespace nativetm::vehicles
