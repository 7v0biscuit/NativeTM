#include "../testing.h"
#include "backend.h"
#include "gpu.h"

namespace {
uint16_t* vram() { return gpu_vram(); }
uint16_t px(int x, int y) { return vram()[y * 1024 + x]; }
uint32_t xy(int x, int y) { return (uint32_t(y & 0xFFFF) << 16) | uint32_t(x & 0xFFFF); }
int red(uint16_t p) { return p & 31; }

void start() {
    gpu_init(soft_renderer_create(gpu_vram()));
    gpu_gp0_write(0xE3000000);                       // draw area 0,0 ..
    gpu_gp0_write(0xE4000000 | (511u << 10) | 1023u);  // .. 1023,511
}
int count_nonzero(int w, int h) {
    int n = 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) n += px(x, y) != 0;
    return n;
}
void flat_tri(uint32_t colour, int x0, int y0, int x1, int y1, int x2, int y2) {
    gpu_gp0_write(0x20000000 | colour);
    gpu_gp0_write(xy(x0, y0));
    gpu_gp0_write(xy(x1, y1));
    gpu_gp0_write(xy(x2, y2));
}
// Puts a 16-entry CLUT at (0,500) and returns its attribute.
uint16_t put_clut() {
    for (int i = 0; i < 16; ++i) vram()[500 * 1024 + i] = uint16_t(i ? (i | 0x0400) : 0);
    return uint16_t(500 << 6);
}
// Textured raw sprite: 0x65 = textured, raw, variable size.
void sprite(int x, int y, int w, int h, uint8_t u, uint8_t v, uint16_t clut, uint32_t extra = 0) {
    gpu_gp0_write(0x65000000 | extra);
    gpu_gp0_write(xy(x, y));
    gpu_gp0_write((uint32_t(clut) << 16) | (uint32_t(v) << 8) | u);
    gpu_gp0_write(xy(w, h));
}
}  // namespace

TEST(flat_triangle_fills_expected_pixels) {
    start();
    flat_tri(0x0000F8, 0, 0, 4, 0, 0, 4);
    CHECK_EQ(count_nonzero(8, 8), 10);
    CHECK_EQ(int(px(0, 0)), 31);
    CHECK_EQ(int(px(3, 0)), 31);
    CHECK_EQ(int(px(0, 3)), 31);
    CHECK_EQ(int(px(4, 0)), 0);
    CHECK_EQ(int(px(2, 2)), 0);
}

TEST(gouraud_interpolates_colour) {
    start();
    gpu_gp0_write(0x30000000);  // shaded triangle, vertex 0 black
    gpu_gp0_write(xy(0, 0));
    gpu_gp0_write(0x0000F8);    // vertex 1 red
    gpu_gp0_write(xy(64, 0));
    gpu_gp0_write(0x000000);
    gpu_gp0_write(xy(0, 64));
    CHECK_EQ(red(px(0, 0)), 0);
    CHECK(red(px(16, 0)) > 0 && red(px(16, 0)) < red(px(48, 0)));
    CHECK(red(px(62, 0)) >= 29);
}

TEST(textured_4bit_uses_clut) {
    start();
    uint16_t clut = put_clut();
    gpu_gp0_write(0xE1000000);  // texpage 0,0, 4-bit
    vram()[0] = 0x4321;          // texels u=0..3 -> indices 1,2,3,4
    sprite(100, 100, 4, 1, 0, 0, clut);
    CHECK_EQ(int(px(100, 100)), 0x0401);
    CHECK_EQ(int(px(101, 100)), 0x0402);
    CHECK_EQ(int(px(103, 100)), 0x0404);
}

TEST(textured_8bit_and_15bit) {
    start();
    for (int i = 0; i < 256; ++i) vram()[501 * 1024 + i] = uint16_t(0x0100 | i);
    gpu_gp0_write(0xE1000000 | (1u << 7) | 1u);  // texpage x=64, 8-bit
    vram()[64] = 0x0705;
    sprite(10, 10, 2, 1, 0, 0, uint16_t(501 << 6));
    CHECK_EQ(int(px(10, 10)), 0x0105);
    CHECK_EQ(int(px(11, 10)), 0x0107);
    gpu_gp0_write(0xE1000000 | (2u << 7) | 2u);  // texpage x=128, 15-bit
    vram()[128 + 1] = 0x1234;
    sprite(20, 10, 1, 1, 1, 0, 0);
    CHECK_EQ(int(px(20, 10)), 0x1234);
}

namespace {
// A 15-bit texture whose colour at (u, v) is u + 1, drawn as a flat strip that
// goes away from the viewer to the right: three times as far there.
int strip_texel(int x, bool in_space) {
    start();
    for (int y = 0; y < 256; ++y)
        for (int u = 0; u < 256; ++u) vram()[y * 1024 + 512 + u] = uint16_t(u + 1);
    GpuDrawState s{};
    s.texpage = 8 | (2 << 7);
    s.clip_x1 = 1023;
    s.clip_y1 = 511;
    s.flags = uint8_t(GPU_TEXTURED | GPU_RAW | (in_space ? GPU_PERSPECTIVE : 0));
    GpuVertex v[3]{};
    v[1].x = 200 * 16;
    v[2].y = 200 * 16;
    v[0].depth = v[2].depth = 100.0f;
    v[1].depth = 300.0f;
    v[1].u = 200;
    gpu_backend()->triangle(gpu_backend()->self, &s, v);
    return px(x, 0) - 1;
}
}  // namespace

TEST(a_texture_follows_its_surface_into_the_distance) {
    CHECK_EQ(strip_texel(100, false), 100);  // the console's way: evenly over the screen
    CHECK_EQ(strip_texel(100, true), 50);    // half way across is a quarter of the way along
    CHECK_EQ(strip_texel(0, true), 0);
    CHECK_EQ(strip_texel(150, true), 100);
}

TEST(transparent_texel_skipped) {
    start();
    uint16_t clut = put_clut();
    gpu_gp0_write(0xE1000000);
    vram()[0] = 0x0010;  // u=0 -> index 0 (transparent), u=1 -> index 1
    vram()[200 * 1024 + 200] = 0x7777;
    sprite(200, 200, 2, 1, 0, 0, clut);
    CHECK_EQ(int(px(200, 200)), 0x7777);
    CHECK_EQ(int(px(201, 200)), 0x0401);
}

TEST(semi_transparency_modes) {
    // Background red 20, foreground red 8 (8-bit 64).
    const int expected[4] = {14, 28, 12, 22};
    for (int mode = 0; mode < 4; ++mode) {
        start();
        gpu_gp0_write(0xE1000000 | (uint32_t(mode) << 5));
        vram()[300 * 1024 + 300] = 20;
        gpu_gp0_write(0x62000040);  // semi-transparent 1x1... variable rect
        gpu_gp0_write(xy(300, 300));
        gpu_gp0_write(xy(1, 1));
        CHECK_EQ(red(px(300, 300)), expected[mode]);
    }
    // Textured: only texels with bit 15 set blend.
    start();
    gpu_gp0_write(0xE1000000 | (2u << 7) | 2u);  // 15-bit, mode 0
    vram()[128] = 0x8008;
    vram()[129] = 0x0008;
    vram()[10 * 1024 + 10] = 20;
    vram()[10 * 1024 + 11] = 20;
    sprite(10, 10, 2, 1, 0, 0, 0, 0x02000000);
    CHECK_EQ(int(px(10, 10)), 0x8000 | 14);
    CHECK_EQ(int(px(11, 10)), 8);
}

TEST(mask_check_and_set) {
    start();
    vram()[5 * 1024 + 5] = 0x8001;
    gpu_gp0_write(0xE6000003);
    gpu_gp0_write(0x600000F8);
    gpu_gp0_write(xy(5, 5));
    gpu_gp0_write(xy(2, 1));
    CHECK_EQ(int(px(5, 5)), 0x8001);
    CHECK_EQ(int(px(6, 5)), 0x8000 | 31);
}

TEST(dither_matrix_applied) {
    start();
    gpu_gp0_write(0xE1000200);  // dithering on
    gpu_gp0_write(0x30000040);
    gpu_gp0_write(xy(0, 0));
    gpu_gp0_write(0x000040);
    gpu_gp0_write(xy(32, 0));
    gpu_gp0_write(0x000040);
    gpu_gp0_write(xy(0, 32));
    CHECK_EQ(red(px(0, 0)), 7);  // 64 - 4
    CHECK_EQ(red(px(1, 0)), 8);  // 64 + 0
    CHECK_EQ(red(px(3, 0)), 8);  // 64 + 1
    CHECK_EQ(red(px(0, 1)), 8);  // 64 + 2
    CHECK_EQ(red(px(1, 1)), 7);  // 64 - 2
    // Flat triangles are not dithered.
    start();
    gpu_gp0_write(0xE1000200);
    flat_tri(0x000040, 0, 0, 8, 0, 0, 8);
    CHECK_EQ(red(px(0, 0)), 8);
}

TEST(rect_and_sprite_sizes) {
    start();
    gpu_gp0_write(0x680000F8);  // 1x1
    gpu_gp0_write(xy(0, 0));
    gpu_gp0_write(0x700000F8);  // 8x8
    gpu_gp0_write(xy(10, 0));
    gpu_gp0_write(0x780000F8);  // 16x16
    gpu_gp0_write(xy(30, 0));
    gpu_gp0_write(0x600000F8);  // 3x2 variable
    gpu_gp0_write(xy(60, 0));
    gpu_gp0_write(xy(3, 2));
    CHECK_EQ(count_nonzero(64, 32), 1 + 64 + 256 + 6);
    CHECK_EQ(int(px(17, 7)), 31);
    CHECK_EQ(int(px(18, 7)), 0);
    CHECK_EQ(int(px(45, 15)), 31);
    CHECK_EQ(int(px(62, 1)), 31);
}

TEST(texture_window_wraps) {
    start();
    gpu_gp0_write(0xE1000000 | (2u << 7) | 2u);  // 15-bit at x=128
    for (int u = 0; u < 16; ++u) vram()[128 + u] = uint16_t(u + 1);
    gpu_gp0_write(0xE2000001);  // mask x = 1 (8 texels): u wraps within 0..7
    sprite(0, 0, 12, 1, 0, 0, 0);
    CHECK_EQ(int(px(7, 0)), 8);
    CHECK_EQ(int(px(8, 0)), 1);
    CHECK_EQ(int(px(11, 0)), 4);
}

TEST(line_endpoints_inclusive) {
    start();
    gpu_gp0_write(0x400000F8);
    gpu_gp0_write(xy(2, 3));
    gpu_gp0_write(xy(9, 3));
    CHECK_EQ(count_nonzero(16, 16), 8);
    CHECK_EQ(int(px(2, 3)), 31);
    CHECK_EQ(int(px(9, 3)), 31);
    start();
    gpu_gp0_write(0x400000F8);
    gpu_gp0_write(xy(0, 0));
    gpu_gp0_write(xy(5, 5));
    CHECK_EQ(count_nonzero(16, 16), 6);
    CHECK_EQ(int(px(3, 3)), 31);
}

TEST(draw_area_clips) {
    start();
    gpu_gp0_write(0xE3000000 | (2u << 10) | 2u);
    gpu_gp0_write(0xE4000000 | (5u << 10) | 5u);
    gpu_gp0_write(0x600000F8);
    gpu_gp0_write(xy(0, 0));
    gpu_gp0_write(xy(10, 10));
    CHECK_EQ(count_nonzero(16, 16), 16);
    CHECK_EQ(int(px(2, 2)), 31);
    CHECK_EQ(int(px(5, 5)), 31);
    CHECK_EQ(int(px(6, 5)), 0);
    flat_tri(0x0000F8, 0, 8, 10, 8, 0, 14);  // fully outside the area
    CHECK_EQ(count_nonzero(16, 16), 16);
}

TEST(oversized_polygon_is_skipped) {
    start();
    flat_tri(0x0000F8, -10, 0, 1020, 0, 0, 10);  // 1030 wide
    CHECK_EQ(count_nonzero(1024, 16), 0);
    flat_tri(0x0000F8, 0, -10, 10, 0, 0, 505);   // 515 tall
    CHECK_EQ(count_nonzero(1024, 512), 0);
    flat_tri(0x0000F8, 0, 0, 1023, 0, 0, 4);     // 1023 wide is drawn
    CHECK(count_nonzero(1024, 8) > 0);
}

int main() { return run_all_tests(); }
