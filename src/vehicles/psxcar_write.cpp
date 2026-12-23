// Turns a vehicle from any of the games into a Small Brawl car file, built
// from one of the game's own. The layout is in psxcar.cpp. What the game looks
// parts up by stays: the switch with the body's states, the wheels' numbers,
// the special's models, the glows and the box it bumps into things with.
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>

#include "painted.h"
#include "psxcar.h"
#include "vram.h"

namespace nativetm::vehicles {
namespace {

using Data = std::vector<uint8_t>;

constexpr size_t kSector = 2048;
constexpr size_t kMostModel = 49400, kMostImages = 43900;  // the game's own go this far
constexpr int kPageWords = 64, kPageRows = 256, kPalettes = 24;
constexpr int kOwnPage = 10;  // a car's own images are drawn for this page; the game moves them
constexpr float kFine = 32;   // corners are in 32nds

void put16(Data& b, int v) { b.push_back(uint8_t(v)), b.push_back(uint8_t(v >> 8)); }
void put32(Data& b, uint32_t v) { put16(b, int(v & 0xFFFF)), put16(b, int(v >> 16)); }
void set16(Data& b, size_t at, uint32_t v) { b[at] = uint8_t(v), b[at + 1] = uint8_t(v >> 8); }
void set32(Data& b, size_t at, uint32_t v) { set16(b, at, v & 0xFFFF), set16(b, at + 2, v >> 16); }

struct Image {
    uint32_t kind = 0, depth = 0, window = 0;
    std::array<uint16_t, 4> name{};
    int x = 0, y = 0, w = 0, h = 0;
    std::vector<uint16_t> pixels;
};

// One record of the model, with the places in it that hold addresses of other
// records, and those of its faces' pages and palettes.
struct Record {
    Data data;
    std::vector<std::pair<size_t, int>> to;
    std::vector<size_t> pages, cluts;
};

class CarFile {
public:
    bool read(const Data& file, std::string& err) {
        const Bytes b{file};
        const auto wrong = [&] {
            err = "this isn't a Small Brawl car file";
            return false;
        };
        const size_t model = b.u32(12), size = b.u32(16);
        if (b.u32(0) != 0xBABECAFE || !b.has(b.u32(4), b.u32(8)) || !b.has(model, size) || size < 64 || b.u32(model) != 0xDEADBEEF) return wrong();
        base_ = b.u32(model + 12);
        for (size_t o = b.u32(4), end = o + b.u32(8); o + 28 <= end && b.u32(o) != 0xFFFFFFFF;) {
            Image i;
            i.kind = b.u32(o), i.depth = b.u32(o + 4), i.window = b.u32(o + 8);
            for (size_t k = 0; k < 4; ++k) i.name[k] = b.u16(o + 12 + k * 2);
            i.x = b.u16(o + 20), i.y = b.u16(o + 22), i.w = b.u16(o + 24), i.h = b.u16(o + 26);
            const size_t bytes = size_t(i.w) * size_t(i.h) * 2;
            if (i.w > 1024 || i.h > 512 || bytes > end - o - 28) return wrong();
            for (size_t k = 0; k < bytes / 2; ++k) i.pixels.push_back(b.u16(o + 28 + k * 2));
            images.push_back(std::move(i));
            o += 28 + bytes;
        }
        std::vector<uint32_t> lists[3];
        for (size_t n = 0; n < 3; ++n) {
            const size_t at = b.u32(20 + n * 8), bytes = b.u32(24 + n * 8);
            if (!b.has(at, bytes)) return wrong();
            for (size_t o = at; o + 4 <= at + bytes && b.u32(o); o += 4) {
                const uint32_t v = b.u32(o) - base_;
                if (v >= size) return wrong();
                lists[n].push_back(v);
            }
        }
        // Every record starts where something points.
        std::set<uint32_t> starts{0};
        for (uint32_t at : lists[0]) {
            const uint32_t v = b.u32(model + at), to = v - base_;
            if (v && to < size) starts.insert(to);
        }
        if (starts.size() > 1 && *std::next(starts.begin()) < 32) return wrong();  // that is the heading
        const std::vector<uint32_t> from(starts.begin(), starts.end());
        const auto record_at = [&](uint32_t at) { return int(std::upper_bound(from.begin(), from.end(), at) - from.begin()) - 1; };
        for (size_t i = 0; i < from.size(); ++i) {
            const size_t end = i + 1 < from.size() ? from[i + 1] : size;
            Record r;
            r.data.assign(file.begin() + long(model + from[i]), file.begin() + long(model + end));
            records.push_back(std::move(r));
        }
        for (uint32_t at : lists[0]) {
            const uint32_t v = b.u32(model + at), to = v - base_;
            Record& r = records[size_t(record_at(at))];
            const size_t place = at - from[size_t(record_at(at))];
            if (v && to < size && place + 4 <= r.data.size()) r.to.push_back({place, record_at(to)});
        }
        for (uint32_t at : lists[1]) records[size_t(record_at(at))].pages.push_back(at - from[size_t(record_at(at))]);
        for (uint32_t at : lists[2]) records[size_t(record_at(at))].cluts.push_back(at - from[size_t(record_at(at))]);
        for (const Record& r : records)
            for (const auto* list : {&r.pages, &r.cluts})
                for (size_t at : *list)
                    if (at + 2 > r.data.size()) return wrong();
        return true;
    }

    int add(Record r) {
        while (r.data.size() % 4) r.data.push_back(0);
        records.push_back(std::move(r));
        return int(records.size()) - 1;
    }

    uint32_t word(int r, size_t at) const { return r < 0 ? 0 : Bytes{records[size_t(r)].data}.u32(at); }
    int kind(int r) const { return r < 0 ? -1 : int(word(r, 0) & 15); }
    // The last five bits of a part's number say what it is on any car.
    int number(int r) const { return int(word(r, 0) >> 4 & 0xFFF); }

    int pointed(int r, size_t at) const {
        if (r >= 0)
            for (const auto& [place, to] : records[size_t(r)].to)
                if (place == at) return to;
        return -1;
    }
    void point(int r, size_t at, int to) {
        if (at + 4 > records[size_t(r)].data.size()) return;
        for (auto& [place, was] : records[size_t(r)].to)
            if (place == at) {
                was = to;
                return;
            }
        records[size_t(r)].to.push_back({at, to});
    }

    // The records under one, itself included.
    std::vector<int> under(int root) const {
        std::vector<int> out;
        std::set<int> seen;
        std::vector<int> next{root};
        while (!next.empty()) {
            const int r = next.back();
            next.pop_back();
            if (r < 0 || !seen.insert(r).second) continue;
            out.push_back(r);
            for (const auto& t : records[size_t(r)].to) next.push_back(t.second);
        }
        return out;
    }

    // Only what can still be reached from the start is written.
    bool write(Data& out, std::string& err) const {
        std::vector<int> used = under(0);
        std::sort(used.begin(), used.end());
        std::vector<uint32_t> at(records.size(), 0);
        uint32_t size = 0;
        for (int r : used) at[size_t(r)] = size, size += uint32_t(records[size_t(r)].data.size());
        Data model, addresses, pages, cluts, pictures;
        for (int r : used) {
            const Record& rec = records[size_t(r)];
            const uint32_t start = base_ + at[size_t(r)];
            const size_t o = model.size();
            model.insert(model.end(), rec.data.begin(), rec.data.end());
            for (const auto& [place, to] : rec.to) set32(model, o + place, base_ + at[size_t(to)]), put32(addresses, start + uint32_t(place));
            for (size_t p : rec.pages) put32(pages, start + uint32_t(p));
            for (size_t p : rec.cluts) put32(cluts, start + uint32_t(p));
        }
        set32(model, 28, size);
        for (Data* list : {&addresses, &pages, &cluts}) put32(*list, 0);
        for (const Image& i : images) {
            put32(pictures, i.kind), put32(pictures, i.depth), put32(pictures, i.window);
            for (uint16_t n : i.name) put16(pictures, n);
            for (int v : {i.x, i.y, i.w, i.h}) put16(pictures, v);
            for (uint16_t p : i.pixels) put16(pictures, p);
        }
        pictures.insert(pictures.end(), 28, 0xFF);
        if (model.size() > kMostModel || pictures.size() > kMostImages) {
            err = "the vehicle is too big for Small Brawl";
            return false;
        }
        out.assign(kSector, 0);
        set32(out, 0, 0xBABECAFE);
        size_t header = 4;
        for (const Data* part : {&pictures, &model, &addresses, &pages, &cluts}) {
            set32(out, header, uint32_t(out.size())), set32(out, header + 4, uint32_t(part->size()));
            header += 8;
            out.insert(out.end(), part->begin(), part->end());
            out.resize((out.size() + kSector - 1) / kSector * kSector, 0);
        }
        return true;
    }

    std::vector<Record> records;
    std::vector<Image> images;

private:
    uint32_t base_ = 0;
};

// One place in a face that names a texture: where its words are, the corners
// of the picture it shows, and its window.
struct FaceTexture {
    size_t at = 0, corners = 0, window = 0;  // window 0: none
    size_t triangles = 0;
};

std::vector<FaceTexture> textures_of(const Data& mesh) {
    std::vector<FaceTexture> out;
    const Bytes b{mesh};
    if (b.u32(4) >> 16 != 0x8005) return out;
    size_t f = 20;
    for (uint32_t i = 0; i < (b.u32(4) & 0xFFFF) && b.has(f, 8); ++i) {
        const uint32_t word = b.u32(f);
        const size_t n = word >> 8 & 63;
        if (n < 3) break;
        const size_t drawn = 8 + n * 8 + (n - 2) * 8 + (word & 0x20 ? 4 : 0);
        if (!b.has(f, drawn)) break;
        if (word & 0x10) out.push_back({f, f + 8 + n * 8, word & 0x20 ? f + drawn - 4 : 0, n - 2});
        f += drawn + (word & 0x8000 ? (n * 6 + 3) & ~size_t(3) : 0);
    }
    return out;
}

// The host's own pictures that the parts it keeps still show go to the bottom
// of the page; everything above them is the new car's.
class KeptImages {
public:
    KeptImages(CarFile& car, const std::vector<int>& kept) : car_(car) {
        for (int r : kept)
            if (car.kind(r) == 0)
                for (const FaceTexture& t : textures_of(car.records[size_t(r)].data)) {
                    names_.insert(Bytes{car.records[size_t(r)].data}.u16(t.at + 4));
                    cluts_.insert(Bytes{car.records[size_t(r)].data}.u16(t.at + 6));
                    if (const int i = shown(r, t); i >= 0) uses_.push_back({r, t, i});
                }
    }

    // How many rows are left for the new car, or 0 if they don't fit.
    int place() {
        std::vector<int> own;
        for (const Use& u : uses_)
            if (std::find(own.begin(), own.end(), u.image) == own.end()) own.push_back(u.image);
        std::stable_sort(own.begin(), own.end(), [&](int a, int b) { return area(a) > area(b); });
        std::vector<uint8_t> taken(kPageWords * kPageRows, 0);
        int top = kPageRows;
        for (int i : own) {
            const Image& m = car_.images[size_t(i)];
            bool found = false;
            for (int y = kPageRows - m.h; y >= 0 && !found; --y) {
                if (y % m.h) continue;  // a texture window only repeats from a multiple of its size
                for (int x = 0; x + m.w <= kPageWords && !found; x += m.w) {
                    bool free = true;
                    for (int v = 0; v < m.h && free; ++v)
                        for (int u = 0; u < m.w && free; ++u) free = !taken[size_t((y + v) * kPageWords + x + u)];
                    if (!free) continue;
                    for (int v = 0; v < m.h; ++v)
                        for (int u = 0; u < m.w; ++u) taken[size_t((y + v) * kPageWords + x + u)] = 1;
                    to_[i] = {x, y};
                    top = std::min(top, y);
                    found = true;
                }
            }
            if (!found) return 0;
        }
        return top;
    }

    // Moves them, and drops the images nothing shows any more.
    void move() {
        for (const Use& u : uses_) {
            Data& d = car_.records[size_t(u.record)].data;
            const Image& m = car_.images[size_t(u.image)];
            const int per = m.depth == 1 ? 2 : 4;  // texels in a word
            const int dx = (to_[u.image].first - (m.x - kOwnPage * kPageWords)) * per, dy = to_[u.image].second - m.y;
            for (size_t k = 0; k < u.face.triangles; ++k)
                for (size_t c = 0; c < 3; ++c) {
                    const size_t at = u.face.corners + k * 8 + c * 2;
                    d[at] = uint8_t(d[at] + dx), d[at + 1] = uint8_t(d[at + 1] + dy);
                }
            if (u.face.window) set32(d, u.face.window, moved(Bytes{d}.u32(u.face.window), dx, dy));
        }
        std::vector<Image> left;
        for (size_t i = 0; i < car_.images.size(); ++i) {
            Image m = car_.images[i];
            if (m.kind == 2) {
                const auto it = to_.find(int(i));
                if (it == to_.end()) continue;
                const int per = m.depth == 1 ? 2 : 4;
                m.window = moved(m.window, (it->second.first - (m.x - kOwnPage * kPageWords)) * per, it->second.second - m.y);
                m.x = kOwnPage * kPageWords + it->second.first, m.y = it->second.second;
            } else if (m.kind == 3) {
                if (!names_.count(m.name[0]) && !names_.count(page(m))) continue;
            } else if (!cluts_.count(uint16_t(m.x / 16 | m.y << 6)) && !special(m.name[0])) {
                continue;
            }
            left.push_back(std::move(m));
        }
        car_.images = std::move(left);
    }

private:
    struct Use {
        int record;
        FaceTexture face;
        int image;
    };

    static uint16_t page(const Image& m) { return uint16_t(m.x / 64 | (m.y >= 256 ? 16 : 0)); }
    // Palettes the game keeps the place of, to change their colours.
    static bool special(uint16_t name) {
        for (int n : {30110, 29918, 4168, 0x90F9, 0xB58A, 6019, 5827})
            if (name == n) return true;
        return false;
    }
    static uint32_t moved(uint32_t window, int dx, int dy) {
        const uint32_t x = ((window >> 10 & 31) + uint32_t(dx / 8)) & 31, y = ((window >> 15 & 31) + uint32_t(dy / 8)) & 31;
        return (window & ~0xFFC00u) | x << 10 | y << 15;
    }
    int area(int i) const { return car_.images[size_t(i)].w * car_.images[size_t(i)].h; }

    // Which of the car's own images a face shows, or -1.
    int shown(int r, const FaceTexture& t) const {
        const Data& d = car_.records[size_t(r)].data;
        const uint16_t p = Bytes{d}.u16(t.at + 4);
        if (p > 0x1FF || (p & 31) != kOwnPage) return -1;
        int u = 255, v = 255;
        for (size_t k = 0; k < t.triangles; ++k)
            for (size_t c = 0; c < 3; ++c) u = std::min<int>(u, d[t.corners + k * 8 + c * 2]), v = std::min<int>(v, d[t.corners + k * 8 + c * 2 + 1]);
        if (t.window) {
            const uint32_t w = Bytes{d}.u32(t.window);
            const int mx = int(w & 31) * 8, my = int(w >> 5 & 31) * 8;
            u = (u & ~mx) | (int(w >> 10 & 31) * 8 & mx), v = (v & ~my) | (int(w >> 15 & 31) * 8 & my);
        }
        const int x = kOwnPage * kPageWords + u / (p >> 7 & 3 ? 2 : 4);
        for (size_t i = 0; i < car_.images.size(); ++i) {
            const Image& m = car_.images[i];
            if (m.kind == 2 && x >= m.x && x < m.x + m.w && v >= m.y && v < m.y + m.h) return int(i);
        }
        return -1;
    }

    CarFile& car_;
    std::vector<Use> uses_;
    std::map<int, std::pair<int, int>> to_;
    std::set<uint16_t> names_, cluts_;
};

struct Corner {
    int x = 0, y = 0, z = 0;
};

// Faces for one mesh, in 32nds.
struct Shape {
    std::vector<Corner> at;
    const PaintedFace* face = nullptr;
    float area = 0, up = 0;
};

Shape shape_of(const PaintedPart& p, const PaintedFace& f, Corner by) {
    Shape s;
    s.face = &f;
    for (int c = 0; c < f.corners; ++c) {
        std::array<int, 3> v = p.vertices[f.vertex[size_t(c)]];
        if (p.wheel >= 0 && p.wheel & 1) v[0] = -v[0], v[2] = -v[2];  // see finish() in painted.cpp
        s.at.push_back({v[0] + by.x, v[2] + by.y, -v[1] + by.z});
    }
    const Corner &a = s.at[0], &b = s.at[1], &c = s.at[2];
    const float u[3] = {float(b.x - a.x), float(b.y - a.y), float(b.z - a.z)}, w[3] = {float(c.x - a.x), float(c.y - a.y), float(c.z - a.z)};
    const float n[3] = {u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]};
    s.area = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    s.up = s.area > 0 ? n[2] / s.area : 0;
    return s;
}

size_t bytes_of(const Shape& s) { return (8 + s.at.size() * 8 + (s.at.size() - 2) * 8) * (s.face->one_sided ? 1 : 2); }

// Where the palette of a painted face goes once it is an image of its own.
using Palettes = std::map<uint16_t, uint16_t>;

struct Ball {
    int x = 0, y = 0, z = 0, r = 0;
};

Ball ball_around(const std::vector<Shape>& shapes) {
    Corner lo{1 << 20, 1 << 20, 1 << 20}, hi{-(1 << 20), -(1 << 20), -(1 << 20)};
    for (const Shape& s : shapes)
        for (const Corner& c : s.at)
            lo = {std::min(lo.x, c.x), std::min(lo.y, c.y), std::min(lo.z, c.z)}, hi = {std::max(hi.x, c.x), std::max(hi.y, c.y), std::max(hi.z, c.z)};
    Ball b;
    if (shapes.empty()) return b;
    b = {(lo.x + hi.x) / 2, (lo.y + hi.y) / 2, (lo.z + hi.z) / 2, 0};
    for (const Shape& s : shapes)
        for (const Corner& c : s.at) {
            const double x = c.x - b.x, y = c.y - b.y, z = c.z - b.z;
            b.r = std::max(b.r, int(std::ceil(std::sqrt(x * x + y * y + z * z))));  // hypot rounds differently between systems
        }
    return b;
}

Record mesh_of(const std::vector<Shape>& shapes, const Palettes& palettes, float bright) {
    Record r;
    int faces = 0;
    for (const Shape& s : shapes) faces += s.face->one_sided ? 1 : 2;
    const Ball b = ball_around(shapes);
    put32(r.data, 0), put32(r.data, 0x80050000u | uint32_t(faces));
    for (int v : {b.x, b.y, b.z, 0}) put16(r.data, v);
    put32(r.data, uint32_t(b.r));
    for (const Shape& s : shapes)
        for (int side = 0; side < (s.face->one_sided ? 1 : 2); ++side) {
            const float up = side ? -s.up : s.up, light = bright * (0.86f + 0.14f * up);
            const auto part = [&](int whole) { return uint32_t(std::clamp(int(float(whole) * light), 0, whole * 2 - 1)); };
            const uint32_t colour = part(16) << 11 | part(32) << 5 | part(16);
            // A second time from behind: the game draws one side of a face.
            put32(r.data, 0x340010u | uint32_t(s.at.size()) << 8 | (side ? 0x4000u : 0u));
            r.pages.push_back(r.data.size()), r.cluts.push_back(r.data.size() + 2);
            put16(r.data, s.face->page & 31), put16(r.data, palettes.at(s.face->clut));
            for (const Corner& c : s.at) put16(r.data, c.x), put16(r.data, c.y), put16(r.data, c.z), put16(r.data, int(colour));
            for (size_t k = 0; k + 2 < s.at.size(); ++k) {
                for (size_t c = 0; c < 3; ++c) r.data.push_back(s.face->uv[k + c][0]), r.data.push_back(s.face->uv[k + c][1]);
                put16(r.data, 0);
            }
        }
    return r;
}

Record empty() {
    Record r;
    put32(r.data, 10), put32(r.data, 0);
    return r;
}

// A list with a ball around everything in it.
Record group(const Ball& b, const std::vector<int>& children) {
    Record r;
    put32(r.data, 0x80000001u | uint32_t(children.size()) << 24);
    for (int v : {b.x, b.y, b.z, 1}) put16(r.data, v);
    put32(r.data, uint32_t(b.r));
    for (int c : children) r.to.push_back({r.data.size(), c}), put32(r.data, 0);
    return r;
}

// From here on in 32nds.
Record fine(int child) {
    Record r;
    put32(r.data, 0x81000009u), put32(r.data, 8);
    r.to.push_back({r.data.size(), child});
    put32(r.data, 0);
    return r;
}

float lowest_of(const Vehicle& v) {
    float z = 1e9f;
    for (const Part& p : v.parts)
        if (!p.light)
            for (const Vec3& c : p.vertices) z = std::min(z, p.place.apply(c).z);
    return z;
}

}  // namespace

bool write_psx_car(const Vehicle& car, float length, const std::vector<uint8_t>& host_file, std::vector<uint8_t>& out, std::string& err) {
    CarFile host;
    Vehicle was;
    if (!host.read(host_file, err) || !read_psx_car(host_file, was, err)) return false;
    // The car itself is the first shape of the file's first model.
    const int models = host.pointed(0, 20);
    const int root = models >= 0 ? host.pointed(models, 4) : host.pointed(0, 52);
    const int car_number = host.number(root) & ~31;
    int states = -1, wheels = -1;
    std::vector<int> aerial;
    for (int r : host.under(root)) {
        const int n = host.number(r) - car_number;
        if (host.kind(r) == 6 && n == 0xB) states = r;
        if (host.kind(r) == 6 && n == 0xF) wheels = r;
        if (host.kind(r) == 4 && n >= 7 && n <= 10) aerial.push_back(r);
    }
    int near_far = -1;
    if (states >= 0) near_far = host.pointed(states, 8);
    if (root < 0 || car_number <= 0 || near_far < 0 || host.kind(near_far) != 2 || host.records[size_t(near_far)].data.size() < 36) {
        err = "this Small Brawl car isn't laid out like the others";
        return false;
    }

    // Take the host's body, wheels and aerial out, to see what is left.
    const int nothing = host.add(empty());
    std::map<int, int> hub;  // 0 to 3 as in painted.h: the record that turns that wheel
    if (wheels >= 0) {
        for (int r : host.under(host.pointed(wheels, 8))) {
            const int n = host.number(r) - car_number;
            if (host.kind(r) != 4 || n < 1 || n > 4) continue;
            const Bytes b{host.records[size_t(r)].data};
            hub[(b.s32(28) < 0 ? 2 : 0) + (b.s32(24) > 0 ? 1 : 0)] = r;
        }
        for (size_t k = 0; k < (host.word(wheels, 0) >> 24 & 127); ++k) host.point(wheels, 8 + k * 4, nothing);
    }
    for (int r : aerial)
        for (auto& t : host.records[size_t(r)].to)
            if (host.kind(t.second) == 0) t.second = nothing;
    const size_t state_count = host.word(states, 0) >> 24 & 127;
    for (size_t k = 0; k < state_count; ++k)
        if (k < 3 || k == 4) host.point(states, 8 + k * 4, nothing);

    KeptImages kept(host, host.under(0));
    const int rows = std::min(kept.place(), 240);
    if (rows < 96) {
        err = "there's no room for the vehicle's textures";
        return false;
    }
    kept.move();

    PaintedCar painted;
    if (!paint_car(car, length * kFine, kOwnPage * kPageWords, 0, kPageWords, rows, painted, err, false, kPalettes)) return false;

    // Its palettes become images of their own, below the host's.
    int free_row = 0;
    for (const Image& i : host.images)
        if (i.kind == 1 || i.kind == 4) free_row = std::max(free_row, i.y + i.h);
    Palettes palettes;
    int picture_rows = rows;
    for (const PaintedModel* m : {&painted.near, &painted.far})
        for (const PaintedPart& p : m->parts)
            for (const PaintedFace& f : p.faces) {
                picture_rows = std::min(picture_rows, f.clut >> 6);
                if (palettes.count(f.clut)) continue;
                Image i;
                i.kind = 1, i.depth = 2;
                i.name = {uint16_t(0xF000 + palettes.size()), 0, 0, 0};
                i.y = free_row++, i.w = 16, i.h = 1;
                const size_t from = size_t((f.clut >> 6) * kPageWords + (f.clut & 63) * 16 - kOwnPage * kPageWords);
                i.pixels.assign(painted.picture.begin() + long(from), painted.picture.begin() + long(from + 16));
                palettes[f.clut] = uint16_t(i.y << 6);
                host.images.push_back(std::move(i));
            }
    Image skin;
    skin.kind = 2;
    skin.name = {0xF0FF, 0, 0, 0};
    skin.x = kOwnPage * kPageWords, skin.w = kPageWords, skin.h = picture_rows;
    skin.pixels.assign(painted.picture.begin(), painted.picture.begin() + long(kPageWords * picture_rows));
    host.images.insert(host.images.begin(), std::move(skin));

    // It stands where the host stood.
    int low = 1 << 20;
    for (const PaintedPart& p : painted.near.parts)
        for (const auto& v : p.vertices) low = std::min(low, -v[1] - (p.wheel >= 0 ? p.middle[1] : 0));
    Vec3 from, to;
    was.body(from, to);
    const Corner by{0, int(std::lround((from.y + to.y) / 2 * kFine)), int(std::lround(lowest_of(was) * kFine)) - low};

    const bool turn = hub.size() == 4;
    std::array<std::vector<Shape>, 4> round;
    std::array<Corner, 4> middle{};
    const auto shapes_of = [&](const PaintedModel& m, bool all) {
        std::vector<Shape> s;
        for (const PaintedPart& p : m.parts) {
            const bool wheel = p.wheel >= 0 && p.wheel < 4;
            const Corner at{p.middle[0], p.middle[2], -p.middle[1]};
            for (const PaintedFace& f : p.faces) {
                if (wheel && turn && !all) {
                    middle[size_t(p.wheel)] = {at.x + by.x, at.y + by.y, at.z + by.z};
                    round[size_t(p.wheel)].push_back(shape_of(p, f, {}));
                } else {
                    const Corner c = p.wheel >= 0 ? at : Corner{};
                    s.push_back(shape_of(p, f, {c.x + by.x, c.y + by.y, c.z + by.z}));
                }
            }
        }
        return s;
    };
    std::vector<Shape> near = shapes_of(painted.near, false), far = shapes_of(painted.far, true);
    // The smallest faces go first when the whole is too much.
    size_t room = kMostModel - 800;
    for (int r : host.under(0)) room -= std::min(room, host.records[size_t(r)].data.size());
    const auto trim = [](std::vector<Shape>& list, size_t most) {
        std::stable_sort(list.begin(), list.end(), [](const Shape& a, const Shape& b) { return a.area > b.area; });
        size_t sum = 0, n = 0;
        while (n < list.size() && sum + bytes_of(list[n]) <= most) sum += bytes_of(list[n++]);
        list.resize(n);
        return sum;
    };
    size_t far_room = room / 3;
    far_room = trim(far, far_room / 2) * 2;  // the wreck is the far one again, burnt
    // The body and the wheels each give up the same share.
    std::array<std::vector<Shape>*, 5> whole{&near, &round[0], &round[1], &round[2], &round[3]};
    size_t wanted = 0;
    for (const auto* list : whole)
        for (const Shape& s : *list) wanted += bytes_of(s);
    for (auto* list : whole) {
        size_t own = 0;
        for (const Shape& s : *list) own += bytes_of(s);
        trim(*list, wanted <= room - far_room ? own : size_t(double(own) * double(room - far_room) / double(wanted)));
    }

    // The game counts a mesh's faces in one byte.
    const auto meshes = [&](const std::vector<Shape>& s, float bright) {
        std::vector<int> list;
        for (size_t k = 0; k < s.size(); k += 100)
            list.push_back(host.add(mesh_of({s.begin() + long(k), s.begin() + long(std::min(s.size(), k + 100))}, palettes, bright)));
        return host.add(group(ball_around(s), list));
    };
    const auto fine_mesh = [&](const std::vector<Shape>& s, float bright) { return host.add(fine(meshes(s, bright))); };
    const int close = fine_mesh(near, 1), away = fine_mesh(far, 1), burnt = fine_mesh(far, 0.25f);
    Record both = host.records[size_t(near_far)];
    both.to.clear(), both.pages.clear(), both.cluts.clear();
    const int body = host.add(std::move(both));
    host.point(body, 16, close);
    host.point(body, 24, away);
    host.point(body, 32, away);
    for (size_t k = 0; k < state_count; ++k)
        if (k < 3 || k == 4) host.point(states, 8 + k * 4, k == 4 ? burnt : body);

    if (!hub.empty()) {
        std::vector<int> turning;
        for (const auto& [which, r] : hub) {
            Record h = host.records[size_t(r)];
            h.data.resize(40), h.to.clear(), h.pages.clear(), h.cluts.clear();
            set32(h.data, 0, (host.word(r, 0) & 0x80FFFFFFu) | 0x01000000u);
            int shown = nothing;
            if (turn && !round[size_t(which)].empty()) {
                const Corner& m = middle[size_t(which)];
                set32(h.data, 24, uint32_t(m.x)), set32(h.data, 28, uint32_t(m.y)), set32(h.data, 32, uint32_t(m.z));
                shown = meshes(round[size_t(which)], 1);
            }
            const int added = host.add(std::move(h));
            host.point(added, 36, shown);
            turning.push_back(added);
        }
        const int all = host.add(fine(host.add(group({0, 0, 0, int(length * kFine)}, turning))));
        for (size_t k = 0; k < (host.word(wheels, 0) >> 24 & 127); ++k)
            if (k < 2) host.point(wheels, 8 + k * 4, all);
    }
    return host.write(out, err);
}

}  // namespace nativetm::vehicles
