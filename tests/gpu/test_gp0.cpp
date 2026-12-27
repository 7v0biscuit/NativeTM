#include <vector>

#include "../testing.h"
#include "backend.h"
#include "gpu.h"

namespace {
struct Recorder {
    int triangles = 0, rects = 0, lines = 0, fills = 0, copies = 0, writes = 0, syncs = 0;
    std::vector<GpuVertex> line_points;
    std::vector<GpuVertex> tri_points;
    GpuDrawState last{};
    int rx = 0, ry = 0, rw = 0, rh = 0;
};
Recorder rec;

GpuBackend recorder_backend() {
    GpuBackend b{};
    b.self = &rec;
    b.triangle = [](void* s, const GpuDrawState* st, const GpuVertex* v) {
        static_cast<Recorder*>(s)->triangles++;
        for (int i = 0; i < 3; ++i) static_cast<Recorder*>(s)->tri_points.push_back(v[i]);
        static_cast<Recorder*>(s)->last = *st;
    };
    b.rect = [](void* s, const GpuDrawState* st, int x, int y, int w, int h, const GpuVertex*) {
        auto* r = static_cast<Recorder*>(s);
        r->rects++;
        r->last = *st;
        r->rx = x; r->ry = y; r->rw = w; r->rh = h;
    };
    b.line = [](void* s, const GpuDrawState*, const GpuVertex v[2]) {
        auto* r = static_cast<Recorder*>(s);
        r->lines++;
        r->line_points.push_back(v[0]);
        r->line_points.push_back(v[1]);
    };
    b.fill = [](void* s, int, int, int, int, uint16_t) { static_cast<Recorder*>(s)->fills++; };
    b.copy = [](void* s, int, int, int, int, int, int) { static_cast<Recorder*>(s)->copies++; };
    b.write = [](void* s, int, int, int, int) { static_cast<Recorder*>(s)->writes++; };
    b.sync_read = [](void* s, int, int, int, int) { static_cast<Recorder*>(s)->syncs++; };
    return b;
}
GpuBackend g_backend = recorder_backend();

void start() {
    rec = Recorder{};
    gpu_init(&g_backend);
    gpu_set_precise_lookup(nullptr);
}
uint16_t px(int x, int y) { return gpu_vram()[(y & 511) * 1024 + (x & 1023)]; }
uint32_t xy(int x, int y) { return (uint32_t(y & 0xFFFF) << 16) | uint32_t(x & 0xFFFF); }
}  // namespace

TEST(fill_rect_rounds_to_16) {
    start();
    gpu_gp0_write(0x020000FF);  // red
    gpu_gp0_write(xy(20, 10));  // x rounds down to 16
    gpu_gp0_write(xy(5, 2));    // width rounds up to 16
    CHECK_EQ(int(px(16, 10)), 0x001F);
    CHECK_EQ(int(px(31, 11)), 0x001F);
    CHECK_EQ(int(px(32, 10)), 0);
    CHECK_EQ(int(px(15, 10)), 0);
    CHECK_EQ(int(px(16, 12)), 0);
    CHECK_EQ(rec.fills, 1);
}

TEST(cpu_to_vram_then_read_back) {
    start();
    gpu_gp0_write(0xA0000000);
    gpu_gp0_write(xy(100, 50));
    gpu_gp0_write(xy(3, 2));  // 6 pixels = 3 words
    gpu_gp0_write(0x22221111);
    gpu_gp0_write(0x44443333);
    gpu_gp0_write(0x66665555);
    CHECK_EQ(int(px(100, 50)), 0x1111);
    CHECK_EQ(int(px(102, 50)), 0x3333);
    CHECK_EQ(int(px(100, 51)), 0x4444);
    CHECK_EQ(int(px(102, 51)), 0x6666);
    CHECK_EQ(rec.writes, 1);
    gpu_gp0_write(0xC0000000);
    gpu_gp0_write(xy(100, 50));
    gpu_gp0_write(xy(3, 2));
    CHECK((gpu_status() & (1u << 27)) != 0);
    CHECK_EQ(gpu_read(), 0x22221111u);
    CHECK_EQ(gpu_read(), 0x44443333u);
    CHECK_EQ(gpu_read(), 0x66665555u);
    CHECK((gpu_status() & (1u << 27)) == 0);
    CHECK_EQ(rec.syncs, 1);
}

TEST(upload_respects_mask_bits) {
    start();
    gpu_vram()[0] = 0x8000;      // protected by its mask bit
    gpu_gp0_write(0xE6000003);   // set mask on write, check mask
    gpu_gp0_write(0xA0000000);
    gpu_gp0_write(xy(0, 0));
    gpu_gp0_write(xy(2, 1));
    gpu_gp0_write(0x00020001);
    CHECK_EQ(int(px(0, 0)), 0x8000);
    CHECK_EQ(int(px(1, 0)), 0x8002);
}

TEST(vram_copy_moves_pixels) {
    start();
    gpu_vram()[10 * 1024 + 10] = 0x1234;
    gpu_vram()[11 * 1024 + 11] = 0x5678;
    gpu_gp0_write(0x80000000);
    gpu_gp0_write(xy(10, 10));
    gpu_gp0_write(xy(500, 300));
    gpu_gp0_write(xy(2, 2));
    CHECK_EQ(int(px(500, 300)), 0x1234);
    CHECK_EQ(int(px(501, 301)), 0x5678);
    CHECK_EQ(rec.copies, 1);
}

TEST(overlapping_copy_does_not_smear) {
    start();
    for (int y = 0; y < 3; ++y) gpu_vram()[y * 1024] = uint16_t(0x10 + y);
    gpu_gp0_write(0x80000000);
    gpu_gp0_write(xy(0, 0));
    gpu_gp0_write(xy(0, 1));  // one row down, overlapping
    gpu_gp0_write(xy(1, 3));
    CHECK_EQ(int(px(0, 1)), 0x10);
    CHECK_EQ(int(px(0, 2)), 0x11);
    CHECK_EQ(int(px(0, 3)), 0x12);
}

TEST(fill_and_upload_wrap_at_edges) {
    start();
    gpu_gp0_write(0x02FFFFFF);
    gpu_gp0_write(xy(1008, 510));
    gpu_gp0_write(xy(32, 4));  // 16 past the right edge, 2 past the bottom
    CHECK_EQ(int(px(1023, 511)), 0x7FFF);
    CHECK_EQ(int(px(0, 0)), 0x7FFF);
    CHECK_EQ(int(px(15, 1)), 0x7FFF);
    CHECK_EQ(int(px(16, 0)), 0);
    gpu_gp0_write(0xA0000000);
    gpu_gp0_write(xy(1023, 511));
    gpu_gp0_write(xy(2, 2));
    gpu_gp0_write(0x0BBB0AAA);
    gpu_gp0_write(0x0DDD0CCC);
    CHECK_EQ(int(px(1023, 511)), 0x0AAA);
    CHECK_EQ(int(px(0, 511)), 0x0BBB);
    CHECK_EQ(int(px(1023, 0)), 0x0CCC);
    CHECK_EQ(int(px(0, 0)), 0x0DDD);
}

TEST(environment_commands_set_state) {
    start();
    gpu_gp0_write(0xE2000000 | (3u << 15) | (2u << 10) | (5u << 5) | 4u);
    gpu_gp0_write(0xE3000000 | (20u << 10) | 10u);
    gpu_gp0_write(0xE4000000 | (220u << 10) | 300u);
    gpu_gp0_write(0xE5000000 | ((uint32_t(-5) & 0x7FF) << 11) | 100u);
    gpu_gp0_write(0xE6000001);
    gpu_gp0_write(0x60FF0000);  // rect, variable size
    gpu_gp0_write(xy(1, 2));
    gpu_gp0_write(xy(8, 4));
    CHECK_EQ(rec.rects, 1);
    CHECK_EQ(rec.rx, 101);
    CHECK_EQ(rec.ry, -3);
    CHECK_EQ(rec.rw, 8);
    CHECK_EQ(rec.rh, 4);
    CHECK_EQ(rec.last.texwindow, (3u << 15) | (2u << 10) | (5u << 5) | 4u);
    CHECK_EQ(int(rec.last.clip_x0), 10);
    CHECK_EQ(int(rec.last.clip_y0), 20);
    CHECK_EQ(int(rec.last.clip_x1), 300);
    CHECK_EQ(int(rec.last.clip_y1), 220);
    CHECK((rec.last.flags & GPU_SET_MASK) != 0);
    CHECK((rec.last.flags & GPU_CHECK_MASK) == 0);
}

TEST(polygon_packets_and_quads) {
    start();
    gpu_gp0_write(0x28FFFFFF);  // flat quad: 4 vertices -> 2 triangles
    for (int i = 0; i < 4; ++i) gpu_gp0_write(xy(i, i));
    CHECK_EQ(rec.triangles, 2);
    gpu_gp0_write(0x3C808080);  // shaded textured quad: 12 words after the command
    gpu_gp0_write(xy(0, 0));
    gpu_gp0_write(0x12340000);  // clut in the top half
    for (int i = 0; i < 3; ++i) {
        gpu_gp0_write(0x00808080);
        gpu_gp0_write(xy(i + 1, 0));
        gpu_gp0_write(i == 0 ? 0x00950000u : 0u);  // texpage on the second vertex
    }
    CHECK_EQ(rec.triangles, 4);
    CHECK((rec.last.flags & GPU_TEXTURED) != 0);
    CHECK((rec.last.flags & GPU_GOURAUD) != 0);
    CHECK_EQ(int(rec.last.clut), 0x1234);
    CHECK_EQ(int(rec.last.texpage & 0x1FF), 0x95);
}

TEST(polyline_terminator_ends_packet) {
    start();
    gpu_gp0_write(0x48FFFFFF);  // flat polyline
    gpu_gp0_write(xy(0, 0));
    gpu_gp0_write(xy(10, 0));
    gpu_gp0_write(xy(10, 10));
    gpu_gp0_write(0x55555555);  // terminator
    CHECK_EQ(rec.lines, 2);
    gpu_gp0_write(0x02000000);  // the next packet is parsed normally (a fill)
    gpu_gp0_write(xy(0, 0));
    gpu_gp0_write(xy(16, 1));
    CHECK_EQ(rec.fills, 1);
}

// A lookup that knows one vertex word: 0x00140010 (x=16, y=20) stored at
// 0x1004, really at x=16.3125, y=19.75.
int lookup_calls = 0;
int fake_lookup(uint32_t addr, uint32_t word, int32_t* x16, int32_t* y16) {
    lookup_calls++;
    if (addr != 0x1004 || word != 0x00140010u) return 0;
    *x16 = 16 * 16 + 5;
    *y16 = 20 * 16 - 4;
    return 1;
}
void flat_triangle_from(uint32_t base, uint32_t v0) {
    gpu_gp0_write_from(0x20FFFFFF, base);
    gpu_gp0_write_from(v0, base + 4);
    gpu_gp0_write_from(xy(40, 20), base + 8);
    gpu_gp0_write_from(xy(16, 40), base + 12);
}

TEST(precise_lookup_refines_vertex_from_memory) {
    start();
    gpu_gp0_write(0xE5000000 | (3u << 11) | 2u);  // draw offset (2, 3)
    gpu_set_precise_lookup(fake_lookup);
    flat_triangle_from(0x1000, xy(16, 20));
    CHECK_EQ(rec.triangles, 1);
    CHECK_EQ(int(rec.tri_points[0].x), (16 + 2) * 16 + 5);
    CHECK_EQ(int(rec.tri_points[0].y), (20 + 3) * 16 - 4);
    CHECK_EQ(int(rec.tri_points[1].x), (40 + 2) * 16);
}

TEST(precise_lookup_ignored_when_word_differs_or_unset) {
    start();
    gpu_set_precise_lookup(fake_lookup);
    flat_triangle_from(0x1000, xy(17, 20));  // word changed since the GTE wrote it
    CHECK_EQ(int(rec.tri_points[0].x), 17 * 16);
    gpu_set_precise_lookup(nullptr);
    flat_triangle_from(0x1000, xy(16, 20));
    CHECK_EQ(int(rec.tri_points[3].x), 16 * 16);
}

TEST(port_writes_have_no_address) {
    start();
    lookup_calls = 0;
    gpu_set_precise_lookup(fake_lookup);
    gpu_gp0_write(0x20FFFFFF);
    gpu_gp0_write(xy(16, 20));
    gpu_gp0_write(xy(40, 20));
    gpu_gp0_write(xy(16, 40));
    CHECK_EQ(lookup_calls, 0);
    CHECK_EQ(int(rec.tri_points[0].x), 16 * 16);
}

int from_3d_calls = 0;
int fake_from_3d(uint32_t addr, uint32_t word) {
    from_3d_calls++;
    return addr == 0x2004 && word == xy(0, 20);
}
void wide_start() {
    start();
    gpu_gp1_write(0x08000001);  // 320 pixels wide
    gpu_set_widescreen_2d(fake_from_3d);
}

TEST(widescreen_narrows_flat_2d_drawing_around_the_centre) {
    wide_start();
    gpu_gp0_write(0x20FFFFFF);
    gpu_gp0_write(xy(0, 20));
    gpu_gp0_write(xy(160, 20));
    gpu_gp0_write(xy(320, 40));
    gpu_set_widescreen_2d(nullptr);
    CHECK_EQ(int(rec.tri_points[0].x), 40 * 16);   // 160 - 160 * 3/4
    CHECK_EQ(int(rec.tri_points[1].x), 160 * 16);
    CHECK_EQ(int(rec.tri_points[2].x), 280 * 16);
    CHECK_EQ(int(rec.tri_points[2].y), 40 * 16);   // y unchanged
}

TEST(widescreen_leaves_vertices_the_gte_projected) {
    wide_start();
    gpu_gp0_write_from(0x20FFFFFF, 0x2000);
    gpu_gp0_write_from(xy(0, 20), 0x2004);    // came from the GTE
    gpu_gp0_write_from(xy(160, 20), 0x2008);
    gpu_gp0_write_from(xy(320, 40), 0x200C);
    gpu_set_widescreen_2d(nullptr);
    CHECK_EQ(int(rec.tri_points[0].x), 0);
    CHECK_EQ(int(rec.tri_points[2].x), 280 * 16);  // a flat vertex in the same polygon still narrows
}

int no_middle(uint32_t, uint32_t, int32_t*) { return 0; }
// Screen positions the game has copied about: found by where they are.
int fake_copied(uint32_t word, GpuProjected* out) {
    if (word != xy(160, 20) && word != xy(320, 40)) return 0;
    *out = {int32_t(word & 0xFFFF) * 16 + 3, int32_t(word >> 16) * 16 - 2, 1, 0x80000009u, 700.0f, 160 * 16};
    return 1;
}
uint32_t fake_point(uint32_t addr, uint32_t, float* depth, int32_t* x16, int32_t* y16) {
    if (addr != 0x2004) return 0;
    *depth = 500.0f;
    *x16 = 1;
    *y16 = 20 * 16;
    return 0x80000001u;
}
void triangle_from(uint32_t base, uint32_t a, uint32_t b, uint32_t c) {
    gpu_gp0_write_from(0x20FFFFFF, base);
    gpu_gp0_write_from(a, base + 4);
    gpu_gp0_write_from(b, base + 8);
    gpu_gp0_write_from(c, base + 12);
}

TEST(copied_corners_count_when_another_is_known_to_be_projected) {
    wide_start();
    gpu_set_copied_lookup(fake_from_3d, fake_copied, no_middle);
    gpu_set_point_lookup(fake_point);
    triangle_from(0x2000, xy(0, 20), xy(160, 20), xy(320, 40));
    gpu_set_copied_lookup(nullptr, nullptr, nullptr);
    gpu_set_point_lookup(nullptr);
    gpu_set_widescreen_2d(nullptr);
    CHECK_EQ(int(rec.tri_points[2].x), 320 * 16);  // not narrowed: it's part of the scenery
    CHECK_EQ(rec.tri_points[0].point, 0x80000001u);
    CHECK_EQ(rec.tri_points[2].point, 0x80000009u);
    CHECK_EQ(int(rec.tri_points[2].exact_x), 320 * 16 + 3);
    CHECK(rec.tri_points[2].depth == 700.0f);
}

uint32_t far_out(uint32_t addr, uint32_t, float* depth, int32_t* x16, int32_t* y16) {
    *depth = 150.0f;
    *x16 = addr == 0x2004 ? 5000 * 16 : addr == 0x2008 ? 31 * 16 : 90 * 16;
    *y16 = 20 * 16;
    return 0x80000001u;
}

TEST(a_corner_cut_off_at_the_limit_goes_where_it_is) {
    start();
    gpu_set_point_lookup(far_out);
    triangle_from(0x2000, xy(1010, 20), xy(30, 20), xy(30, 20));
    gpu_set_point_lookup(nullptr);
    CHECK_EQ(int(rec.tri_points[0].x), 5000 * 16);
    CHECK(rec.tri_points[0].depth == 150.0f);
    CHECK_EQ(int(rec.tri_points[1].x), 30 * 16);  // the console's own rounding
    CHECK(rec.tri_points[1].depth == 150.0f);
    CHECK_EQ(int(rec.tri_points[2].x), 90 * 16);  // put there by the game itself, wrongly
}

TEST(what_the_console_skips_stays_skipped) {
    // Too wide by where the console puts its corners: not drawn, wherever they are.
    start();
    gpu_set_point_lookup(far_out);
    triangle_from(0x2000, xy(1023, 20), 20u << 16 | (uint32_t(-10) & 0xFFFF), xy(30, 20));
    gpu_set_point_lookup(nullptr);
    CHECK_EQ(rec.triangles, 0);
}

// A symbol in a gauge at 280, 200: projected around there, not around 160.
int first_from_3d(uint32_t addr, uint32_t) { return addr == 0x2004; }
int symbol_copied(uint32_t word, GpuProjected* out) {
    if (word == xy(270, 190)) return 0;
    *out = {int32_t(word & 0xFFFF) * 16, int32_t(word >> 16) * 16, 1, 0x80000009u, 700.0f, 280 * 16};
    return 1;
}

TEST(a_symbol_projected_into_a_gauge_moves_with_it) {
    wide_start();
    gpu_set_widescreen_2d(first_from_3d);
    gpu_set_copied_lookup(first_from_3d, symbol_copied, no_middle);
    triangle_from(0x2000, xy(270, 190), xy(290, 190), xy(280, 210));  // the first is known by its address
    gpu_set_copied_lookup(nullptr, nullptr, nullptr);
    gpu_set_widescreen_2d(nullptr);
    // The gauge's middle goes from 280 to 250, and so does all of the symbol.
    CHECK_EQ(int(rec.tri_points[0].x), 240 * 16);
    CHECK_EQ(int(rec.tri_points[1].x), 260 * 16);
    CHECK_EQ(int(rec.tri_points[2].x), 250 * 16);
}

int all_from_3d(uint32_t, uint32_t) { return 1; }

int around_280(uint32_t, uint32_t, int32_t* middle16) {
    *middle16 = 280 * 16;
    return 1;
}
// Something in the scenery landed on the same pixels since.
int scenery_copied(uint32_t word, GpuProjected* out) {
    *out = {int32_t(word & 0xFFFF) * 16, int32_t(word >> 16) * 16, 1, 0x80000009u, 700.0f, 160 * 16};
    return 1;
}
int32_t known_symbol_in_view(uint32_t left) {
    wide_start();
    gpu_gp0_write(0xE3000000 | left);
    gpu_gp0_write(0xE4000000 | 239u << 10 | 319u);
    gpu_set_widescreen_2d(all_from_3d);
    gpu_set_copied_lookup(all_from_3d, scenery_copied, around_280);
    triangle_from(0x2000, xy(270, 200), xy(290, 190), xy(280, 210));
    gpu_set_copied_lookup(nullptr, nullptr, nullptr);
    gpu_set_widescreen_2d(nullptr);
    return rec.tri_points[0].x;
}

TEST(a_symbol_whose_corners_are_all_known_moves_too) { CHECK_EQ(known_symbol_in_view(0), 240 * 16); }

TEST(a_view_beside_another_stays) {
    // From 240 to 319, around its own middle: 280.
    CHECK_EQ(known_symbol_in_view(240), 270 * 16);
}

TEST(a_flat_shape_with_a_corner_where_a_point_is_stays_flat) {
    wide_start();
    gpu_set_copied_lookup(fake_from_3d, fake_copied, no_middle);
    gpu_set_point_lookup(fake_point);
    triangle_from(0x3000, xy(0, 60), xy(160, 20), xy(320, 40));  // two of three
    triangle_from(0x3000, xy(320, 40), xy(160, 20), xy(320, 40));  // every one: a copy
    gpu_set_copied_lookup(nullptr, nullptr, nullptr);
    gpu_set_point_lookup(nullptr);
    gpu_set_widescreen_2d(nullptr);
    CHECK_EQ(int(rec.tri_points[2].x), 280 * 16);
    CHECK_EQ(rec.tri_points[2].point, 0u);
    CHECK_EQ(int(rec.tri_points[3].x), 320 * 16);
    CHECK_EQ(rec.tri_points[3].point, 0x80000009u);
}

uint32_t all_points(uint32_t addr, uint32_t word, float* depth, int32_t* x16, int32_t* y16) {
    if (addr == 0x500C) return 0;
    *depth = 200.0f + float(addr & 0xFF);
    *x16 = int32_t(word & 0xFFFF) * 16;
    *y16 = int32_t(word >> 16) * 16;
    return 0x80000001u + addr;
}
int perspective_at(uint32_t base, uint32_t command) {
    gpu_gp0_write_from(command, base);
    for (uint32_t i = 0; i < 3; ++i) {
        gpu_gp0_write_from(xy(int(i) * 20, int(i & 1) * 30), base + 4 + i * 8);
        gpu_gp0_write_from(0, base + 8 + i * 8);
    }
    return (rec.last.flags & GPU_PERSPECTIVE) != 0;
}

TEST(textures_go_in_perspective_when_every_corner_has_a_depth) {
    start();
    gpu_set_point_lookup(all_points);
    gpu_set_true_textures(1);
    CHECK_EQ(perspective_at(0x4000, 0x24808080), 1);
    CHECK_EQ(perspective_at(0x5000, 0x24808080), 0);  // one corner of unknown depth
    gpu_set_true_textures(0);
    CHECK_EQ(perspective_at(0x4000, 0x24808080), 0);
    gpu_set_point_lookup(nullptr);
}

TEST(copied_corners_get_their_unrounded_place) {
    start();
    gpu_set_precise_lookup(fake_lookup);
    gpu_set_copied_lookup(fake_from_3d, fake_copied, no_middle);
    triangle_from(0x2000, xy(0, 20), xy(160, 20), xy(320, 40));
    gpu_set_copied_lookup(nullptr, nullptr, nullptr);
    gpu_set_precise_lookup(nullptr);
    CHECK_EQ(int(rec.tri_points[1].x), 160 * 16 + 3);
    CHECK_EQ(int(rec.tri_points[1].y), 20 * 16 - 2);
}

TEST(widescreen_narrows_2d_rectangles_into_textured_triangles) {
    wide_start();
    gpu_gp0_write(0x60FFFFFF);  // flat rectangle, variable size
    gpu_gp0_write(xy(0, 0));
    gpu_gp0_write(xy(320, 16));
    gpu_set_widescreen_2d(nullptr);
    CHECK_EQ(rec.rects, 0);
    CHECK_EQ(rec.triangles, 2);
    int lo = 1 << 30, hi = -(1 << 30);
    for (auto& v : rec.tri_points) { lo = v.x < lo ? v.x : lo; hi = v.x > hi ? v.x : hi; }
    CHECK_EQ(lo, 40 * 16);
    CHECK_EQ(hi, 280 * 16);
}

TEST(widescreen_off_draws_rectangles_as_rectangles) {
    start();
    gpu_gp0_write(0x60FFFFFF);
    gpu_gp0_write(xy(0, 0));
    gpu_gp0_write(xy(320, 16));
    CHECK_EQ(rec.rects, 1);
    CHECK_EQ(rec.rw, 320);
}

void split_start(int mode, int x1, int y1) {
    start();
    gpu_gp1_write(0x08000001);  // 320 x 240
    gpu_gp0_write(0xE3000000);  // drawing area from 0,0
    gpu_gp0_write(0xE4000000u | (uint32_t)(y1 << 10) | (uint32_t)x1);
    gpu_gp0_write(0xE5000000);  // offset 0,0
    gpu_set_split_2d(mode, fake_from_3d);
}

TEST(split_2d_halves_flat_shapes_around_their_centre) {
    split_start(1, 319, 119);  // the top half of a 320 x 240 screen
    gpu_gp0_write(0x20FFFFFF);
    gpu_gp0_write(xy(0, 10));
    gpu_gp0_write(xy(160, 110));
    gpu_gp0_write(xy(320, 60));
    gpu_set_split_2d(0, nullptr);
    CHECK_EQ(int(rec.tri_points[0].y), 35 * 16);   // 60 + (10 - 60) / 2
    CHECK_EQ(int(rec.tri_points[1].y), 85 * 16);   // 60 + (110 - 60) / 2
    CHECK_EQ(int(rec.tri_points[2].y), 60 * 16);   // the centre stays
    CHECK_EQ(int(rec.tri_points[1].x), 160 * 16);  // x unchanged
}

TEST(split_2d_leaves_gte_vertices_and_full_areas) {
    split_start(1, 319, 119);
    gpu_gp0_write_from(0x20FFFFFF, 0x2000);
    gpu_gp0_write_from(xy(0, 20), 0x2004);  // came from the GTE
    gpu_gp0_write_from(xy(160, 20), 0x2008);
    gpu_gp0_write_from(xy(320, 40), 0x200C);
    CHECK_EQ(int(rec.tri_points[0].y), 20 * 16);  // from the GTE: unchanged
    CHECK_EQ(int(rec.tri_points[1].y), 25 * 16);  // flat ones around their centre (30)
    CHECK_EQ(int(rec.tri_points[2].y), 35 * 16);
    gpu_gp0_write(0xE4000000u | (239u << 10) | 319u);  // whole screen: nothing changes
    gpu_gp0_write(0x20FFFFFF);
    gpu_gp0_write(xy(0, 10));
    gpu_gp0_write(xy(160, 110));
    gpu_gp0_write(xy(320, 60));
    gpu_set_split_2d(0, nullptr);
    CHECK_EQ(int(rec.tri_points[3].y), 10 * 16);
    CHECK_EQ(int(rec.tri_points[4].y), 110 * 16);
}

TEST(split_2d_left_right_halves_x) {
    split_start(2, 159, 239);  // the left half
    gpu_gp0_write(0x20FFFFFF);
    gpu_gp0_write(xy(10, 0));
    gpu_gp0_write(xy(150, 0));
    gpu_gp0_write(xy(80, 100));
    gpu_set_split_2d(0, nullptr);
    CHECK_EQ(int(rec.tri_points[0].x), 45 * 16);
    CHECK_EQ(int(rec.tri_points[1].x), 115 * 16);
    CHECK_EQ(int(rec.tri_points[2].x), 80 * 16);
    CHECK_EQ(int(rec.tri_points[2].y), 100 * 16);
}

TEST(split_2d_rectangles_become_halved_triangles) {
    split_start(1, 319, 119);
    gpu_gp0_write(0x60FFFFFF);  // flat rectangle near the bottom of the half
    gpu_gp0_write(xy(10, 100));
    gpu_gp0_write(xy(40, 16));
    gpu_set_split_2d(0, nullptr);
    CHECK_EQ(rec.rects, 0);
    CHECK_EQ(rec.triangles, 2);
    int lo = 1 << 30, hi = -(1 << 30);
    for (auto& v : rec.tri_points) { lo = v.y < lo ? v.y : lo; hi = v.y > hi ? v.y : hi; }
    CHECK_EQ(lo, 104 * 16);  // 100..116 halved around 108
    CHECK_EQ(hi, 112 * 16);
}

int main() { return run_all_tests(); }
