// VRAM on the graphics card: uploads, fills, copies and read-back must give
// exactly what the front end computed in its 1x copy, at 1x and 4x.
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
