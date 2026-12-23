// Vehicle models: reading them, and drawing the preview. The car here is made
// up; no game's data is in the tests.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "car.h"
#include "dmd.h"
#include "engine.h"
#include "shown.h"
#include "imported.h"
#include "online.h"
#include "mr.h"
#include "painted.h"
#include "port.h"
#include "psxcar.h"
#include "share.h"
#include "sounds.h"
#include "preview.h"
#include "../testing.h"
#include "garage.h"

using namespace nativetm::vehicles;

namespace {
using Bytes = std::vector<uint8_t>;
constexpr uint32_t kBase = 0x80020000u;

struct File {
    Bytes b;
    void w(uint32_t v) {
        for (int i = 0; i < 4; ++i) b.push_back(uint8_t(v >> (8 * i)));
    }
    void h(int v) {
        b.push_back(uint8_t(v));
        b.push_back(uint8_t(v >> 8));
    }
    void set(size_t at, uint32_t v) {
        for (size_t i = 0; i < 4; ++i) b[at + i] = uint8_t(v >> (8 * i));
    }
    // Addresses point 16 bytes past the start of a record.
    uint32_t address(size_t record) const { return kBase + uint32_t(record) + 16; }

    size_t square(int half_x, int half_z) {  // four corners, standing across y = 0
        const size_t at = b.size();
        for (int k = 0; k < 4; ++k) h(k & 1 ? half_x : -half_x), h(0), h(k & 2 ? -half_z : half_z), h(0);
        return at;
    }
    size_t disc(int r) {  // eight corners, thin in x
        const size_t at = b.size();
        for (int k = 0; k < 8; ++k)
            h(k & 1 ? 2 : -2), h(int(std::lround(r * std::cos(k * 0.785398)))), h(int(std::lround(r * std::sin(k * 0.785398)))), h(0);
        return at;
    }
    size_t textured(int a, int c, int d, int e, uint32_t page, uint32_t command = 0x2C, uint32_t window = 0,
                    uint32_t kind = 0x158C0000u) {
        const size_t at = b.size();
        w(window ? 0x090A0184u : 0x09090104u);
        h(a), h(c), h(d), h(e);
        w(kind);
        w(command << 24 | 0x808080u);
        w(0x0000), w(page << 16 | 0x0003), w(0x0300), w(0x0303);
        if (window) w(window);
        return at;
    }
    size_t plain(int a, int c, int d, uint32_t colour) {
        const size_t at = b.size();
        w(0x04050100u);
        h(a), h(c), h(d), h(0);
        w(0x148B0000u);
        w(0x20000000u | colour);
        return at;
    }
    size_t mesh(size_t corners, size_t faces, uint32_t n) {
        const size_t at = b.size();
        w(0xFF00), w(address(corners)), w(0), w(address(faces)), w(n);
        return at;
    }
    size_t node(uint32_t kind, uint32_t x, uint32_t y, uint32_t z, std::vector<uint32_t> payload) {
        const size_t at = b.size();
        w(kind), w(x), w(y), w(z);
        for (uint32_t v : payload) w(v);
        return at;
    }
};

// A body with a near and a far level, one wheel, a moved flag and a beam.
Bytes model() {
    File f;
    f.w(0x50535844), f.w(0x43), f.w(1), f.w(kBase + 0x10), f.w(3), f.w(kBase + 0x28), f.w(1), f.w(0);
    const size_t body = f.square(50, 20), wheel = f.disc(10), flag = f.square(5, 5);
    const size_t near_faces = f.textured(0, 1, 2, 3, 0x0080);
    f.plain(0, 1, 2, 0x0000FF);
    const size_t far_faces = f.plain(0, 1, 2, 0x00FF00), wheel_faces = f.textured(0, 1, 2, 3, 0x0001);
    f.textured(4, 5, 6, 7, 0x0001);
    const size_t beam_faces = f.textured(0, 1, 2, 3, 0x00A0, 0x2E);
    const size_t near_mesh = f.mesh(body, near_faces, 2), far_mesh = f.mesh(body, far_faces, 1);
    const size_t wheel_mesh = f.mesh(wheel, wheel_faces, 2), flag_mesh = f.mesh(flag, near_faces, 1);
    const size_t beam_mesh = f.mesh(body, beam_faces, 1);
    // Each level: up to this far, from this far, its shape.
    const size_t near_level = f.node(40000, 0, f.address(near_mesh), 0, {});
    const size_t far_level = f.node(90000, 40000, f.address(far_mesh), 0, {});
    const size_t levels = f.node(0x602, 0, 0, 0, {2, f.address(far_level), f.address(near_level)});
    // Turned a quarter about z, and 30, 40, -5 away.
    const size_t turned = f.node(0xB20B05, 0xF0000000u, 0x10000000u, 0, {0, 0x1000, 30, 40, uint32_t(-5), 0x1010000, f.address(wheel_mesh)});
    const size_t moved = f.node(0xB04, 0, 0, 30, {0x10000, f.address(flag_mesh)});
    const size_t car = f.node(0x701, 0, 0, 0,
                              {0, 4, f.address(levels), f.address(turned), f.address(moved), f.address(beam_mesh)});
    const size_t wreck = f.node(0x701, 0, 0, 0, {0, 1, f.address(far_mesh)});
    const size_t states = f.node(0xB10509, 0x20000, 0, 0, {f.address(car), f.address(wreck)});
    const size_t root = f.node(0xB00701, 0, 0, 0, {0, 2, f.address(states), f.address(far_mesh)});
    f.set(28, f.address(root));
    return f.b;
}

// Two images: 8-bit 4x4 (red, one corner clear) and 4-bit 4x4 blue.
Bytes textures() {
    File f;
    f.w(0x50535854), f.w(0x43), f.w(1), f.w(2), f.w(111), f.w(222);
    f.w(8 + 12 + 512 + 12 + 16), f.w(0x10), f.w(9);
    f.w(12 + 512), f.w(0), f.h(256), f.h(1);
    for (int i = 0; i < 256; ++i) f.h(i == 1 ? 0x001F : 0);
    f.w(12 + 16), f.w(0), f.h(2), f.h(4);
    for (int i = 0; i < 16; ++i) f.b.push_back(i == 15 ? 0 : 1);
    f.w(8 + 12 + 32 + 12 + 8), f.w(0x10), f.w(8);
    f.w(12 + 32), f.w(0), f.h(16), f.h(1);
    for (int i = 0; i < 16; ++i) f.h(i == 2 ? 0x7C00 : 0);
    f.w(12 + 8), f.w(0), f.h(1), f.h(4);
    for (int i = 0; i < 4; ++i) f.h(0x2222);
    return f.b;
}

Vehicle car() {
    Vehicle v;
    std::string err;
    CHECK(read_dmd(model(), textures(), 0, v, err));
    return v;
}
}  // namespace

// Closed again at once: Windows won't delete a file that is still open.
static std::string contents_of(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

TEST(only_the_close_whole_car_is_read) {
    const Vehicle v = car();
    CHECK_EQ(int(v.parts.size()), 4);  // body, wheel, flag, beam: no far level, wreck or effect
    if (v.parts.size() != 4) return;
    CHECK_EQ(int(v.parts[0].faces.size()), 2);
    CHECK_EQ(int(v.parts[0].vertices.size()), 4);
    CHECK_EQ(int(v.parts[0].vertices[1].x), 50);
    CHECK_EQ(int(v.parts[0].vertices[0].z), 20);
    CHECK(v.parts[3].light);
    CHECK(!v.parts[0].light);
}

TEST(parts_are_put_in_their_place) {
    const Vehicle v = car();
    if (v.parts.size() != 4) return;
    CHECK(v.parts[1].wheel);
    CHECK(!v.parts[0].wheel);
    CHECK(!v.parts[2].wheel);
    const Vec3 p = v.parts[1].place.apply({10, 0, 0});  // along x, turned to y
    CHECK_EQ(int(std::lround(p.x)), 30);
    CHECK_EQ(int(std::lround(p.y)), 50);
    CHECK_EQ(int(std::lround(p.z)), -5);
    CHECK_EQ(int(v.parts[2].place.t.z), 30);
    CHECK_EQ(int(v.high.z), 35);  // the flag's top
    CHECK_EQ(int(v.low.x), -50);
}

TEST(a_picture_that_faces_you_is_read_and_drawn) {
    // One corner number is its middle; the next two are half its size.
    File f;
    f.w(0x50535844), f.w(0x43), f.w(1), f.w(kBase + 0x10), f.w(3), f.w(kBase + 0x28), f.w(1), f.w(0);
    const size_t body = f.square(50, 20);
    const size_t faces = f.textured(0, 1, 2, 3, 0x0080);
    f.textured(1, 6, 8, 2, 0x0080, 0x2C, 0, 0x15880000u);
    const size_t mesh = f.mesh(body, faces, 2);
    const size_t car = f.node(0x701, 0, 0, 0, {0, 1, f.address(mesh)});
    f.set(28, f.address(f.node(0xB00701, 0, 0, 0, {0, 1, f.address(car)})));
    Vehicle v;
    std::string err;
    CHECK(read_dmd(f.b, textures(), 0, v, err));
    CHECK(v.parts.size() == 1 && v.parts[0].faces.size() == 2);
    if (v.parts.size() != 1 || v.parts[0].faces.size() != 2) return;
    CHECK(!v.parts[0].faces[0].facing);
    const Face& face = v.parts[0].faces[1];
    CHECK(face.facing);
    float low = 1e9f, high = -1e9f, left = 1e9f, right = -1e9f;
    for (uint16_t k : face.vertex) {
        const Vec3 p = v.parts[0].vertices[k];
        low = std::min(low, p.z), high = std::max(high, p.z), left = std::min(left, p.x), right = std::max(right, p.x);
    }
    // About corner 1, at 50, 20.
    CHECK_EQ(int(left), 44);
    CHECK_EQ(int(right), 56);
    CHECK_EQ(int(low), 12);
    CHECK_EQ(int(high), 28);
    // From the side the body is a line, and the picture as wide as ever.
    v.parts[0].faces.erase(v.parts[0].faces.begin());
    const auto drawn = [&](float turn) {
        Image out;
        draw_preview(v, {turn, 0, 0}, 80, 60, out);
        int n = 0;
        for (uint32_t c : out.pixels) n += (c >> 24) > 128;
        return n;
    };
    CHECK(drawn(0) > 20);
    CHECK(std::abs(drawn(0) - drawn(1.57f)) <= drawn(0) / 5);
    // It stays one when its car goes to another game.
    Bytes dmd, tms;
    Vehicle back;
    CHECK(port_to_tm2(v, 1, 77, model(), textures(), dmd, tms, err));
    CHECK(read_dmd(dmd, tms, 0, back, err));
    CHECK(!back.parts.empty() && !back.parts[0].faces.empty());
    if (back.parts.empty() || back.parts[0].faces.empty()) return;
    CHECK(back.parts[0].faces[0].facing);
}

TEST(a_dark_backing_goes_behind_its_panel) {
    // Paint with holes for the wheels, and a black sheet in the very same place.
    Vehicle v;
    v.textures = {{16, 16, std::vector<uint32_t>(256, 0xFF0000FFu)}, {16, 16, std::vector<uint32_t>(256, 0xFF050505u)}};
    Part p;
    for (float x : {-20.f, 20.f})
        for (int k = 0; k < 4; ++k) p.vertices.push_back({x, k & 1 ? 50.f : -50.f, k & 2 ? 0.f : 20.f});
    const auto face = [](uint16_t from, int texture, float size) {
        Face f;
        f.corners = 4, f.texture = texture;
        for (uint16_t k = 0; k < 4; ++k) f.vertex[k] = uint16_t(from + k), f.uv[k] = {k & 1 ? size : 0, k & 2 ? size : 0};
        return f;
    };
    p.faces = {face(0, 0, 15), face(0, 1, 6), face(4, 1, 6)};
    v.parts = {p};
    v.measure();
    v.sink_backings();
    const Part& q = v.parts[0];
    CHECK_EQ(int(q.vertices[q.faces[0].vertex[0]].x), -20);
    CHECK_EQ(int(q.vertices[q.faces[1].vertex[0]].x), -18);  // toward the middle
    CHECK_EQ(int(q.vertices[q.faces[2].vertex[0]].x), 20);  // a black panel with nothing over it stays
}

TEST(a_dark_backing_of_a_bent_panel_goes_behind_it) {
    Vehicle v;
    v.textures = {{16, 16, std::vector<uint32_t>(256, 0xFF0000FFu)}, {16, 16, std::vector<uint32_t>(256, 0xFF050505u)}};
    Part p;
    p.vertices = {{-20, -50, 20}, {-20, 50, 20}, {-20, -50, 0}, {-8, 50, 0}, {20, 0, 0}};
    Face paint, black;
    paint.corners = black.corners = 4;
    paint.vertex = {3, 1, 2, 0}, black.vertex = {0, 1, 2, 3};  // listed from another corner
    for (size_t k = 0; k < 4; ++k) paint.uv[k] = {k & 1 ? 15.f : 0.f, k & 2 ? 15.f : 0.f}, black.uv[k] = {0, 0};
    paint.texture = 0, black.texture = 1;
    p.faces = {paint, black};
    v.parts = {p};
    v.measure();
    v.sink_backings();
    CHECK_EQ(int(v.parts[0].vertices[v.parts[0].faces[1].vertex[0]].x), -18);
    CHECK_EQ(int(v.parts[0].vertices[v.parts[0].faces[0].vertex[1]].x), -20);
}

TEST(an_aerial_stands_on_its_car) {
    Vehicle v;
    const auto box = [](float x, float y, float low, float high) {
        Part p;
        for (int k = 0; k < 8; ++k) p.vertices.push_back({k & 1 ? x : -x, k & 2 ? y : -y, k & 4 ? high : low});
        p.faces.resize(size_t(6 * x));
        return p;
    };
    v.parts = {box(1, 1, 80, 120), box(1, 1, 120, 160), box(20, 40, 0, 30)};
    v.measure();
    v.seat_aerial();
    CHECK_EQ(int(v.parts[0].place.t.z), -50);
    CHECK_EQ(int(v.parts[1].place.t.z), -50);  // all of it moves
    CHECK_EQ(int(v.parts[2].place.t.z), 0);
    CHECK_EQ(int(v.high.z), 110);
    v.seat_aerial();  // on it already
    CHECK_EQ(int(v.parts[0].place.t.z), -50);
}

TEST(textures_become_colours) {
    const Vehicle v = car();
    if (v.parts.size() != 4) return;
    const Face& f = v.parts[0].faces[0];
    CHECK_EQ(f.corners, 4);
    CHECK(f.texture >= 0);
    if (f.texture < 0) return;
    const Texture& t = v.textures[size_t(f.texture)];
    CHECK_EQ(t.width, 4);
    CHECK_EQ(t.pixels[0], 0xFF0000FFu);  // red
    CHECK_EQ(t.pixels[15], 0u);          // a hole
    CHECK_EQ(int(f.uv[3][0]), 3);
    CHECK_EQ(v.parts[0].faces[1].texture, -1);
    CHECK_EQ(v.parts[0].faces[1].corners, 3);
    const Face& w = v.parts[1].faces[0];
    CHECK_EQ(v.textures[size_t(w.texture)].pixels[5], 0xFFFF0000u);  // blue
}

TEST(a_model_without_its_textures_still_reads) {
    Vehicle v;
    std::string err;
    CHECK(read_dmd(model(), {}, 0, v, err));
    CHECK_EQ(int(v.textures.size()), 0);
    CHECK_EQ(int(v.parts.size()), 4);
}

TEST(broken_files_are_refused_or_read_as_far_as_they_go) {
    Vehicle v;
    std::string err;
    CHECK(!read_dmd({}, {}, 0, v, err));
    CHECK(!read_dmd(model(), {}, 1, v, err));
    CHECK(!read_dmd(model(), {}, -1, v, err));
    CHECK_EQ(dmd_model_count({}), 0);
    CHECK_EQ(dmd_model_count(model()), 1);
    const Bytes m = model(), t = textures();
    for (size_t n = 0; n < m.size(); n += 3) read_dmd(Bytes(m.begin(), m.begin() + long(n)), t, 0, v, err);
    for (size_t n = 0; n < t.size(); n += 3) read_dmd(m, Bytes(t.begin(), t.begin() + long(n)), 0, v, err);
    // Any one word replaced: a loop, a wild address, a huge count.
    for (size_t at = 0; at + 4 <= m.size(); at += 4)
        for (uint32_t bad : {0xFFFFFFFFu, kBase + 0x10u, kBase + uint32_t(m.size()), uint32_t(at) + kBase + 16u, 0x7FFFFFFFu}) {
            File f{m};
            f.set(at, bad);
            read_dmd(f.b, t, 0, v, err);
            Image out;
            if (at % 64 == 0) draw_preview(v, {}, 8, 8, out);
        }
    for (size_t at = 0; at + 4 <= t.size(); at += 4) {
        File f{t};
        f.set(at, 0xFFFFFFFFu);
        read_dmd(m, f.b, 0, v, err);
    }
}

TEST(the_preview_shows_the_whole_car_and_nothing_else) {
    const Vehicle v = car();
    Image out;
    for (float turn : {0.f, 0.8f, 1.57f, 3.f, 5.f}) {
        draw_preview(v, {turn, 0.35f, 0}, 80, 60, out);
        CHECK_EQ(int(out.pixels.size()), 80 * 60);
        int drawn = 0;
        bool edge = false;
        for (int y = 0; y < 60; ++y)
            for (int x = 0; x < 80; ++x)
                if (out.pixels[size_t(y * 80 + x)] >> 24) {
                    ++drawn;
                    edge = edge || x == 0 || y == 0 || x == 79 || y == 59;
                }
        CHECK(drawn > 8);  // it is thin from the side
        CHECK(!edge);
    }
    // The wheels roll without the car moving.
    Image rolled;
    draw_preview(v, {1.2f, 0.35f, 0}, 80, 60, out);
    draw_preview(v, {1.2f, 0.35f, 0.4f}, 80, 60, rolled);
    CHECK(out.pixels != rolled.pixels);
    draw_preview(Vehicle{}, {}, 10, 10, out);
    CHECK_EQ(out.pixels[55], 0u);
}

TEST(a_stats_mod_shows_in_the_garage) {
    using namespace nativetm::vehicles;
    const std::vector<NamedNumber> n = {{"axel.armor", 100}, {"axel.top_speed", 50}, {"axel.top_speed", 50},
                                        {"twister.armor", 200}};
    const auto plain = garage_stats("axel", n, stats_template(n));
    CHECK_EQ(int(plain.size()), 2);
    CHECK(!plain[0].changed());
    CHECK(plain[0].share > 0.49f && plain[0].share < 0.51f);
    CHECK(plain[1].label == "Top speed");
    const auto modded = garage_stats("axel", n, "[axel]\r\narmor = 400 # tough\ntop_speed = fast\n[twister]\narmor = 1\n");
    CHECK_EQ(int(modded[0].value), 400);
    CHECK_EQ(int(modded[0].original), 100);
    CHECK(modded[0].changed());
    CHECK(!modded[1].changed());  // not a number
    CHECK(garage_stats("nobody", n, "").empty());
    CHECK_EQ(changed_numbers(n, "[axel]\narmor = 400\ntop_speed = 50\n[nobody]\narmor = 3\n"), 1);
}

TEST(bio_pages_are_read) {
    using namespace nativetm::vehicles;
    std::vector<uint8_t> t = {0x10, 0, 0, 0, 2, 0, 0, 0, 20, 0, 0, 0, 0, 0, 0, 0, 2, 0, 1, 0, 0x1f, 0, 0, 0x7c};
    Page p;
    CHECK(read_page(t, p));
    CHECK_EQ(p.width, 2);
    CHECK(p.pixels[0] == 0xFF0000FFu);
    CHECK(p.pixels[1] == 0xFFFF0000u);
    t.pop_back();
    CHECK(!read_page(t, p));
}

TEST(a_missing_model_says_so) {
    using namespace nativetm::vehicles;
    CHECK_EQ(int(garage_vehicles("tm1").size()), 12);
    CHECK_EQ(int(garage_vehicles("tm2").size()), 15);
    Vehicle v;
    std::string err;
    CHECK(!load_garage_car(garage_vehicles("tm2")[0], [](const std::string&, std::vector<uint8_t>&) { return false; }, v, err));
    CHECK(!err.empty());
}

namespace {
// A square body with a picture on it and one square wheel, as each of the
// later games would keep it. The picture is all one red.
void picture(File& f) {  // at 640, 0: 16 by 4 words; its palette is its last row
    f.h(640), f.h(0), f.h(16), f.h(4);
    for (int i = 0; i < 48; ++i) f.h(0x1111);
    for (int i = 0; i < 16; ++i) f.h(i == 1 ? 0x001F : 0);
}
constexpr uint32_t kPalette = 3 * 64 + 40;  // 640 / 16, row 3
void face20(File& f, uint32_t command) {
    f.w(command << 24), f.w(kPalette << 16), f.w(0x000A0002u), f.w(0x02020200u), f.w(0x03020100u);
}
void corners(File& f, int half) {  // y is down in the file
    for (int k = 0; k < 4; ++k) f.h(k & 1 ? half : -half), f.h(k & 2 ? half : -half), f.h(7), f.h(0);
}

Bytes car_file() {
    File f;
    f.w(0x18), f.w(0x18), f.w(0), f.w(0), f.w(0), f.w(0);
    f.w(8), f.w(0), f.w(2), f.w(3), f.w(8);
    for (int i = 0; i < 6; ++i) f.w(0);
    const auto part = [&](int face, int faces, int corner, int x, int y, int z, int flag) {
        for (int i = 0; i < 2; ++i) f.h(face), f.h(faces), f.h(corner), f.h(4);
        f.h(x), f.h(y), f.h(z), f.b.push_back(uint8_t(flag)), f.b.push_back(0);
    };
    part(0, 2, 0, 50, 60, 70, 0);     // drawn where its corners are
    part(2, 1, 4, 100, 10, -30, 1);   // about its middle
    face20(f, 0x2C);
    for (int i = 0; i < 5; ++i) f.w(0xCDCDCDCDu);  // one left empty
    face20(f, 0x2C);
    corners(f, 40), corners(f, 8);
    f.set(16, uint32_t(f.b.size()));
    picture(f);
    return f.b;
}

void name_of(File& f, const std::string& n) {
    for (char c : n) f.b.push_back(uint8_t(c));
    for (size_t i = n.size(); i % 4 != 0 || i == n.size(); ++i) f.b.push_back(0);
}
size_t padded(const std::string& n) { return (n.size() / 4 + 1) * 4; }
void node(File& f, const std::string& n, int nodes, int values) {
    f.b.push_back(uint8_t(padded(n))), f.b.push_back(uint8_t(nodes)), f.h(values), name_of(f, n);
}
void value(File& f, const std::string& n, const Bytes& v, bool packed = false) {
    File body;
    if (packed) {  // zlib, stored as it is
        body.h(0x0178), body.b.push_back(1), body.h(int(v.size())), body.h(int(~v.size()));
    }
    body.b.insert(body.b.end(), v.begin(), v.end());
    if (packed) body.w(0);
    f.b.push_back(uint8_t(padded(n))), f.b.push_back(3), f.h(0xFFFF);
    f.w(uint32_t(body.b.size())), f.w(packed ? uint32_t(v.size()) : 0);
    name_of(f, n);
    f.b.insert(f.b.end(), body.b.begin(), body.b.end());
    while (f.b.size() % 4) f.b.push_back(0);
}
Bytes mr_file() {
    File f, image, faces, points, body, wheel;
    picture(image);
    for (int i = 0; i < 2; ++i) face20(faces, 0), faces.b[size_t(i) * 24] = 0x2C, faces.w(0);
    corners(points, 40), corners(points, 8);
    const auto group = [](File& g, int face, int corner, int x, int y, int z, int flag) {
        for (int i = 0; i < 2; ++i) g.h(face), g.h(1), g.h(corner), g.h(4), g.h(0), g.h(0);
        g.h(x), g.h(y), g.h(z), g.h(flag);
    };
    group(body, 0, 0, 50, 60, 70, 0), group(wheel, 1, 4, 100, 10, -30, 1);
    f.w(0xCCCC0067u);
    node(f, "Root", 1, 0);
    node(f, "display", 1, 1);
    value(f, "car.bit", image.b, true);
    node(f, "resolution", 1, 2);
    value(f, "FaceList", faces.b), value(f, "VertexList", points.b, true);
    node(f, "r0", 1, 0);
    node(f, "Groups", 0, 2);
    value(f, "base", body.b), value(f, "rl_wheel", wheel.b);
    return f.b;
}

Bytes psx_file() {
    File f;
    constexpr uint32_t base = 0x80015800u;
    f.w(0xBABECAFEu), f.w(20), f.w(0), f.w(0), f.w(0);
    f.w(2), f.w(0), f.w(0xE2000000u), f.w(0x00001234u), f.w(0);
    picture(f);
    f.w(0xFFFFFFFFu);
    f.set(8, uint32_t(f.b.size() - 20));
    const size_t m = f.b.size();
    const auto here = [&] { return base + uint32_t(f.b.size() - m); };
    f.set(12, uint32_t(m));
    f.w(0xDEADBEEFu), f.w(0), f.w(0), f.w(base), f.w(3), f.w(base + 32), f.w(0), f.w(0);
    f.w(0), f.w(0), f.w(0), f.w(0), f.w(1), f.w(0);
    const auto mesh = [&](int half, uint32_t kind) {
        const uint32_t at = here();
        f.w(0), f.w(0x80050001u), f.w(0), f.w(0), f.w(0);
        f.w(0x00340410u | (kind ? 0u : 0x20u));
        f.w(kPalette << 16 | (kind ? kind : 0x0Au));
        for (int k = 0; k < 4; ++k) f.h(k & 1 ? half : -half), f.h(7), f.h(k & 2 ? half : -half), f.h(0x8410);
        f.w(0), f.w(2), f.w(2), f.w(0x0202);
        if (!kind) f.w(0xE2000000u);
        return at;
    };
    const auto move = [&](uint32_t to, int x, int y, int z) {
        const uint32_t at = here();
        f.w(0x81000004u), f.h(4096), f.h(0), f.h(0), f.h(0), f.h(4096), f.h(0), f.h(0), f.h(0), f.h(4096), f.h(0);
        f.w(uint32_t(x)), f.w(uint32_t(y)), f.w(uint32_t(z)), f.w(to);
        return at;
    };
    const auto scale = [&](uint32_t mode, uint32_t to) {
        const uint32_t at = here();
        f.w(0x81000009u), f.w(mode), f.w(to);
        return at;
    };
    const uint32_t body = mesh(40 * 32, 0), wheel = mesh(8, 0x1234);
    const uint32_t placed = move(scale(3, move(wheel, 999, 999, 999)), 100 * 32, 30 * 32, -10 * 32);
    const uint32_t both = here();
    f.w(0x82000001u), f.w(0), f.w(0), f.w(0), f.w(body), f.w(placed);
    const uint32_t root = scale(8, both);
    f.set(m + 52, root);
    f.set(16, uint32_t(f.b.size() - m));
    return f.b;
}

using ReadFile = bool (*)(const Bytes&, Vehicle&, std::string&);
void check_later_game(const Bytes& file, ReadFile read) {
    Vehicle v;
    std::string err;
    CHECK(read(file, v, err));
    CHECK(v.parts.size() == 2);
    if (v.parts.size() != 2) return;
    const Vec3 b = v.parts[0].place.apply(v.parts[0].vertices[0]), w = v.parts[1].place.apply(v.parts[1].vertices[0]);
    CHECK(std::fabs(b.x + 40) < 0.1f);
    CHECK(std::fabs(std::fabs(b.z) - 40) < 0.1f);
    CHECK(std::fabs(w.x - 92) < 0.1f);
    CHECK(std::fabs(w.y - (30 * (read == read_psx_car ? 1 : -1) + 7 * (read == read_psx_car ? 1.f : 1.f))) < 0.1f);
    const Face& f = v.parts[0].faces[0];
    CHECK(v.parts[0].faces.size() == (read == read_psx_car ? 2u : 1u));
    CHECK(f.texture >= 0);
    if (f.texture >= 0) CHECK(v.textures[size_t(f.texture)].pixels[0] == 0xFF0000FFu);
    CHECK(int(f.colour[0][1]) == 128);

    Bytes cut = file;  // cut short anywhere, or scribbled over: never a crash
    for (size_t n = 0; n < file.size(); n += 3) {
        cut.assign(file.begin(), file.begin() + long(n));
        read(cut, v, err);
    }
    uint32_t seed = 7;
    for (int i = 0; i < 3000; ++i) {
        cut = file;
        for (int k = 0; k < 4; ++k) {
            seed = seed * 1103515245u + 12345u;
            cut[(seed >> 8) % cut.size()] = uint8_t(seed >> 3);
        }
        read(cut, v, err);
    }
}
}  // namespace

TEST(twisted_metal_3_cars_are_read) { check_later_game(car_file(), read_car); }
TEST(twisted_metal_4_cars_are_read) { check_later_game(mr_file(), read_mr_car); }
TEST(small_brawl_cars_are_read) { check_later_game(psx_file(), read_psx_car); }

TEST(bios_with_a_palette_are_read) {
    File f;
    f.w(0x10), f.w(9), f.w(12 + 512), f.h(0), f.h(480), f.h(256), f.h(1);
    for (int i = 0; i < 256; ++i) f.h(i == 2 ? 0x001F : 0);
    f.w(12 + 4), f.h(640), f.h(0), f.h(1), f.h(2), f.h(0x0002), f.h(0x0200);
    Page p;
    CHECK(read_page(f.b, p));
    CHECK(p.width == 2);
    CHECK(p.height == 2);
    CHECK(p.pixels == (std::vector<uint32_t>{0xFF0000FFu, 0xFF000000u, 0xFF000000u, 0xFF0000FFu}));
    f.b.resize(200);
    CHECK(!read_page(f.b, p));
}

TEST(one_number_changes_and_the_rest_stays) {
    const std::string file = "# mine\n[axel]\n#armor = 100\nspeed = 5   # fast\n\n[minion]\narmor = 7\n";
    CHECK(with_number(file, "axel.armor", 130, 100) ==
          "# mine\n[axel]\narmor = 130\nspeed = 5   # fast\n\n[minion]\narmor = 7\n");
    CHECK(with_number(file, "axel.speed", 9, 4) ==
          "# mine\n[axel]\n#armor = 100\nspeed = 9  # fast\n\n[minion]\narmor = 7\n");
    CHECK(with_number(file, "minion.armor", 8, 8) ==
          "# mine\n[axel]\n#armor = 100\nspeed = 5   # fast\n\n[minion]\n#armor = 8\n");
    CHECK(with_number(file, "axel.grip", 3, 2) ==
          "# mine\n[axel]\n#armor = 100\nspeed = 5   # fast\ngrip = 3\n\n[minion]\narmor = 7\n");
    CHECK(with_number("", "axel.grip", 3, 2) == "[axel]\ngrip = 3\n");
}

TEST(sound_banks_are_read) {
    File block;  // two blocks: a filter-less ramp, then the end
    block.h(0x000C), block.w(0x77777777u), block.w(0x77777777u), block.w(0x77777777u), block.h(0x7777);
    for (int i = 0; i < 4; ++i) block.b.insert(block.b.end(), block.b.begin(), block.b.begin() + 16);
    block.b[block.b.size() - 15] = 3;
    File vab;
    vab.w(0x56414270u), vab.w(7), vab.w(0), vab.w(0), vab.h(0), vab.h(1), vab.h(1), vab.h(1);
    vab.b.resize(0x820 + 512 + 512, 0);
    vab.b[0x820 + 4] = 72, vab.b[0x820 + 22] = 1;            // an octave up: half the rate
    vab.b[0x820 + 512 + 2] = uint8_t(block.b.size() / 8);
    vab.b.insert(vab.b.end(), block.b.begin(), block.b.end());
    std::vector<Sound> s;
    CHECK(read_vab(vab.b, 0, s));
    CHECK(s.size() == 1);
    CHECK(s[0].rate == 22050);
    CHECK(s[0].loops);
    CHECK(s[0].samples.size() == block.b.size() / 16 * 28);
    CHECK(s[0].samples[0] == 7);
    File vh;
    vh.w(0x4B4E4253u);
    vh.b.resize(48, 0);
    vh.b[40] = 48;
    vh.w(0x003C7F00u), vh.w(0), vh.w(0), vh.w(0), vh.w(0), vh.w(0);
    CHECK(read_vh(vh.b, block.b, s));
    CHECK(s.size() == 1 && s[0].rate == 44100);
    for (size_t n = 0; n < vab.b.size(); n += 7) read_vab(Bytes(vab.b.begin(), vab.b.begin() + long(n)), 0, s);
    const Bytes wav = wav_file(Sound{8000, false, {1, -1}});
    CHECK(wav.size() == 48 && wav[44] == 1 && wav[46] == 0xFF);
}

Bytes whole_mr_file();

// A looped sound of so many blocks, each nibble the same.
Bytes looped(int blocks, uint8_t nibbles) {
    Bytes b;
    for (int i = 0; i < blocks; ++i) {
        b.push_back(0x02), b.push_back(i == 0 ? 4 : i + 1 == blocks ? 3 : 0);
        b.insert(b.end(), 14, nibbles);
    }
    return b;
}

// A bank with these sounds, each a program of its own, made for note 84.
Bytes bank_of(const std::vector<Bytes>& sounds) {
    Bytes b(0x820 + sounds.size() * 512 + 512, 0);
    b[0] = 'p', b[1] = 'B', b[2] = 'A', b[3] = 'V';
    b[18] = b[20] = b[22] = uint8_t(sounds.size());
    for (size_t i = 0; i < sounds.size(); ++i) {
        b[32 + i * 16] = 1;
        b[0x820 + i * 512 + 4] = 84, b[0x820 + i * 512 + 22] = uint8_t(i + 1);
        b[0x820 + sounds.size() * 512 + 2 * (i + 1)] = uint8_t(sounds[i].size() / 8);
    }
    for (const Bytes& s : sounds) b.insert(b.end(), s.begin(), s.end());
    return b;
}

TEST(a_vehicle_takes_its_engine_along) {
    MrTree t;
    t.name = "Root";
    t.set("car.vab", 3, bank_of({looped(20, 0x33), looped(9, 0)}));
    const Bytes four = write_mr_tree(t), three = bank_of({looped(9, 1), looped(9, 1), looped(30, 0x11), looped(40, 0x22), looped(50, 0x11)});
    const auto disc = [&](const std::string& path, Bytes& out) {
        out = path == "TM3.VAB" ? three : four;
        return true;
    };
    Engine car, other;
    CHECK(read_engine("tm4", "axel", disc, car) || read_engine("tm4", "super_axel", disc, car));
    CHECK_EQ(int(car.samples.size()), 20 * 28);
    CHECK(std::fabs(car.rate - 11025) < 1);  // note 60, two octaves under the one it is made for
    CHECK(read_engine("tm3", "axel", disc, other) && other.samples.size() == 30 * 28);
    CHECK(read_engine("tm3", "mr_grimm", disc, other) && other.samples.size() == 40 * 28);
    CHECK(read_engine("tm3", "auger", disc, other) && other.samples.size() == 50 * 28);
    CHECK(!read_engine("tm2", "axel", disc, other));  // that game plays none
    CHECK(read_engine("tm3", "axel", disc, other));

    // As loud as the one it plays instead of, and at its own speed.
    const Bytes file = engine_file(car, other, "");
    CHECK_EQ(int(file.size()), 28 + 20 * 28 * 2);
    const uint32_t pitch = file[4] | file[5] << 8 | file[6] << 16 | uint32_t(file[7]) << 24;
    CHECK(std::fabs(pitch / 65536.0 - 11025.0 / 16900.0) < 0.001);
    CHECK(int16_t(file[28 + 200] | file[29 + 200] << 8) == other.samples[100]);

    Bytes tagged = four;
    CHECK(tag_engine(tagged, "NTMENG000007"));
    MrTree back;
    CHECK(read_mr_tree(tagged, back));
    const Bytes bank = back.contents("car.vab");
    const std::string all(bank.begin(), bank.end());
    CHECK_EQ(int(all.find("NTMENG000007")), int(bank.size()) - 29 * 16 + 18);
    CHECK(!tag_engine(tagged, "short"));
    Bytes without = whole_mr_file();
    CHECK(!tag_engine(without, "NTMENG000007"));
    for (size_t n = 0; n < four.size(); n += 97) {
        const auto cut = [&](const std::string&, Bytes& out) { return out.assign(four.begin(), four.begin() + long(n)), true; };
        read_engine("tm4", "super_axel", cut, other);
        read_engine("tm3", "axel", cut, other);
        read_engine("smallbrawl", "axel", cut, other);
    }
}

TEST(a_vehicle_can_be_saved_for_other_programs) {
    Vehicle v;
    std::string err;
    CHECK(read_car(car_file(), v, err));
    const auto files = share_files(v, {Sound{8000, false, {1, 2}}}, {Page{1, 1, {0xFF0000FFu}}});
    for (const char* name : {"vehicle.obj", "vehicle.mtl", "texture-1.png", "sound-1.wav", "bio-1.png"}) CHECK(files.count(name) == 1);
    const std::string obj(files.at("vehicle.obj").begin(), files.at("vehicle.obj").end());
    CHECK(obj.find("usemtl texture-1") != std::string::npos);
    CHECK(obj.find("f 1/1 2/2 4/4 3/3") != std::string::npos);
    CHECK(files.at("texture-1.png")[1] == 'P');
}

TEST(a_vehicle_is_rebuilt_on_another_games_car) {
    const Vehicle from = car();
    Bytes dmd, tms;
    std::string err;
    CHECK(port_to_tm2(from, 0.5f, 77, model(), textures(), dmd, tms, err));
    CHECK_EQ(int(tms[16]), 77);  // its image can't be mistaken for another car's
    CHECK_EQ(int(tms[20]), 222);  // the shared one stays
    Vehicle back;
    CHECK(read_dmd(dmd, tms, 0, back, err));
    if (back.parts.empty()) return;
    // Half the size, standing where the old one stood, its beam left out.
    size_t faces = 0;
    for (const Part& p : from.parts)
        for (const Face& f : p.faces) faces += f.blend != Blend::add;
    CHECK_EQ(back.parts[0].faces.size(), faces);
    float low = 1e9f, wide = 0;
    for (const Vec3& v : back.parts[0].vertices) low = std::min(low, v.z), wide = std::max(wide, v.x);
    CHECK_EQ(int(std::lround(wide)), 25);
    CHECK_EQ(int(std::lround(low)), -20);
    // A red corner of the body is still red.
    bool red = false;
    for (const Face& f : back.parts[0].faces)
        if (f.texture >= 0) {
            const Texture& x = back.textures[size_t(f.texture)];
            for (uint32_t c : x.pixels) red = red || ((c & 0xFF) > 200 && (c >> 8 & 0xFFFF) == 0);
        }
    CHECK(red);
}

TEST(a_body_is_made_for_the_first_game) {
    const Vehicle from = car();
    Bytes out;
    std::string err;
    CHECK(port_to_tm1(from, 0.5f, out, err));
    const auto u16 = [&](size_t o) { return int(out[o] | out[o + 1] << 8); };
    const auto s16 = [&](size_t o) { return int(int16_t(u16(o))); };
    CHECK(std::string(out.begin(), out.begin() + 4) == "NTM1");
    const size_t corners = size_t(u16(4)), faces = size_t(u16(8)), bytes = size_t(u16(12));
    CHECK_EQ(out.size(), 16 + 512 + 128 * 128 + corners * 16 + bytes * 2);
    const size_t at = 16 + 512 + 128 * 128;
    int low = 999, wide = 0;
    for (size_t i = 0; i < corners; ++i) low = std::min(low, s16(at + i * 8 + 4)), wide = std::max(wide, s16(at + i * 8));
    CHECK_EQ(low, 0);
    CHECK_EQ(wide, 25);
    size_t o = at + corners * 16, n = 0;
    for (; o < at + corners * 16 + bytes; o += size_t(out[o + 2]) * 4, ++n) {
        CHECK(out[o + 13] == 0 && out[o + 14] != 0x88);
        for (size_t k = 0; k < out[o]; ++k) CHECK(size_t(u16(o + 4 + k * 2)) < corners);
    }
    CHECK_EQ(n, faces);
    CHECK_EQ(o, at + corners * 16 + bytes);
    CHECK(!port_to_tm1(Vehicle{}, 1, out, err) && !err.empty());
}

TEST(broken_hosts_are_refused) {
    const Vehicle from = car();
    Bytes dmd, tms;
    std::string err;
    CHECK(!port_to_tm2(from, 1, 1, {}, textures(), dmd, tms, err));
    // A boss can have many more textures than the others.
    Bytes many = textures();
    many[12] = 31;
    many.insert(many.begin() + 24, 29 * 4, 7);
    CHECK(port_to_tm2(from, 1, 1, model(), many, dmd, tms, err));
    CHECK(!err.empty());
    CHECK(!port_to_tm2(from, 1, 1, model(), {}, dmd, tms, err));
    const Bytes whole = model();
    for (size_t n = 0; n < whole.size(); n += 3)  // must not crash
        port_to_tm2(from, 1, 1, Bytes(whole.begin(), whole.begin() + long(n)), textures(), dmd, tms, err);
    CHECK(!port_to_tm2(Vehicle{}, 1, 1, model(), textures(), dmd, tms, err));
}

TEST(any_number_of_vehicles_can_be_imported) {
    std::vector<Import> list;
    int n = 0;
    for (const char* game : {"tm1", "tm3", "tm4", "smallbrawl"})
        for (const GarageVehicle& v : garage_vehicles(game)) {
            CHECK(add_import(list, game, v.id));
            ++n;
        }
    CHECK(n > 50);
    CHECK_EQ(int(list.size()), n);
    CHECK(!add_import(list, "tm1", "crimson_fury"));  // once is enough
    CHECK(list[0].driver == Driver::player1);
    CHECK(list[1].driver == Driver::player2);
    CHECK(list[2].driver == Driver::computer);
    set_driver(list, 5, Driver::player1);
    CHECK(list[0].driver == Driver::nobody);
    CHECK(list[5].driver == Driver::player1);
    const std::vector<Import> again = parse_imports(imports_text(list));
    CHECK_EQ(again.size(), list.size());
    for (size_t i = 0; i < std::min(again.size(), list.size()); ++i)
        CHECK(again[i].game == list[i].game && again[i].vehicle == list[i].vehicle && again[i].driver == list[i].driver);
    CHECK(parse_imports("nonsense\n../x/y = 1\ntm1/nobody = 1\ntm9/axel = 2\n").empty());
}

TEST(an_imported_vehicle_keeps_its_standing) {
    const std::vector<NamedNumber> later = {{"a.armor", 7000}, {"b.armor", 8400}, {"c.armor", 5000}, {"minion.armor", 90000},
                                            {"a.engine_power", 40}, {"b.engine_power", 50}, {"c.engine_power", 30}};
    const std::vector<NamedNumber> target = {{"x.armor", 100, -128, 127}, {"y.armor", 80, -128, 127}, {"z.armor", 120, -128, 127},
                                             {"x.top_speed", 120}, {"y.top_speed", 110}, {"z.top_speed", 130},
                                             {"x.grip", 7}, {"y.grip", 6}, {"z.grip", 9}, {"dark_tooth.grip", 900}};
    Import b{"tm3", "b", Driver::player1, {}};
    std::vector<GarageStat> s = imported_stats(b, "tm2", later, target);
    CHECK_EQ(int(s.size()), 3);
    if (s.size() != 3) return;
    CHECK(s[0].name == "armor" && s[0].original == 120);     // a fifth above the middle, there and here
    CHECK(s[1].name == "top_speed" && s[1].original == 130);  // the nearest thing it has, and no better than the game's best
    CHECK(s[2].name == "grip" && s[2].original == 7);         // the middle one
    // Nor worse than its worst: one with no grip at all could never turn.
    const std::vector<NamedNumber> slippery = {{"a.grip", 0}, {"b.grip", 50}, {"c.grip", 60}};
    const std::vector<GarageStat> grips = imported_stats({"tm3", "a", Driver::player1, {}, {}}, "tm2", slippery, target);
    CHECK_EQ(int(grips.back().original), 6);
    b.numbers = {{"armor", 100000}, {"grip", 8}};
    s = imported_stats(b, "tm2", later, target);
    CHECK_EQ(int(s[0].value), 127);  // as much as the game can hold
    CHECK(s[2].changed() && s[2].value == 8);
    const std::vector<Import> again = parse_imports("tm3/axel = 2\ntm3/axel.armor = 77\ntm3/axel.grip = lots\ntm3/auger.armor = 5\n");
    CHECK_EQ(int(again.size()), 1);
    if (again.size() == 1) CHECK(again[0].numbers.size() == 1 && again[0].numbers[0].second == 77);
    CHECK(parse_imports(imports_text(again)).at(0).numbers == again[0].numbers);
}

TEST(an_imported_vehicle_brings_a_special) {
    // Every vehicle fires one of the specials the game can give it.
    for (const char* game : {"tm1", "tm3", "tm4", "smallbrawl"})
        for (const GarageVehicle& v : garage_vehicles(game))
            for (const char* to : {"tm2", "tm3"}) CHECK(special_of({game, v.id, Driver::player1, {}}, to) != nullptr);
    for (const char* to : {"tm2", "tm3"})
        for (const Special& s : import_specials(to)) {
            bool there = false;
            for (const GarageVehicle& v : garage_vehicles(to)) there = there || v.id == s.id;
            CHECK(there);
        }
    const std::vector<NamedNumber> own = {{"thumper.armor", 1000}, {"auger.special_damage", 100}, {"warthog.special_damage", 80},
                                          {"primeval.special_damage", 900}, {"club_kid.special_damage", 125},
                                          {"outlaw.special_damage", 150}};  // the boss doesn't count towards the middle
    const std::vector<NamedNumber> target = {{"warthog.special_damage", 8}, {"spectre.special_damage", 12}, {"axel.special_damage", 16},
                                             {"minion.special_damage", 10}};
    const auto damage = [&](const Import& i) {
        for (const GarageStat& s : imported_stats(i, "tm2", own, target))
            if (s.name == "special_damage") return int(s.value);
        return -1;
    };
    Import i{"tm3", "warthog", Driver::player1, {}};
    CHECK_EQ(std::string(special_of(i, "tm2")->id), "warthog");
    CHECK_EQ(damage(i), 8);  // the same driver's special
    i.vehicle = "auger";
    CHECK_EQ(damage(i), 13);  // four fifths of the middle one, there and here
    i.vehicle = "primeval";
    CHECK_EQ(damage(i), 15);  // never far from what that special does here
    i.vehicle = "thumper";
    CHECK_EQ(damage(i), -1);  // that special has no number
    i.vehicle = "warthog", i.special = "spectre";  // the player's choice
    CHECK_EQ(std::string(special_of(i, "tm2")->id), "spectre");
    CHECK_EQ(damage(i), 8);
    i.numbers = {{"special_damage", 60}};
    CHECK_EQ(damage(i), 60);
    const std::vector<Import> again = parse_imports(imports_text({i}));
    CHECK(again.size() == 1 && again[0].special == "spectre" && again[0].numbers == i.numbers);
    const std::vector<Import> wrong = parse_imports("tm3/warthog = 1\ntm3/warthog.special = nobody\n");
    CHECK(wrong.size() == 1 && wrong[0].special.empty());  // not one it can give
}

TEST(imported_vehicles_are_made_for_every_car) {
    const auto dir = std::filesystem::temp_directory_path() / "nativetm-imported-test";
    std::filesystem::remove_all(dir);
    const ReadGameFile read = [](const std::string& game, const std::string& path, Bytes& out) {
        if (game == "tm3") return false;
        if (path.find("TMS") != std::string::npos) out = textures();
        else out = model();
        return true;
    };
    const ReadGameNumbers numbers = [](const std::string&) {
        return std::vector<NamedNumber>{{"axel.armor", 90}, {"thumper.armor", 110}, {"outlaw_2.armor", 100}};
    };
    int said = 0;
    const auto log = [&](const std::string&) { ++said; };
    std::vector<Import> list{{"tm2", "thumper", Driver::player2}, {"tm2", "outlaw_2", Driver::nobody},
                             {"tm3", "axel", Driver::player1}, {"tm2", "axel", Driver::computer}};
    const std::vector<std::string> made = make_imports(list, "tm2", read, numbers, dir, log);
    CHECK_EQ(said, 1);  // the disc it can't read
    CHECK_EQ(int(made.size()), 10);  // player 2, all eight kinds the computer drives, and which are bosses
    if (made.size() == 10) {
        CHECK(made[9] == "bosses=13,14");
        CHECK(made[0].rfind("2=", 0) == 0);
        std::ifstream own(std::filesystem::path(made[0].substr(2)) / "numbers.txt");
        std::string line;
        CHECK(bool(std::getline(own, line)) && line == "name = THUMPER");
        CHECK(bool(std::getline(own, line)) && line == "armor = 110");
        CHECK(bool(std::getline(own, line)) && line == "special = 112");
        CHECK(made[1].rfind("c1=", 0) == 0 && made[8].rfind("c8=", 0) == 0);
        for (const GarageVehicle& v : garage_vehicles("tm2")) {
            CHECK(std::filesystem::exists(std::filesystem::path(made[0].substr(2)) / std::filesystem::path(v.model).filename()));
            CHECK(std::filesystem::exists(std::filesystem::path(made[0].substr(2)) / std::filesystem::path(v.textures).filename()));
        }
    }
    CHECK(make_imports(list, "tm4", read, numbers, dir, log).empty());
    std::filesystem::remove_all(dir);
}

namespace {

// A box on four round wheels, with an aerial.
Vehicle boxy() {
    Vehicle v;
    v.textures.push_back({16, 16, std::vector<uint32_t>(256, 0xFF2040C0u)});
    const auto box = [&](Vec3 a, Vec3 b, bool wheel) {
        Part p;
        p.wheel = wheel;
        const Vec3 mid{(a.x + b.x) / 2, (a.y + b.y) / 2, (a.z + b.z) / 2};
        p.place.t = mid;
        for (int k = 0; k < 8; ++k)
            p.vertices.push_back({(k & 1 ? b.x : a.x) - mid.x, (k & 2 ? b.y : a.y) - mid.y, (k & 4 ? b.z : a.z) - mid.z});
        for (const std::array<uint16_t, 4>& q : {std::array<uint16_t, 4>{0, 1, 2, 3}, {4, 6, 5, 7}, {0, 4, 1, 5}, {2, 3, 6, 7}, {0, 2, 4, 6}, {1, 5, 3, 7}}) {
            Face f;
            f.corners = 4;
            f.vertex = q;
            f.colour = {{{128, 128, 128}, {128, 128, 128}, {128, 128, 128}, {128, 128, 128}}};
            f.texture = 0;
            f.uv = {{{0, 0}, {15, 0}, {0, 15}, {15, 15}}};
            p.faces.push_back(f);
        }
        v.parts.push_back(p);
    };
    box({-20, -50, 10}, {20, 50, 40}, false);
    for (float x : {-24.f, 20.f})
        for (float y : {-35.f, 25.f}) box({x, y, 0}, {x + 4, y + 14, 14}, true);
    box({-0.2f, -90, 40}, {0.2f, -89.6f, 120}, false);
    v.measure();
    return v;
}

// A Twisted Metal III car file with nothing in it but its handling and sounds.
Bytes bare_car_file() {
    Bytes b(24 + 0x200 + 4 * 64 + 64, 0);
    size_t at = 24;
    for (size_t i = 0; i < 6; ++i) {
        for (int k = 0; k < 4; ++k) b[i * 4 + size_t(k)] = uint8_t(at >> (8 * k));
        at += i ? 64 : 0x200;
    }
    b[24 + 0x40] = 7;
    for (size_t i = b.size() - 64; i < b.size(); ++i) b[i] = 0x55;
    return b;
}

}  // namespace

TEST(a_cars_size_is_that_of_its_body) {
    const Vehicle v = boxy();
    Vec3 a, b;
    v.body(a, b);
    CHECK(v.low.y < -89 && a.y == -50 && b.y == 50);
    CHECK(v.high.z == 120 && b.z == 40);
}

TEST(a_vehicle_is_ready_for_car_select) {
    std::string err;
    for (const char* game : {"tm1", "tm2", "tm3", "tm4", "smallbrawl"}) {
        Bytes f;
        CHECK(shown_file(boxy(), game, kShownLength, f, err));
        const auto u16 = [&](size_t at) { return f[at] | f[at + 1] << 8; };
        const auto u32 = [&](size_t at) { return size_t(u16(at) | u16(at + 2) << 16); };
        CHECK_EQ(u32(0), size_t(0x534D544E));
        const size_t points = u32(12), faces = u32(16);
        CHECK(points > 8 && faces > 6);
        CHECK_EQ(f.size(), 20 + points * 8 + faces * 24 + size_t(u16(8)) * size_t(u16(10)) * 2);
        CHECK(u16(4) + u16(8) <= 1024 && u16(6) + u16(10) <= 512);
        int low = 1 << 20, front = 0, back = 0;
        for (size_t i = 0; i < points; ++i) {
            const int up = int16_t(u16(20 + i * 8 + 2)), forward = int16_t(u16(20 + i * 8 + 4));
            low = std::min(low, up), front = std::max(front, forward), back = std::min(back, forward);
        }
        CHECK_EQ(low, 0);  // it stands on the ground
        CHECK(front - back > kShownLength * 0.9 && front - back < kShownLength * 1.5);
        for (size_t i = 0; i < faces; ++i)
            for (size_t c = 0; c < 4; ++c) {
                const size_t v = size_t(u16(20 + points * 8 + i * 24 + c * 2));
                CHECK(v < points || (c == 3 && v == 0xFFFF));
            }
    }
    Bytes none;
    CHECK(!shown_file(Vehicle{}, "tm1", kShownLength, none, err));
}

TEST(a_vehicle_becomes_a_painted_car) {
    PaintedCar car;
    std::string err;
    CHECK(paint_car(boxy(), 300, 640, 0, 192, 64, car, err));
    CHECK(car.near.wrong < 0.02f);  // hardly anything shows through what is in front of it
    CHECK_EQ(int(car.picture.size()), 192 * 64);
    std::array<int, 4> wheels{};
    for (const PaintedPart& p : car.near.parts)
        if (p.wheel >= 0) {
            ++wheels[size_t(p.wheel)];
            CHECK((p.middle[0] < 0) == (p.wheel % 2 == 0));  // the left ones are even
            CHECK((p.middle[2] > 0) == (p.wheel < 2));       // the first two are in front
        }
    for (int n : wheels) CHECK_EQ(n, 1);
    for (const PaintedModel* m : {&car.near, &car.far, &car.box})
        for (std::vector<uint8_t> o : m->order) {  // every order has every part once
            std::sort(o.begin(), o.end());
            CHECK_EQ(o.size(), m->parts.size());
            for (size_t i = 0; i < o.size(); ++i) CHECK_EQ(size_t(o[i]), i);
        }
    // As a file, it reads back as the same car.
    CarNumbers own;
    own.armor = 5000;
    const Bytes host = bare_car_file();
    Bytes file;
    CHECK(write_car(car, own, host, file, err));
    CHECK(file[24 + 0x42] == 0x88 && file[24 + 0x43] == 0x13 && file[24 + 0x52] == 0x88);
    CHECK_EQ(int(file[24 + 0x40]), 7);  // the host's
    CHECK_EQ(int(file.back()), 0x55);
    Vehicle back;
    CHECK(read_car(file, back, err));
    CHECK_EQ(back.face_count(), car.near.faces());
    CHECK(std::fabs((back.high.x - back.low.x) - 48 * 3) < 6);
    CHECK(!write_car(car, own, Bytes(host.begin(), host.begin() + 40), file, err));
    CHECK(!paint_car(Vehicle{}, 300, 640, 0, 192, 64, car, err));
}

TEST(imported_vehicles_are_made_for_twisted_metal_3) {
    const auto dir = std::filesystem::temp_directory_path() / "nativetm-imported-3-test";
    std::filesystem::remove_all(dir);
    std::string asked;
    const ReadGameFile read = [&](const std::string& game, const std::string& path, Bytes& out) {
        if (game == "tm3") asked = path, out = bare_car_file();
        else out = path.find("TMS") != std::string::npos ? textures() : model();
        return true;
    };
    const ReadGameNumbers numbers = [](const std::string& game) {
        return game == "tm3" ? std::vector<NamedNumber>{{"axel.armor", 6000}, {"outlaw.engine_power", 900}, {"outlaw.special_damage", 5}}
                             : std::vector<NamedNumber>{{"outlaw_2.armor", 100}, {"outlaw_2.top_speed", 50}, {"outlaw_2.special_damage", 5}};
    };
    const std::vector<std::string> made =
        make_imports({{"tm2", "outlaw_2", Driver::player1, {{"armor", 7000}}}}, "tm3", read, numbers, dir, [](const std::string&) { CHECK(false); });
    CHECK_EQ(int(made.size()), 1);
    if (made.size() != 1) return;
    CHECK(asked.find("OUTLAW") != std::string::npos);  // it handles like the same driver's car there
    const std::filesystem::path folder = made[0].substr(2);
    const std::string text = contents_of(folder / "numbers.txt");
    CHECK(text == "name = OUTLAW 2\narmor = 7000\nengine_power = 900\nspecial = 8\n");
    CHECK(std::filesystem::file_size(folder / "car.bin") > 1000);
    std::filesystem::remove_all(dir);
}

// A car to put an import in: every part of the file it changes, and more.
Bytes whole_mr_file() {
    MrTree t;
    t.name = "Root";
    MrTree& display = t.add("display");
    display.set("car.bit", 3, Bytes(24584, 1));
    display.set("shadow", 3, Bytes(8, 9));
    MrTree& model = display.add("resolution");
    for (const char* name : {"r0", "r1", "r2"}) model.add(name).add("Groups").set("base", 3, Bytes(32, 5));
    t.set("machineGuns", 3, Bytes(32, 0));
    t.set_number("healthEnergyMax", 100);
    t.set("other", 2, {'y', 'e', 's', 0});
    MrTree& physics = t.add("physics");
    physics.set_number("maxAxleTorque", 50);
    t.add("weapon").set_number("damage", 3);
    return write_mr_tree(t);
}

TEST(mr_files_are_written_as_they_were_read) {
    for (const Bytes& file : {mr_file(), whole_mr_file()}) {
        MrTree t;
        CHECK(read_mr_tree(file, t));
        const Bytes again = write_mr_tree(t);
        CHECK(again.size() == file.size() && again[0] == file[0] && std::equal(again.begin() + 4, again.end(), file.begin() + 4));
        for (size_t n = 0; n < file.size(); n += 7) {  // cut short anywhere, it's refused or read as far as it goes
            MrTree cut;
            read_mr_tree(Bytes(file.begin(), file.begin() + long(n)), cut);
        }
    }
}

TEST(a_painted_car_can_bring_its_shadow) {
    PaintedCar plain, car;
    std::string err;
    CHECK(paint_car(boxy(), 300, 640, 0, 192, 64, plain, err) && plain.shadow.clut == 0);
    CHECK(paint_car(boxy(), 300, 640, 0, 192, 64, car, err, true));
    CHECK_EQ(int(car.shadow.u1 - car.shadow.u0), 31);
    CHECK_EQ(int(car.shadow.v1 - car.shadow.v0), 31);
    CHECK_EQ(int(car.shadow.page), 640 / 64);
    const auto word = [&](int x, int y) { return car.picture[size_t(y * 192 + x)]; };
    const auto dark = [&](int u, int v) { return word(u / 4, v) >> (u % 4 * 4) & 15; };
    CHECK(dark(16, 16) == 15 && dark(0, 0) == 0 && dark(31, 31) == 0);
    const int x = (car.shadow.clut & 63) * 16 - 640, y = car.shadow.clut >> 6;
    CHECK(word(x, y) == 0 && word(x + 15, y) > word(x + 1, y));
    // No face takes its texture from there.
    for (const PaintedModel* m : {&car.near, &car.far, &car.box})
        for (const PaintedPart& p : m->parts)
            for (const PaintedFace& f : p.faces)
                for (int c = 0; c < f.corners; ++c) CHECK(f.page != car.shadow.page || f.uv[size_t(c)][0] > 31 || f.uv[size_t(c)][1] > 31);
}

TEST(a_painted_car_goes_into_a_twisted_metal_4_file) {
    PaintedCar car;
    std::string err;
    CHECK(paint_car(boxy(), 300, 640, 0, 192, 64, car, err, true));
    Bytes file;
    CHECK(write_mr_car(car, {{"healthEnergyMax", 7000}, {"physics/maxAxleTorque", 90}, {"special damage", 12}}, whole_mr_file(), file, err));
    Vehicle back;
    CHECK(read_mr_car(file, back, err));
    CHECK_EQ(back.face_count(), car.near.faces());
    CHECK(std::fabs((back.high.x - back.low.x) - 48 * 3) < 6);
    MrTree t;
    CHECK(read_mr_tree(file, t));
    CHECK(t.contents("healthEnergyMax") == (Bytes{0x58, 0x1B, 0, 0}));
    CHECK_EQ(int(t.child("physics")->contents("maxAxleTorque")[0]), 90);
    CHECK_EQ(int(t.child("weapon")->contents("damage")[0]), 12);
    CHECK(t.contents("other") == (Bytes{'y', 'e', 's', 0}));
    const Bytes shadow = t.child("display")->contents("shadow");
    CHECK(shadow.size() == 8 && shadow[0] == 0 && shadow[4] == 31 && (shadow[2] | shadow[3] << 8) == car.shadow.clut);
    CHECK(!write_mr_car(car, {}, mr_file(), file, err));  // it has only one size of the car
    CHECK(!write_mr_car(car, {}, Bytes(10, 0), file, err));
}

TEST(imported_vehicles_are_made_for_twisted_metal_4) {
    const auto dir = std::filesystem::temp_directory_path() / "nativetm-imported-4-test";
    std::filesystem::remove_all(dir);
    MrTree drivers;
    drivers.name = "Root";
    MrTree& people = drivers.add("objects").add("car").add("characters");
    MrTree& first = people.add("Axel");
    first.set("filename", 2, {'a', 'x', 'e', 'l', 0, 0, 0, 0});
    first.set_number("bioTrackNum", 3);
    const Bytes list = write_mr_tree(drivers);
    const ReadGameFile read = [&](const std::string& game, const std::string& path, Bytes& out) {
        if (game == "tm4") out = path == "DATA/MAIN.MR" ? list : whole_mr_file();
        else out = path.find("TMS") != std::string::npos ? textures() : model();
        return true;
    };
    const ReadGameNumbers numbers = [](const std::string&) { return std::vector<NamedNumber>{}; };
    const auto log = [](const std::string&) { CHECK(false); };
    const std::vector<std::string> made =
        make_imports({{"tm2", "axel", Driver::player1, {}}, {"tm2", "outlaw_2", Driver::computer, {}}}, "tm4", read, numbers, dir, log);
    CHECK_EQ(int(made.size()), 11);  // player 1's, the list of drivers, eight for the computer, and the bosses
    if (made.size() != 11) return;
    CHECK(made[10].rfind("bosses=Crusher|Moon Buggy|", 0) == 0);
    CHECK(made[1].rfind("files=", 0) == 0 && made[2].rfind("c1=", 0) == 0);
    const std::string text = contents_of(std::filesystem::path(made[0].substr(2)) / "numbers.txt");
    CHECK(text.find("driver = Axel \nfile = 1\n") != std::string::npos);  // not the game's own Axel
    const std::string written = contents_of(std::filesystem::path(made[1].substr(6)) / "DATA" / "MAIN.MR");
    const Bytes changed(written.begin(), written.end());
    MrTree t;
    CHECK(read_mr_tree(changed, t));
    MrTree& now = *t.child("objects")->child("car")->child("characters");
    CHECK_EQ(int(now.children.size()), 3);
    CHECK(now.children[1].contents("filename") == (Bytes{'n', 't', 'm', '1', 0, 0, 0, 0}));
    CHECK_EQ(int(now.children[1].contents("bioTrackNum")[0]), 3);
    std::filesystem::remove_all(dir);
}

// A Small Brawl car with everything the game looks up: a body in five states,
// near and far, four wheels, an aerial and a glow with a picture of its own.
Bytes whole_psx_file() {
    File f, images;
    std::vector<uint32_t> addresses, pages, cluts;
    constexpr uint32_t base = 0x80015800u;
    const auto here = [&] { return base + uint32_t(f.b.size()); };
    const auto to = [&](uint32_t at) { addresses.push_back(here()), f.w(at); };
    f.w(0xDEADBEEFu), f.w(0), f.w(0), f.w(base), f.w(4);
    to(base + 48);
    f.w(0), f.w(0), f.w(0), f.w(0), f.w(0), f.w(0);
    f.w(1);
    to(0);  // the car, set below
    const auto mesh = [&](int half) {
        const uint32_t at = here();
        f.w(0), f.w(0x80050001u), f.w(0), f.w(0), f.w(0), f.w(0x00340410u);
        pages.push_back(here()), cluts.push_back(here() + 2);
        f.w(0x7D00u << 16 | 0x0A);
        for (int k = 0; k < 4; ++k) f.h(k & 1 ? half : -half), f.h(k & 2 ? half : -half), f.h(0), f.h(0x8410);
        for (int k = 0; k < 2; ++k) f.h(0x1000 | 8), f.h(0x1000 | 15), f.h(0x1700 | 8), f.h(0);
        return at;
    };
    const auto list = [&](uint32_t kind, const std::vector<uint32_t>& head, const std::vector<uint32_t>& children) {
        const uint32_t at = here();
        f.w(0x80000000u | uint32_t(children.size()) << 24 | kind);
        for (uint32_t h : head) f.w(h);
        for (uint32_t c : children) to(c);
        return at;
    };
    const uint32_t square = mesh(1600), glow = mesh(10), shape = list(9, {8}, {square});
    const uint32_t levels = here();
    f.w(0x82000002u), f.w(0), f.w(0), f.w(62500), to(shape), f.w(250000), to(shape), f.w(0), to(shape);
    const uint32_t gone = here();
    f.w(10), f.w(0);
    const uint32_t states = list(0x2B6, {0}, {levels, levels, levels, gone, shape});
    std::vector<uint32_t> wheels;
    for (uint32_t k = 0; k < 4; ++k) {
        wheels.push_back(here());
        f.w(0x81000004u | (0x21 + k) << 4), f.h(4096), f.h(0), f.h(0), f.h(0), f.h(4096), f.h(0), f.h(0), f.h(0), f.h(4096), f.h(0);
        f.w(uint32_t(k == 1 || k == 2 ? 1280 : -1280)), f.w(uint32_t(k < 2 ? 1600 : -1600)), f.w(uint32_t(-320)), to(square);
    }
    const uint32_t turning = list(9, {8}, {list(1, {0, 0, 0}, wheels)});
    const uint32_t round = list(0x2F6, {0}, {turning, turning, gone});
    const uint32_t root = list(0x201, {0, 0, 0}, {states, round, glow});
    f.set(52, root);
    f.set(28, uint32_t(f.b.size()));

    images.w(2), images.w(0), images.w(0xE2000000u), images.w(7), images.w(0), images.h(642), images.h(16), images.h(2), images.h(8);
    for (int i = 0; i < 16; ++i) images.h(0x2222);
    images.w(1), images.w(2), images.w(0), images.w(9), images.w(0), images.h(0), images.h(500), images.h(16), images.h(1);
    for (int i = 0; i < 16; ++i) images.h(i == 2 ? 0x001F : 0);
    images.w(0xFFFFFFFFu);
    File out;
    out.w(0xBABECAFEu);
    size_t at = 44;
    std::vector<Bytes> parts{images.b, f.b};
    for (const auto* l : {&addresses, &pages, &cluts}) {
        File x;
        for (uint32_t a : *l) x.w(a);
        x.w(0);
        parts.push_back(x.b);
    }
    for (const Bytes& p : parts) out.w(uint32_t(at)), out.w(uint32_t(p.size())), at += p.size();
    for (const Bytes& p : parts) out.b.insert(out.b.end(), p.begin(), p.end());
    return out.b;
}

TEST(a_vehicle_goes_into_a_small_brawl_file) {
    const Bytes host = whole_psx_file();
    Bytes file;
    std::string err;
    CHECK(write_psx_car(boxy(), 240, host, file, err));
    Vehicle back;
    CHECK(read_psx_car(file, back, err));
    int wheels = 0;
    for (const Part& p : back.parts) wheels += p.wheel;
    CHECK_EQ(wheels, 4);
    CHECK(std::fabs((back.high.x - back.low.x) - 48 * 2.4f) < 6);
    CHECK(std::fabs(back.low.z - -10) < 1);  // it stands where the host stood
    // The glow is still there and shows the same blue-less dot.
    bool dot = false;
    for (const Part& p : back.parts)
        for (const Face& f : p.faces)
            if (f.texture >= 0)
                for (uint32_t c : back.textures[size_t(f.texture)].pixels) dot = dot || c == 0xFF0000FFu;
    CHECK(dot);
    CHECK(file.size() % 2048 == 0);
    // The game counts a mesh's faces in one byte: 270 would be 14.
    Vehicle many = boxy();
    const std::vector<Face> once = many.parts[0].faces;
    while (many.parts[0].faces.size() < 300) many.parts[0].faces.insert(many.parts[0].faces.end(), once.begin(), once.end());
    Bytes big;
    CHECK(write_psx_car(many, 240, host, big, err));
    size_t most = 0, all = 0;
    for (size_t i = 0; i + 8 <= big.size(); i += 4)
        if (big[i + 6] == 5 && big[i + 7] == 0x80 && !big[i] && !big[i + 1] && !big[i + 2] && !big[i + 3])
            most = std::max(most, size_t(big[i + 4] | big[i + 5] << 8)), all += size_t(big[i + 4] | big[i + 5] << 8);
    CHECK(all > 256 && most <= 200);
    // Made again from the one just made, it is the same size of car.
    Bytes again;
    CHECK(write_psx_car(boxy(), 240, file, again, err));
    CHECK(!write_psx_car(boxy(), 240, psx_file(), again, err));  // no states to put it in
    CHECK(!write_psx_car(Vehicle{}, 240, host, again, err));
    for (size_t n = 0; n < host.size(); n += 97) write_psx_car(boxy(), 240, Bytes(host.begin(), host.begin() + long(n)), again, err);
    uint32_t seed = 11;
    for (int i = 0; i < 120; ++i) {
        Bytes bad = host;
        for (int k = 0; k < 4; ++k) seed = seed * 1103515245u + 12345u, bad[(seed >> 8) % bad.size()] = uint8_t(seed >> 3);
        write_psx_car(boxy(), 240, bad, again, err);
    }
}

TEST(imported_vehicles_are_made_for_small_brawl) {
    const auto dir = std::filesystem::temp_directory_path() / "nativetm-imported-sb-test";
    std::filesystem::remove_all(dir);
    std::string asked;
    const ReadGameFile read = [&](const std::string& game, const std::string& path, Bytes& out) {
        if (game == "smallbrawl") asked += path + " ", out = whole_psx_file();
        else out = path.find("TMS") != std::string::npos ? textures() : model();
        return true;
    };
    const ReadGameNumbers numbers = [](const std::string& game) {
        return game == "smallbrawl" ? std::vector<NamedNumber>{{"outlaw.armor", 600}, {"outlaw.weight", 90}} : std::vector<NamedNumber>{{"outlaw_2.armor", 100}};
    };
    const std::vector<std::string> made =
        make_imports({{"tm2", "outlaw_2", Driver::player2, {}, {}}}, "smallbrawl", read, numbers, dir, [](const std::string&) { CHECK(false); });
    CHECK_EQ(int(made.size()), 1);
    if (made.size() != 1) return;
    CHECK(asked == "CAR/OL.PSX CRG/OLG.PSX ");
    const std::filesystem::path folder = made[0].substr(2);
    CHECK(contents_of(folder / "numbers.txt") == "name = OUTLAW 2\nfile = 1\nsmall = 1\narmor = 600\nweight = 90\nspecial = 7\n");
    CHECK(std::filesystem::file_size(folder / "car.bin") > 4096 && std::filesystem::file_size(folder / "small.bin") > 4096);
    std::filesystem::remove_all(dir);
}

TEST(the_computer_picks_from_every_game_and_bosses_from_the_bosses) {
    CHECK(any_vehicle("tm1/spectre = 1\ncomputer = any  # all of them\n") && !any_vehicle("tm1/spectre = computer\n") && !any_vehicle("computer = none\n"));
    const std::vector<Import> list{{"tm1", "spectre", Driver::nobody, {{"armor", 150}}, "twister"}};
    CHECK(any_vehicle(imports_text(list, true)) && !any_vehicle(imports_text(list)));
    CHECK_EQ(int(parse_imports(imports_text(list, true)).size()), 1);
    CHECK(is_boss("tm2", "dark_tooth") && is_boss("tm4", "super_axel") && is_boss("smallbrawl", "boss_trapper"));
    CHECK(!is_boss("tm1", "darkside") && !is_boss("smallbrawl", "axel") && !is_boss("tm2", "sweet_tooth"));
    AnyVehicle any{true, 1, {"tm1", "tm2", "tm3", "tm4", "smallbrawl"}};
    std::map<std::string, int> driven, bossed;
    bool changed = false;
    for (any.seed = 0; any.seed < 600; ++any.seed) {
        const Picks p = pick_any("tm3", list, any);
        CHECK_EQ(int(p.drivers.size()), 8);
        std::map<std::string, int> once;
        for (const Import& i : p.drivers) {
            CHECK(!is_boss(i.game, i.vehicle));
            CHECK((i.game == "tm3") == i.vehicle.empty());
            const std::string name = i.game + "/" + i.vehicle;
            if (!i.vehicle.empty()) CHECK(++once[name] == 1);
            ++driven[name];
            if (name == "tm1/spectre") changed = i.special == "twister" && i.numbers.size() == 1;
        }
        CHECK(p.bosses.size() <= 3);
        for (const auto& [place, i] : p.bosses) {
            CHECK(is_boss("tm3", place) && is_boss(i.game, i.vehicle));
            ++bossed[i.game + "/" + i.vehicle];
        }
    }
    CHECK(changed);
    // Every one has its turn, and the same number picks the same ones.
    size_t others = 0;
    for (const char* game : {"tm1", "tm2", "tm4", "smallbrawl"})
        for (const GarageVehicle& v : garage_vehicles(game)) {
            CHECK((is_boss(game, v.id) ? bossed : driven)[std::string(game) + "/" + v.id] > 0);
            ++others;
        }
    CHECK(others > 60 && driven["tm3/"] > 0);
    any.seed = 7;
    const Picks a = pick_any("tm2", {}, any), b = pick_any("tm2", {}, any);
    for (size_t k = 0; k < 8; ++k) CHECK(a.drivers[k].game == b.drivers[k].game && a.drivers[k].vehicle == b.drivers[k].vehicle);
    // Only the discs that are there.
    any.games = {"tm1"};
    for (const Import& i : pick_any("tm2", {}, any).drivers) CHECK(i.game == "tm1" || i.game == "tm2");
    CHECK(pick_any("tm2", {}, any).bosses.empty());
}

TEST(a_boss_vehicle_the_computer_drives_goes_to_the_bosses) {
    const auto dir = std::filesystem::temp_directory_path() / "nativetm-imported-boss-test";
    std::filesystem::remove_all(dir);
    std::vector<std::string> asked;
    const ReadGameFile read = [&](const std::string& game, const std::string& path, Bytes& out) {
        if (game == "tm3") asked.push_back(path), out = bare_car_file();
        else if (game == "smallbrawl") asked.push_back(path), out = whole_psx_file();
        else out = path.find("TMS") != std::string::npos ? textures() : model();
        return true;
    };
    const ReadGameNumbers numbers = [](const std::string&) { return std::vector<NamedNumber>{}; };
    const auto log = [](const std::string&) { CHECK(false); };
    std::vector<std::string> made = make_imports({{"tm2", "minion", Driver::computer, {}, {}}}, "tm3", read, numbers, dir, log);
    CHECK_EQ(int(made.size()), 4);  // the three bosses, and which they are; no ordinary driver
    if (made.size() != 4) return;
    CHECK(made[0] == "bosses=7,14,15" && made[1].rfind("b1=", 0) == 0 && made[3].rfind("b3=", 0) == 0);
    CHECK(asked == (std::vector<std::string>{"CARS/MINION.CAR", "CARS/DARKSIDE.CAR", "CARS/PRIMEVAL.CAR"}));  // built on each one's own
    CHECK(contents_of(std::filesystem::path(made[3].substr(3)) / "numbers.txt") == "replaces = 15.CAR\n");
    CHECK(std::filesystem::file_size(std::filesystem::path(made[3].substr(3)) / "15.CAR") > 1000);
    asked.clear();
    made = make_imports({{"tm2", "minion", Driver::computer, {}, {}}, {"tm2", "axel", Driver::computer, {}, {}}}, "smallbrawl", read, numbers, dir, log);
    CHECK_EQ(int(made.size()), 11);  // eight ordinary drivers, two bosses, and which they are
    if (made.size() != 11) return;
    CHECK(made[0].find("tm2-axel") != std::string::npos && made[9].rfind("b1=", 0) == 0);
    CHECK(contents_of(std::filesystem::path(made[10].substr(3)) / "numbers.txt") == "replaces = PB.PSX\nreplaces = PBG.PSX\n");
    made = make_imports({{"tm2", "minion", Driver::player1, {}, {}}}, "tm2", read, numbers, dir, log);
    CHECK(made.size() == 1 && made[0].rfind("1=", 0) == 0);  // a player can drive any of them
    // All of the computer's from the games there.
    made = make_imports({}, "tm3", read, numbers, dir, log, {true, 3, {"tm2"}});
    CHECK(made.size() > 3);
    std::filesystem::remove_all(dir);
}

TEST(every_game_has_its_vehicles) {
    for (const char* game : {"tm1", "tm2", "tm3", "tm4", "smallbrawl"}) CHECK(garage_vehicles(game).size() >= 12);
}

TEST(every_vehicle_can_go_to_every_other_game) {
    for (const char* to : {"tm1", "tm2", "tm3", "tm4", "smallbrawl"})
        for (const char* from : {"tm1", "tm2", "tm3", "tm4", "smallbrawl"})
            for (const GarageVehicle& v : garage_vehicles(from)) {
                if (std::string(from) == to) continue;
                if (!special_of({from, v.id, Driver::player1, {}, {}}, to)) std::printf("  %s/%s has no special in %s\n", from, v.id.c_str(), to);
                CHECK(special_of({from, v.id, Driver::player1, {}, {}}, to) != nullptr);
            }
}

TEST(what_a_player_brings_online_goes_in_a_line) {
    const OnlineOffer o = offer_from("tm3/auger = 1\ntm3/auger.armor = 9999\ntm1/spectre = 2\ncomputer = any\n", {"tm2", "tm3"}, 42);
    CHECK(offer_line(o) == "games=tm2,tm3;car=tm3/auger;any=42");
    const OnlineOffer back = read_offer(offer_line(o));
    CHECK(back.on && back.game == "tm3" && back.vehicle == "auger" && back.any && back.seed == 42 && back.games == o.games);
    CHECK(offer_line(offer_from("", {"tm2"}, 42)) == "games=tm2");
    CHECK(!read_offer("off").on && !read_offer("").on && !read_offer("car=tm3/auger").on);
    // What another player sends is never trusted.
    const OnlineOffer odd = read_offer("games=tm2,../..,tm2,tm9;car=tm3/../../auger;any=99999999999999999999;car=tm3;what=1;;=");
    CHECK(odd.on && odd.vehicle.empty() && odd.games == std::vector<std::string>{"tm2"});
    OnlineOffer longest = offer_from("smallbrawl/boss_piecemeal = 1\ncomputer = any\n", {"tm1", "tm2", "tm3", "tm4", "smallbrawl"}, 4294967295u);
    CHECK(offer_line(longest).size() < 200);
}

TEST(both_players_agree_on_the_vehicles) {
    const OnlineOffer a = read_offer("games=tm1,tm2,tm3;car=tm3/auger;any=5"), b = read_offer("games=tm2,tm3,tm4;car=tm4/orbital;any=6");
    const OnlineVehicles m = agree_on_vehicles(a, b, "tm2", true);
    CHECK_EQ(int(m.list.size()), 1);  // player 1 doesn't have Twisted Metal 4
    CHECK(!m.list.empty() && m.list[0].vehicle == "auger" && m.list[0].driver == Driver::player1 && m.list[0].numbers.empty() && m.list[0].special.empty());
    CHECK(m.any.on && m.any.seed == 5 && m.any.games == (std::vector<std::string>{"tm2", "tm3"}));
    CHECK_EQ(int(m.notes.size()), 3);
    CHECK(m.notes.size() > 1 && m.notes[1] == "player 2 can't bring Orbital: you both need the disc of Twisted Metal 4");
    // A duel has no rivals, and either player can keep imports out.
    CHECK(!agree_on_vehicles(a, b, "tm2", false).any.on);
    CHECK(agree_on_vehicles(a, read_offer("off"), "tm2", true).list.empty() && !agree_on_vehicles(a, read_offer("off"), "tm2", true).any.on);
    CHECK(agree_on_vehicles(a, a, "tm3", false).list.empty());  // it is one of the game's own there
    CHECK_EQ(int(agree_on_vehicles(a, a, "tm2", false).list.size()), 2);
}

TEST(two_players_can_drive_the_same_import) {
    const auto dir = std::filesystem::temp_directory_path() / "nativetm-imported-twice-test";
    std::filesystem::remove_all(dir);
    const ReadGameFile read = [](const std::string& game, const std::string& path, Bytes& out) {
        if (game == "tm3") out = bare_car_file();
        else out = path.find("TMS") != std::string::npos ? textures() : model();
        return true;
    };
    const ReadGameNumbers numbers = [](const std::string&) { return std::vector<NamedNumber>{{"axel.armor", 60}}; };
    const auto log = [](const std::string&) { CHECK(false); };
    const OnlineOffer o = read_offer("games=tm2,tm3;car=tm2/axel;any=3");
    const OnlineVehicles m = agree_on_vehicles(o, o, "tm3", false);
    const std::vector<std::string> made = make_imports(m.list, "tm3", read, numbers, dir, log);
    CHECK_EQ(int(made.size()), 2);
    if (made.size() != 2) return;
    CHECK(made[0].substr(0, 2) == "1=" && made[1].substr(0, 2) == "2=" && made[0].substr(2) == made[1].substr(2));
    const std::filesystem::path folder = made[0].substr(2);
    CHECK(std::filesystem::exists(folder / "shown.bin"));
    // The computer picking it as well leaves the player's as it is.
    AnyVehicle any{true, 0, {"tm2"}};
    for (; any.seed < 400; ++any.seed) {
        bool there = false;
        for (const Import& i : pick_any("tm3", m.list, any).drivers) there |= i.vehicle == "axel";
        if (there) break;
    }
    CHECK(any.seed < 400);
    std::vector<std::string> all = make_imports(m.list, "tm3", read, numbers, dir, log, any);
    CHECK(all.size() > 2 && std::filesystem::exists(folder / "shown.bin"));
    // What is made is told apart by what ends up in the game.
    const uint64_t was = imports_fingerprint(made);
    CHECK(was == imports_fingerprint(made) && was != imports_fingerprint({made[0]}) && was != imports_fingerprint({}));
    std::ofstream(folder / "shown.bin") << "another picture";
    CHECK(was == imports_fingerprint(made));
    std::ofstream(folder / "car.bin", std::ios::app) << "x";
    CHECK(was != imports_fingerprint(made));
    std::filesystem::remove_all(dir);
}

namespace {

// Sixteen lumpy cars, put in every game: their files must be the same
// whatever built NativeTM, or two players' PCs couldn't agree on them.
void print_hashes() {
    uint32_t dice = 1;
    const auto roll = [&](int n) { return int((dice = dice * 1664525u + 1013904223u) >> 8) % n; };
    const auto print = [](const char* what, int k, const Bytes& b) {
        uint64_t h = 1469598103934665603ull;
        for (uint8_t c : b) h = (h ^ c) * 1099511628211ull;
        std::printf("[hash] vehicle %d %s %016llx\n", k, what, static_cast<unsigned long long>(h));
    };
    for (int k = 0; k < 16; ++k) {
        Vehicle v = boxy();
        for (uint32_t& c : v.textures[0].pixels) c = 0xFF000000u | uint32_t(roll(0x1000000));
        for (int extra = 0; extra < 6; ++extra) {
            Part p = v.parts[size_t(extra % 2 ? 0 : roll(int(v.parts.size())))];
            p.wheel = false;
            for (Vec3& c : p.vertices) c = {c.x * float(50 + roll(97)) / 97, c.y * float(50 + roll(89)) / 97, c.z * float(50 + roll(83)) / 97};
            p.place.t = {float(roll(401) - 200) / 7, float(roll(601) - 300) / 7, float(roll(301)) / 7};
            v.parts.push_back(p);
        }
        v.measure();
        std::string err;
        Bytes a, b;
        if (port_to_tm1(v, 0.37f, a, err)) print("tm1", k, a);
        if (port_to_tm2(v, 1.13f, 77, model(), textures(), a, b, err)) print("tm2 model", k, a), print("tm2 textures", k, b);
        PaintedCar painted;
        if (paint_car(v, 311.3f, 640, 0, 192, 64, painted, err) && write_car(painted, {}, bare_car_file(), a, err)) print("tm3", k, a);
        PaintedCar shadowed;
        if (paint_car(v, 97.7f, 640, 0, 192, 64, shadowed, err, true) && write_mr_car(shadowed, {}, whole_mr_file(), a, err)) print("tm4", k, a);
        if (write_psx_car(v, 211.9f, whole_psx_file(), a, err)) print("smallbrawl", k, a);
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--hashes") return print_hashes(), 0;
    return run_all_tests();
}
