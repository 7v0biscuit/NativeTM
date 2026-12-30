// Textured drawing on Vulkan must match the software renderer, including a
// texture drawn into and sampled within the same frame.
#include "../testing.h"
#include <vector>

#include "hw_scenes.h"

namespace {
// Texture pages: 4-bit at x=512 (page 8), 8-bit at x=640 (page 10), 15-bit at
// x=768 (page 12), all in the top half. CLUTs at y=480.
const uint32_t kPage4 = 8, kPage8 = 10, kPage15 = 12;
const uint16_t kClut4 = uint16_t((480 << 6) | (0 / 16)), kClut8 = uint16_t((481 << 6) | (0 / 16));

uint16_t colour(int i) { return uint16_t(((i * 5) & 31) | (((i * 11) & 31) << 5) | (((i * 3 + 7) & 31) << 10)); }

void load_textures() {
    // CLUT entries: index 0 transparent (0x0000), a few with the mask bit.
    gp_upload(0, 480, 16, 1, [](int x, int) { return x == 0 ? uint16_t(0) : uint16_t(colour(x) | (x == 5 ? 0x8000 : 0)); });
    gp_upload(0, 481, 256, 1, [](int x, int) { return x == 0 ? uint16_t(0) : colour(x + 3); });
    // 4-bit texels: 4 per word; 8-bit: 2 per word; 15-bit direct.
    gp_upload(512, 0, 64, 256, [](int x, int y) {
        uint16_t w = 0;
        for (int k = 0; k < 4; ++k) w |= uint16_t(((x * 4 + k + y) % 16) << (4 * k));
        return w;
    });
    gp_upload(640, 0, 128, 256, [](int x, int y) { return uint16_t(((x * 2 + y) & 255) | (((x * 2 + 1 + y * 3) & 255) << 8)); });
    gp_upload(768, 0, 256, 256, [](int x, int y) { return uint16_t(((x + y) % 7 == 0) ? 0 : colour(x ^ y)); });
}

uint32_t texpage(uint32_t page, uint32_t depth) { return page | (depth << 7); }

void sprite(uint32_t cmd, int x, int y, int w, int h, int u, int v, uint16_t clut) {
    gpu_gp0_write(cmd);
    gpu_gp0_write(gp_xy(x, y));
    gpu_gp0_write((uint32_t(clut) << 16) | (uint32_t(v) << 8) | uint32_t(u));
    gpu_gp0_write(gp_xy(w, h));
}

// Textured quad (0x2C modulated, 0x2D raw) with page and CLUT.
void tex_quad(uint32_t cmd, const int* xy, const int* uv, uint16_t clut, uint32_t page) {
    gpu_gp0_write(cmd);
    for (int i = 0; i < 4; ++i) {
        gpu_gp0_write(gp_xy(xy[2 * i], xy[2 * i + 1]));
        uint32_t attr = i == 0 ? uint32_t(clut) << 16 : i == 1 ? page << 16 : 0;
        gpu_gp0_write(attr | (uint32_t(uv[2 * i + 1]) << 8) | uint32_t(uv[2 * i]));
    }
}
}  // namespace

// A two-texel 15-bit texture, dark then white, stretched over 64 pixels at 4x.
// Counts the scaled pixels along a middle row that are neither dark nor white.
int greys_across_a_stretched_texture(int smooth) {
    GpuBackend* b = hw_or_skip(4);
    gpu_init(b);
    gpu_set_smooth_textures(smooth);
    full_area();
    gp_upload(768, 0, 4, 1, [](int x, int) { return x == 0 ? uint16_t(0x0421) : uint16_t(0x7FFF); });
    const int xy[8] = {0, 0, 64, 0, 0, 8, 64, 8};
    const int uv[8] = {0, 0, 2, 0, 0, 1, 2, 1};
    tex_quad(0x2D808080, xy, uv, 0, texpage(kPage15, 2));
    std::vector<uint8_t> px(64 * 4 * 4);
    CHECK_EQ(HW_READ_SCALED(b, 0, 4 * 4, 64 * 4, 1, px.data()), 0);  // native row 4, in scaled pixels
    int greys = 0, dark = 0, white = 0;
    for (int x = 16 * 4; x < 48 * 4; ++x) {
        const int r = px[size_t(x) * 4];
        greys += r > 40 && r < 215;
        dark += r <= 40;
        white += r >= 215;
    }
    CHECK(dark > 0 && white > 0);  // the texture was drawn
    gpu_set_smooth_textures(0);
    gpu_init(nullptr);
    HW_DESTROY(b);
    return greys;
}

TEST(sharp_textures_show_only_their_own_texels) {
    CHECK_EQ(greys_across_a_stretched_texture(0), 0);
}

TEST(smooth_textures_blend_neighbouring_texels) {
    CHECK(greys_across_a_stretched_texture(1) > 32);
}

TEST(textures_4_8_15_bit_match) {
    check_matches_soft([] {
        full_area();
        load_textures();
        gpu_gp0_write(0xE1000000 | texpage(kPage4, 0));
        sprite(0x65808080, 0, 0, 64, 64, 0, 0, kClut4);
        gpu_gp0_write(0xE1000000 | texpage(kPage8, 1));
        sprite(0x65808080, 70, 0, 64, 64, 10, 20, kClut8);
        gpu_gp0_write(0xE1000000 | texpage(kPage15, 2));
        sprite(0x65808080, 140, 0, 64, 64, 30, 5, 0);
        const int xy[8] = {0, 100, 120, 90, 10, 220, 140, 230};
        const int uv[8] = {0, 0, 63, 0, 0, 63, 63, 63};
        tex_quad(0x2D808080, xy, uv, kClut4, texpage(kPage4, 0));
        const int xy2[8] = {160, 100, 300, 110, 150, 230, 290, 240};
        tex_quad(0x2D808080, xy2, uv, kClut8, texpage(kPage8, 1));
        const int xy3[8] = {320, 100, 460, 95, 330, 235, 470, 225};
        const int uv3[8] = {20, 10, 200, 0, 0, 250, 255, 255};
        tex_quad(0x2D808080, xy3, uv3, 0, texpage(kPage15, 2));
    });
}

TEST(textures_in_perspective_match) {
    const auto draw = [] {
        load_textures();
        GpuDrawState s{};
        s.clip_x1 = 511;
        s.clip_y1 = 255;
        const uint32_t pages[3] = {texpage(kPage4, 0), texpage(kPage8, 1), texpage(kPage15, 2)};
        for (int k = 0; k < 3; ++k) {
            s.texpage = uint16_t(pages[k]);
            s.clut = k == 0 ? kClut4 : kClut8;
            s.flags = GPU_TEXTURED | GPU_RAW | GPU_PERSPECTIVE;
            GpuVertex v[3]{};
            const int x = 10 + k * 160;
            v[0].x = x * 16, v[0].y = 10 * 16, v[0].depth = 150.0f;
            v[1].x = (x + 140) * 16, v[1].y = 40 * 16, v[1].depth = 1700.0f, v[1].u = 250, v[1].v = 7;
            v[2].x = (x + 20) * 16, v[2].y = 230 * 16, v[2].depth = 90.0f, v[2].u = 3, v[2].v = 240;
            gpu_backend()->triangle(gpu_backend()->self, &s, v);
        }
        gpu_sync_vram(0, 0, 1024, 512);
    };
    gpu_init(soft_renderer_create(gpu_vram()));
    draw();
    const std::vector<uint16_t> want = vram_snapshot();
    GpuBackend* b = hw_or_skip(1);
    gpu_init(b);
    draw();
    // Single against double precision: a texel's edge may fall the other way.
    CHECK(compare_vram(want.data(), gpu_vram(), 0) < 60);
    HW_DESTROY(b);
}

TEST(texture_window_matches) {
    check_matches_soft([] {
        full_area();
        load_textures();
        gpu_gp0_write(0xE1000000 | texpage(kPage15, 2));
        gpu_gp0_write(0xE2000000 | (2u << 10) | 3u);  // 24-texel window, offset 16
        sprite(0x65808080, 0, 0, 100, 40, 0, 0, 0);
        gpu_gp0_write(0xE2000000 | (1u << 15) | (3u << 5) | 1u);
        sprite(0x65808080, 0, 50, 100, 40, 5, 0, 0);
    });
}

TEST(modulated_and_raw_match) {
    check_matches_soft([] {
        full_area();
        load_textures();
        gpu_gp0_write(0xE1000000 | texpage(kPage15, 2));
        sprite(0x64FF4020, 0, 0, 64, 64, 0, 0, 0);     // modulated sprite
        sprite(0x65FF4020, 70, 0, 64, 64, 0, 0, 0);    // raw sprite
        const int xy[8] = {0, 80, 100, 80, 0, 180, 100, 180};
        const int uv[8] = {0, 0, 99, 0, 0, 99, 99, 99};
        tex_quad(0x2C30C0FF, xy, uv, 0, texpage(kPage15, 2) | 0x200);  // modulated, dithered
        gpu_gp0_write(0x3C808080);  // shaded textured triangle-pair (quad)
        const uint32_t cols[4] = {0x808080, 0xFF0000, 0x00FF00, 0x0000FF};
        const int xy2[8] = {120, 80, 250, 90, 110, 200, 260, 210};
        for (int i = 0; i < 4; ++i) {
            if (i) gpu_gp0_write(cols[i]);
            gpu_gp0_write(gp_xy(xy2[2 * i], xy2[2 * i + 1]));
            uint32_t attr = i == 1 ? texpage(kPage8, 1) << 16 : i == 0 ? uint32_t(kClut8) << 16 : 0;
            gpu_gp0_write(attr | (uint32_t(uv[2 * i + 1]) << 8) | uint32_t(uv[2 * i]));
        }
    });
}

TEST(transparent_texels_skipped) {
    check_matches_soft([] {
        full_area();
        load_textures();
        gpu_gp0_write(0x6000F8F8);  // background
        gpu_gp0_write(gp_xy(0, 0));
        gpu_gp0_write(gp_xy(200, 100));
        gpu_gp0_write(0xE1000000 | texpage(kPage4, 0));
        sprite(0x65808080, 10, 10, 64, 64, 0, 0, kClut4);
        gpu_gp0_write(0xE1000000 | texpage(kPage15, 2));
        sprite(0x65808080, 100, 10, 64, 64, 0, 0, 0);
    });
}

TEST(render_to_texture_reads_back_exact) {
    // Draw a pattern into page 4 (x=256..319) with primitives, then use it as a
    // 15-bit texture in the same frame. At every scale the read-back must be
    // exact.
    for (int scale : {1, 4}) {
        auto scene = [] {
            full_area();
            for (int i = 0; i < 8; ++i) {
                gpu_gp0_write(0x60000000 | uint32_t((i * 37) & 0xFF) | (uint32_t((i * 91) & 0xFF) << 8) |
                              (uint32_t((255 - i * 30) & 0xFF) << 16));
                gpu_gp0_write(gp_xy(256 + i * 8, 0));
                gpu_gp0_write(gp_xy(8, 64));
            }
            gpu_gp0_write(0xE1000000 | texpage(4, 2));
            sprite(0x65808080, 0, 300, 64, 64, 0, 0, 0);
        };
        gpu_init(soft_renderer_create(gpu_vram()));
        scene();
        auto want = vram_snapshot();
        GpuBackend* b = hw_or_skip(scale);
        gpu_init(b);
        scene();
        for (int i = 0; i < 1024 * 512; ++i) gpu_vram()[i] = 0x2BAD;
        gpu_sync_vram(0, 0, 1024, 512);
        int bad = compare_vram(want.data(), gpu_vram(), 0);
        if (bad) std::printf("  scale %d: %d pixels differ\n", scale, bad);
        CHECK_EQ(bad, 0);
        gpu_init(nullptr);
        HW_DESTROY(b);
    }
}

int main() { return run_all_tests(); }
