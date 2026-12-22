#include "share.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace nativetm::vehicles {
namespace {

uint32_t crc(const uint8_t* p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i) {
        c ^= p[i];
        for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ c >> 1 : c >> 1;
    }
    return ~c;
}

void big(std::vector<uint8_t>& f, uint32_t v) {
    for (int i = 24; i >= 0; i -= 8) f.push_back(uint8_t(v >> i));
}

void chunk(std::vector<uint8_t>& f, const char* kind, const std::vector<uint8_t>& data) {
    big(f, uint32_t(data.size()));
    const size_t from = f.size();
    f.insert(f.end(), kind, kind + 4);
    f.insert(f.end(), data.begin(), data.end());
    big(f, crc(&f[from], f.size() - from));
}

std::string number(float v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.5f", double(v));
    return b;
}

std::vector<uint8_t> bytes(const std::string& s) { return {s.begin(), s.end()}; }

}  // namespace

std::vector<uint8_t> png_file(int width, int height, const std::vector<uint32_t>& pixels) {
    std::vector<uint8_t> f{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'}, head, raw, packed{0x78, 0x01};
    big(head, uint32_t(width)), big(head, uint32_t(height));
    head.insert(head.end(), {8, 6, 0, 0, 0});
    for (int y = 0; y < height; ++y) {
        raw.push_back(0);
        for (int x = 0; x < width; ++x)
            for (int k = 0; k < 4; ++k) raw.push_back(uint8_t(pixels[size_t(y) * size_t(width) + size_t(x)] >> (8 * k)));
    }
    uint32_t a = 1, b = 0;
    for (uint8_t v : raw) a = (a + v) % 65521, b = (b + a) % 65521;
    for (size_t o = 0; o < raw.size(); o += 65535) {  // stored as it is
        const size_t n = std::min<size_t>(65535, raw.size() - o);
        packed.insert(packed.end(), {uint8_t(o + n == raw.size()), uint8_t(n), uint8_t(n >> 8), uint8_t(~n), uint8_t(~n >> 8)});
        packed.insert(packed.end(), raw.begin() + long(o), raw.begin() + long(o + n));
    }
    big(packed, b << 16 | a);
    chunk(f, "IHDR", head), chunk(f, "IDAT", packed), chunk(f, "IEND", {});
    return f;
}

std::map<std::string, std::vector<uint8_t>> share_files(const Vehicle& car, const std::vector<Sound>& sounds,
                                                        const std::vector<Page>& bios) {
    std::map<std::string, std::vector<uint8_t>> out;
    // Every game has its own units; make each vehicle four and a half long.
    const float longest = std::max(car.high.x - car.low.x, car.high.y - car.low.y), k = longest > 0 ? 4.5f / longest : 1;
    std::string obj = "mtllib vehicle.mtl\n", mtl = "newmtl plain\nKd 0.5 0.5 0.5\n";
    for (size_t i = 0; i < car.textures.size(); ++i) {
        const Texture& t = car.textures[i];
        const std::string name = "texture-" + std::to_string(i + 1);
        out[name + ".png"] = png_file(t.width, t.height, t.pixels);
        mtl += "newmtl " + name + "\nKd 1 1 1\nmap_Kd " + name + ".png\nmap_d " + name + ".png\n";
    }
    size_t v = 1, vt = 1;
    for (size_t p = 0; p < car.parts.size(); ++p) {
        const Part& part = car.parts[p];
        obj += "o part-" + std::to_string(p + 1) + (part.wheel ? "-wheel" : part.light ? "-light" : "") + "\n";
        for (Vec3 q : part.vertices) {
            q = part.place.apply(q);  // y up, as most programs have it
            obj += "v " + number(q.x * k) + " " + number((q.z - car.low.z) * k) + " " + number(-q.y * k) + "\n";
        }
        int material = -2;
        for (const Face& f : part.faces) {
            if (f.texture != material) {
                material = f.texture;
                obj += material < 0 ? std::string("usemtl plain\n") : "usemtl texture-" + std::to_string(material + 1) + "\n";
            }
            static constexpr int round[4] = {0, 1, 3, 2};  // four corners go across, then across
            const Texture* t = material < 0 ? nullptr : &car.textures[size_t(material)];
            for (int c = 0; t && c < f.corners; ++c)
                obj += "vt " + number((f.uv[size_t(c)][0] + 0.5f) / float(t->width)) + " " +
                       number(1.f - (f.uv[size_t(c)][1] + 0.5f) / float(t->height)) + "\n";
            obj += "f";
            for (int c = 0; c < f.corners; ++c) {
                const int at = f.corners == 4 ? round[c] : c;
                obj += " " + std::to_string(v + f.vertex[size_t(at)]) + (t ? "/" + std::to_string(vt + size_t(at)) : "");
            }
            obj += "\n";
            if (t) vt += size_t(f.corners);
        }
        v += part.vertices.size();
    }
    out["vehicle.obj"] = bytes(obj);
    out["vehicle.mtl"] = bytes(mtl);
    for (size_t i = 0; i < sounds.size(); ++i) out["sound-" + std::to_string(i + 1) + ".wav"] = wav_file(sounds[i]);
    for (size_t i = 0; i < bios.size(); ++i)
        out["bio-" + std::to_string(i + 1) + ".png"] = png_file(bios[i].width, bios[i].height, bios[i].pixels);
    return out;
}

}  // namespace nativetm::vehicles
