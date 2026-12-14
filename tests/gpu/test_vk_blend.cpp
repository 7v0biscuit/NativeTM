// Semi-transparency, the mask bit and true colour on Vulkan.
#include <set>

#include "../testing.h"
#include "vk_scenes.h"

namespace {
// 5-bit colour as an 8-bit command colour (exact: no rounding on the way in).
uint32_t c5(int r, int g, int b) { return uint32_t(r << 3) | (uint32_t(g << 3) << 8) | (uint32_t(b << 3) << 16); }

void rect(uint32_t cmd_colour, int x, int y, int w, int h) {
    gpu_gp0_write(cmd_colour);
    gpu_gp0_write(gp_xy(x, y));
    gpu_gp0_write(gp_xy(w, h));
}

// A 64x64 15-bit texture in page 12 (x=768): stripes with and without bit 15.
void load_semi_texture() {
    gp_upload(768, 0, 64, 64, [](int x, int y) -> uint16_t {
        uint16_t colour = uint16_t(((x / 4) & 31) | (((y / 4) & 31) << 5) | (8 << 10));
        return (x / 8) & 1 ? uint16_t(colour | 0x8000) : colour;
    });
}
}  // namespace

TEST(semi_modes_match) {
    check_matches_soft([] {
        full_area();
        // Backgrounds and foregrounds chosen so every 5-bit result is exact:
        // even sums for mode 0, foregrounds divisible by 4 for mode 3.
        for (int mode = 0; mode < 4; ++mode) {
            int x = mode * 80;
            rect(0x60000000 | c5(20, 10, 6), x, 0, 64, 64);
            gpu_gp0_write(0xE1000000 | uint32_t(mode << 5));
            rect(0x62000000 | c5(8, 16, 4), x + 16, 16, 64, 32);      // semi rect over it
            gpu_gp0_write(0x22000000 | c5(12, 4, 0));                 // semi triangle
            gpu_gp0_write(gp_xy(x, 40));
            gpu_gp0_write(gp_xy(x + 60, 50));
            gpu_gp0_write(gp_xy(x + 10, 63));
        }
    });
}

TEST(textured_semi_only_blends_bit15_texels) {
    check_matches_soft([] {
        full_area();
        load_semi_texture();
        rect(0x60000000 | c5(4, 20, 30), 0, 0, 200, 100);
        for (int mode = 0; mode < 4; ++mode) {
            gpu_gp0_write(0xE1000000 | 12u | (2u << 7) | uint32_t(mode << 5));
            gpu_gp0_write(0x67808080);  // raw semi-transparent sprite
            gpu_gp0_write(gp_xy(mode * 48, 10));
            gpu_gp0_write(0);
            gpu_gp0_write(gp_xy(40, 40));
        }
        // Textured semi quad (modulated) through the polygon path.
        gpu_gp0_write(0x2E808080);
        const int xy[8] = {10, 60, 90, 60, 10, 99, 90, 99};
        const int uv[8] = {0, 0, 63, 0, 0, 39, 63, 39};
        uint32_t attr[4] = {0, (12u | (2u << 7) | (1u << 5)) << 16, 0, 0};
        for (int i = 0; i < 4; ++i) {
            gpu_gp0_write(gp_xy(xy[2 * i], xy[2 * i + 1]));
            gpu_gp0_write(attr[i] | (uint32_t(uv[2 * i + 1]) << 8) | uint32_t(uv[2 * i]));
        }
    });
}

TEST(mask_set_and_check_match) {
    check_matches_soft([] {
        full_area();
        load_semi_texture();
        gpu_gp0_write(0xE6000001);  // set mask
        rect(0x60000000 | c5(31, 0, 0), 0, 0, 40, 40);
        gpu_gp0_write(0xE6000000);
        rect(0x60000000 | c5(0, 31, 0), 50, 0, 40, 40);
        // Texels with bit 15 set the mask too.
        gpu_gp0_write(0xE1000000 | 12u | (2u << 7));
        gpu_gp0_write(0x65808080);
        gpu_gp0_write(gp_xy(100, 0));
        gpu_gp0_write(0);
        gpu_gp0_write(gp_xy(64, 40));
        // Check mask: these may only land where the mask bit is clear.
        gpu_gp0_write(0xE6000002);
        rect(0x60000000 | c5(0, 0, 31), 20, 20, 160, 40);
        gpu_gp0_write(0x20000000 | c5(31, 31, 0));
        gpu_gp0_write(gp_xy(0, 10));
        gpu_gp0_write(gp_xy(180, 15));
        gpu_gp0_write(gp_xy(30, 70));
        gpu_gp0_write(0xE1000000 | (1u << 5));
        rect(0x62000000 | c5(8, 8, 8), 0, 30, 200, 20);  // semi, mask checked
        // Both at once: set and check.
        gpu_gp0_write(0xE6000003);
        rect(0x60000000 | c5(16, 16, 16), 10, 45, 30, 30);
        rect(0x60000000 | c5(31, 31, 31), 20, 50, 30, 30);
    });
}

TEST(true_colour_skips_quantising) {
    // A gouraud ramp at 4x with true colour: the scaled image holds more than
    // 32 levels per channel, which only shows before read-back, so look at the
    // first row through the backend's high-resolution read.
    GpuBackend* b = vk_or_skip(4, 1);
    gpu_init(b);
    full_area();
    gpu_gp0_write(0x38000000);  // shaded quad: black on the left, red on the right
    gpu_gp0_write(gp_xy(0, 0));
    gpu_gp0_write(0x000000FF);
    gpu_gp0_write(gp_xy(256, 0));
    gpu_gp0_write(0x00000000);
    gpu_gp0_write(gp_xy(0, 4));
    gpu_gp0_write(0x000000FF);
    gpu_gp0_write(gp_xy(256, 4));
    std::vector<uint8_t> row(256 * 4 * 4);
    CHECK(vk_renderer_read_scaled(b, 0, 1, 256 * 4, 1, row.data()) == 0);
    std::set<int> levels;
    for (int i = 0; i < 256 * 4; ++i) levels.insert(row[i * 4]);
    std::printf("  %zu distinct red levels\n", levels.size());
    CHECK(levels.size() > 32);
    gpu_init(nullptr);
    vk_renderer_destroy(b);
}

TEST(true_colour_white_texels_stay_white) {
    // A white texel at normal brightness (0x80) shows as full white on the
    // console (31 -> 255); true colour must not lose that last 3%.
    GpuBackend* b = vk_or_skip(4, 1);
    gpu_init(b);
    full_area();
    gp_upload(768, 0, 4, 4, [](int, int) -> uint16_t { return 0x7FFF; });
    gpu_gp0_write(0xE1000000 | 12u | (2u << 7));
    gpu_gp0_write(0x64808080);  // modulated sprite
    gpu_gp0_write(gp_xy(0, 0));
    gpu_gp0_write(0);
    gpu_gp0_write(gp_xy(4, 4));
    gpu_gp0_write(0x65808080);  // raw sprite
    gpu_gp0_write(gp_xy(8, 0));
    gpu_gp0_write(0);
    gpu_gp0_write(gp_xy(4, 4));
    std::vector<uint8_t> px(48 * 4);
    CHECK(vk_renderer_read_scaled(b, 0, 4, 48, 1, px.data()) == 0);
    std::printf("  modulated %d, raw %d\n", px[4 * 4], px[36 * 4]);
    CHECK(px[4 * 4] == 255);
    CHECK(px[36 * 4] == 255);
    gpu_init(nullptr);
    vk_renderer_destroy(b);
}

int main() { return run_all_tests(); }
