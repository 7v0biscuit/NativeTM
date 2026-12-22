#include "sounds.h"

#include <algorithm>
#include <cmath>
#include <map>

#include "vram.h"

namespace nativetm::vehicles {
namespace {

// The console plays middle C at the note a sound was made for; this gives how
// fast its samples run there.
int rate_of(int centre, int fine) {
    return std::clamp(int(std::lround(44100.0 * std::pow(2.0, (60.0 - centre - fine / 128.0) / 12.0))), 4000, 48000);
}

}  // namespace

Sound read_samples(const std::vector<uint8_t>& data, size_t at, size_t end) {
    static constexpr int f0[5] = {0, 60, 115, 98, 122}, f1[5] = {0, 0, -52, -55, -60};
    Sound out;
    int a = 0, b = 0;
    end = std::min(end, data.size());
    for (; at < end && end - at >= 16; at += 16) {
        const int shift = data[at] & 15, filter = std::min(4, data[at] >> 4);
        for (size_t i = 0; i < 28; ++i) {
            const int nibble = data[at + 2 + i / 2] >> (i % 2 * 4) & 15;
            const int s = int(int16_t(nibble << 12)) >> std::min(shift, 12);
            const int v = std::clamp(s + (a * f0[filter] + b * f1[filter] + 32) / 64, -32768, 32767);
            b = a;
            a = v;
            out.samples.push_back(int16_t(v));
        }
        if (data[at + 1] & 1) {  // the last block; bit 1: go round again
            out.loops = (data[at + 1] & 2) != 0;
            break;
        }
    }
    return out;
}

bool read_vab(const std::vector<uint8_t>& file, size_t at, std::vector<Sound>& out) {
    out.clear();
    const Bytes b{file};
    if (!b.has(at, 0x820) || b.u32(at) != 0x56414270) return false;
    const size_t programs = b.u16(at + 18), count = b.u16(at + 22), table = at + 0x820 + programs * 512;
    if (programs > 128 || count > 254 || !b.has(table, 512)) return false;
    std::map<size_t, int> rates;  // by sound, from the first note that plays it
    for (size_t t = 0; t < programs * 16; ++t) {
        const size_t o = at + 0x820 + t * 32;
        rates.emplace(b.u16(o + 22), rate_of(file[o + 4], file[o + 5]));
    }
    size_t o = table + 512;
    for (size_t i = 1; i <= count; ++i) {
        const size_t size = size_t(b.u16(table + i * 2)) * 8;
        Sound s = read_samples(file, o, o + size);
        const auto r = rates.find(i);
        if (r != rates.end()) s.rate = r->second;
        if (s.samples.size() > 100) out.push_back(std::move(s));
        o += size;
    }
    return !out.empty();
}

bool read_vh(const std::vector<uint8_t>& head, const std::vector<uint8_t>& body, std::vector<Sound>& out) {
    out.clear();
    const Bytes b{head};
    if (b.u32(0) != 0x4B4E4253) return false;  // "SBNK"
    std::map<size_t, int> starts;
    const size_t notes = b.u32(40);
    for (size_t o = notes; o >= 48 && b.has(o, 24); o += 24) starts.emplace(b.u32(o + 20), rate_of(head[o + 2], head[o + 3]));
    for (const auto& [at, rate] : starts) {
        Sound s = read_samples(body, at, body.size());
        s.rate = rate;
        if (s.samples.size() > 100) out.push_back(std::move(s));
    }
    return !out.empty();
}

std::vector<uint8_t> wav_file(const Sound& s) {
    std::vector<uint8_t> f;
    const auto text = [&](const char* t) { f.insert(f.end(), t, t + 4); };
    const auto num = [&](uint32_t v, int n) {
        for (int i = 0; i < n; ++i) f.push_back(uint8_t(v >> (8 * i)));
    };
    const uint32_t bytes = uint32_t(s.samples.size() * 2);
    text("RIFF"), num(36 + bytes, 4), text("WAVE"), text("fmt "), num(16, 4), num(1, 2), num(1, 2);
    num(uint32_t(s.rate), 4), num(uint32_t(s.rate) * 2, 4), num(2, 2), num(16, 2), text("data"), num(bytes, 4);
    for (int16_t v : s.samples) num(uint16_t(v), 2);
    return f;
}

}  // namespace nativetm::vehicles
