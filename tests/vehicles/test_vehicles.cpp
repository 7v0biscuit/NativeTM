// Vehicle models: reading them, and drawing the preview. The car here is made
// up; no game's data is in the tests.
#include <cmath>
#include <cstring>

#include "dmd.h"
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
    size_t textured(int a, int c, int d, int e, uint32_t page, uint32_t command = 0x2C, uint32_t window = 0) {
        const size_t at = b.size();
        w(window ? 0x090A0184u : 0x09090104u);
        h(a), h(c), h(d), h(e);
        w(0);
        w(command << 24 | 0x808080u);
        w(0x0000), w(page << 16 | 0x0003), w(0x0300), w(0x0303);
        if (window) w(window);
        return at;
    }
    size_t plain(int a, int c, int d, uint32_t colour) {
        const size_t at = b.size();
        w(0x04050100u);
        h(a), h(c), h(d), h(0);
        w(0);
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

int main() { return run_all_tests(); }
