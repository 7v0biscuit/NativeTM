// VRAM on the graphics card: uploads, fills, copies and read-back must give
// exactly what the front end computed in its 1x copy, at 1x and 4x.
#include <algorithm>
#include <functional>

#include "../testing.h"
#include <vector>

#include "hw_scenes.h"

namespace {
uint32_t xy(int x, int y) { return (uint32_t(y & 0xFFFF) << 16) | uint32_t(x & 0xFFFF); }

void upload(int x, int y, int w, int h, std::function<uint16_t(int, int)> pixel) {
    gpu_gp0_write(0xA0000000);
    gpu_gp0_write(xy(x, y));
    gpu_gp0_write(xy(w, h));
    int n = w * h;
    for (int i = 0; i < n; i += 2) {
        uint32_t lo = pixel(i % w, i / w);
        uint32_t hi = i + 1 < n ? pixel((i + 1) % w, (i + 1) / w) : 0;
        gpu_gp0_write(lo | (hi << 16));
    }
}

uint16_t pattern(int x, int y) { return uint16_t((x * 7 + y * 131) ^ (x << 9)); }

// Runs `scene` on the Vulkan backend at each scale, then wipes the 1x copy,
// reads the whole VRAM back from the card and compares with what the front
// end had computed.
void check_exact(const std::function<void()>& scene) {
    for (int scale : {1, 4}) {
        GpuBackend* b = hw_or_skip(scale);
        gpu_init(b);
        scene();
        auto want = vram_snapshot();
        for (int i = 0; i < 1024 * 512; ++i) gpu_vram()[i] = 0x2BAD;
        gpu_sync_vram(0, 0, 1024, 512);
        int bad = compare_vram(want.data(), gpu_vram(), 0);
        if (bad) std::printf("  scale %d: %d pixels differ\n", scale, bad);
        CHECK_EQ(bad, 0);
        gpu_init(nullptr);
        HW_DESTROY(b);
    }
}
}  // namespace

TEST(upload_then_read_back_exact) {
    check_exact([] {
        upload(100, 50, 64, 32, pattern);
        upload(1000, 500, 40, 20, pattern);  // wraps both edges
    });
}

TEST(fill_rect_exact) {
    check_exact([] {
        gpu_gp0_write(0x02123456);
        gpu_gp0_write(xy(32, 16));
        gpu_gp0_write(xy(100, 40));
        gpu_gp0_write(0x02FFFFFF);
        gpu_gp0_write(xy(1008, 508));  // wraps both edges
        gpu_gp0_write(xy(32, 8));
    });
}

TEST(copy_moves_pixels) {
    check_exact([] {
        upload(0, 0, 64, 64, pattern);
        gpu_gp0_write(0x80000000);
        gpu_gp0_write(xy(0, 0));
        gpu_gp0_write(xy(300, 200));
        gpu_gp0_write(xy(64, 64));
    });
}

TEST(copy_wraps_and_overlaps) {
    check_exact([] {
        upload(0, 0, 128, 64, pattern);
        upload(1000, 0, 24, 64, pattern);
        gpu_gp0_write(0x80000000);  // overlapping: shift right and down by 8
        gpu_gp0_write(xy(0, 0));
        gpu_gp0_write(xy(8, 8));
        gpu_gp0_write(xy(128, 64));
        gpu_gp0_write(0x80000000);  // source and destination both wrap
        gpu_gp0_write(xy(1000, 500));
        gpu_gp0_write(xy(1010, 0));
        gpu_gp0_write(xy(40, 30));
    });
}

TEST(read_back_only_touches_region) {
    GpuBackend* b = hw_or_skip(2);
    gpu_init(b);
    upload(0, 0, 32, 32, pattern);
    for (int i = 0; i < 1024 * 512; ++i) gpu_vram()[i] = 0x2BAD;
    gpu_sync_vram(8, 8, 4, 4);
    CHECK_EQ(int(gpu_vram()[8 * 1024 + 8]), int(pattern(8, 8)));
    CHECK_EQ(int(gpu_vram()[11 * 1024 + 11]), int(pattern(11, 11)));
    CHECK_EQ(int(gpu_vram()[7 * 1024 + 8]), 0x2BAD);
    CHECK_EQ(int(gpu_vram()[8 * 1024 + 12]), 0x2BAD);
    gpu_init(nullptr);
    HW_DESTROY(b);
}

TEST(read_scaled_odd_width) {
    // Partial reads (48 and 1000 pixels wide, a few rows) must equal the same
    // pixels taken from full-width reads: Direct3D 12 pads rows to 256 bytes.
    GpuBackend* b = hw_or_skip(4);
    gpu_init(b);
    upload(0, 0, 300, 4, pattern);
    const int W = 4096;
    std::vector<uint8_t> full(size_t(W) * 4 * 4);
    for (int row = 0; row < 4; ++row) CHECK(HW_READ_SCALED(b, 0, row, W, 1, full.data() + size_t(row) * W * 4) == 0);
    const int cases[2][4] = {{12, 1, 48, 3}, {8, 0, 1000, 4}};
    for (const auto& c : cases) {
        std::vector<uint8_t> part(size_t(c[2]) * c[3] * 4);
        CHECK(HW_READ_SCALED(b, c[0], c[1], c[2], c[3], part.data()) == 0);
        int bad = 0;
        for (int y = 0; y < c[3]; ++y)
            for (int x = 0; x < c[2] * 4; ++x)
                bad += part[(size_t(y) * c[2]) * 4 + x] != full[(size_t(c[1] + y) * W + c[0]) * 4 + x];
        CHECK_EQ(bad, 0);
    }
    gpu_init(nullptr);
    HW_DESTROY(b);
}

// Reads a scaled area in strips (one read holds at most 2 MB).
static bool read_area(GpuBackend* b, int W, int H, std::vector<uint8_t>& out) {
    for (int y = 0; y < H; y += 64) {
        const int n = H - y < 64 ? H - y : 64;
        if (HW_READ_SCALED(b, 0, y, W, n, out.data() + size_t(y) * W * 4) != 0) return false;
    }
    return true;
}

// A white triangle with a slanted edge, drawn at 2x and shown shrunk by
// `shrink`. Counts the shown pixels that are neither black nor white.
static int greys_along_an_edge(int shrink, int* white_corner) {
    GpuBackend* b = hw_or_skip(2);
    gpu_init(b);
    full_area();
    gpu_gp0_write(0x20FFFFFF);
    gpu_gp0_write(gp_xy(0, 0));
    gpu_gp0_write(gp_xy(100, 0));
    gpu_gp0_write(gp_xy(0, 61));
    HW_SET_SUPERSAMPLE(b, shrink);
    GpuShown shown = {};
    CHECK_EQ(HW_SHOW(b, 0, 0, 128 * 2, 64 * 2, &shown), 0);
    const int w = 256 / shrink, h = 128 / shrink;
    CHECK(shown.w == w && shown.h == h);
    std::vector<uint8_t> got(size_t(w) * h * 4);
    CHECK_EQ(HW_READ_SHOWN(b, got.data()), 0);
    int greys = 0;
    for (size_t i = 0; i < got.size(); i += 4) greys += got[i] > 20 && got[i] < 235;
    *white_corner = got[0];
    HW_SET_SUPERSAMPLE(b, 1);
    gpu_init(nullptr);
    HW_DESTROY(b);
    return greys;
}

TEST(a_picture_shown_as_drawn_has_hard_edges) {
    int corner = 0;
    CHECK_EQ(greys_along_an_edge(1, &corner), 0);
    CHECK(corner > 235);
}

TEST(a_supersampled_picture_averages_each_block) {
    int corner = 0;
    CHECK(greys_along_an_edge(2, &corner) > 20);
    CHECK(corner > 235);
}

TEST(a_shown_picture_is_the_one_read_back) {
    for (int true_colour : {0, 1})
        for (int scale : {1, 3}) {
            GpuBackend* b = hw_or_skip(scale, true_colour);
            gpu_init(b);
            full_area();
            for (int size : {320, 256, 320}) {  // the game changes resolution
                gpu_gp0_write(0x30FF0000);
                gpu_gp0_write(gp_xy(16, 8));
                gpu_gp0_write(0x0000FF00);
                gpu_gp0_write(gp_xy(16 + size, 8));
                gpu_gp0_write(0x000000FF);
                gpu_gp0_write(gp_xy(16, 248));
                const int w = size * scale, h = 240 * scale;
                GpuShown shown = {};
                CHECK_EQ(HW_SHOW(b, 16 * scale, 8 * scale, w, h, &shown), 0);
                CHECK(shown.image != 0 && shown.w == w && shown.h == h);
                std::vector<uint8_t> got(size_t(w) * h * 4), want(got.size());
                CHECK_EQ(HW_READ_SHOWN(b, got.data()), 0);
                CHECK_EQ(HW_READ_PICTURE(b, 16 * scale, 8 * scale, w, h, want.data()), 0);
                int worst = 0;
                for (size_t i = 0; i < got.size(); ++i)
                    if (i % 4 != 3) worst = std::max(worst, std::abs(int(got[i]) - int(want[i])));
                CHECK(worst <= 1);
                CHECK(want[0] > 200);  // blue in the top-left corner
            }
            GpuShown bad = {};
            CHECK_EQ(HW_SHOW(b, 1000 * scale, 0, 100 * scale, 10, &bad), -1);
            HW_DESTROY(b);
        }
}

TEST(drawing_and_showing_do_not_wait_for_the_card) {
    GpuBackend* b = hw_or_skip(2);
    gpu_init(b);
    full_area();
    const int before = HW_WAITS(b);
    for (int frame = 0; frame < 40; ++frame) {
        gpu_gp0_write(0x02000000u | uint32_t(frame * 6));
        gpu_gp0_write(gp_xy(0, 0));
        gpu_gp0_write(gp_xy(320, 240));
        // An upload each frame: its memory must not be used again too early.
        gpu_gp0_write(0xA0000000u);
        gpu_gp0_write(gp_xy(frame, 300));
        gpu_gp0_write(gp_xy(2, 1));
        gpu_gp0_write(0x12340000u + uint32_t(frame) * 0x10001u);
        GpuShown shown = {};
        CHECK_EQ(HW_SHOW(b, 0, 0, 640, 480, &shown), 0);
    }
    CHECK_EQ(HW_WAITS(b), before);
    gpu_sync_vram(0, 0, 1024, 512);
    CHECK_EQ(HW_WAITS(b), before + 1);
    for (int frame = 0; frame < 39; ++frame)
        CHECK_EQ(int(gpu_vram()[300 * 1024 + frame]), frame);
    HW_DESTROY(b);
}

TEST(a_saved_area_comes_back_exactly) {
    // Frame smoothing draws over the shown picture, then puts it back.
    for (int scale : {1, 4}) {
        GpuBackend* b = hw_or_skip(scale);
        gpu_init(b);
        upload(0, 0, 320, 240, pattern);
        const int W = 320 * scale, H = 240 * scale;
        std::vector<uint8_t> before(size_t(W) * H * 4), after(before.size()), drawn(before.size());
        CHECK(read_area(b, W, H, before));
        b->save_region(b->self, 0, 0, 320, 240);
        b->fill(b->self, 16, 16, 64, 64, 0x7C00);  // something over it, on the card only
        CHECK(read_area(b, W, H, drawn));
        CHECK(drawn != before);
        b->restore_region(b->self, 0, 0, 320, 240);
        CHECK(read_area(b, W, H, after));
        CHECK(after == before);
        gpu_init(nullptr);
        HW_DESTROY(b);
    }
}

int main() { return run_all_tests(); }
