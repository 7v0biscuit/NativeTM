// Helpers for the hardware backend tests, shared by Vulkan and Direct3D 12:
// the build compiles each test_hw_*.cpp once per backend with
// NATIVETM_TEST_VULKAN or NATIVETM_TEST_D3D12 defined.
#pragma once
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <vector>

#include "../testing.h"
#include "backend.h"
#include "gpu.h"
#if defined(NATIVETM_TEST_VULKAN)
#include "vk_renderer.h"
#define HW_CREATE(vram, scale, tc) vk_renderer_create(vram, scale, tc)
#define HW_DESTROY(b) vk_renderer_destroy(b)
#define HW_READ_SCALED(b, x, y, w, h, out) vk_renderer_read_scaled(b, x, y, w, h, out)
#define HW_READ_PICTURE(b, x, y, w, h, out) vk_renderer_read_picture(b, x, y, w, h, out)
#define HW_SHOW(b, x, y, w, h, out) vk_renderer_show(b, x, y, w, h, out)
#define HW_SET_SUPERSAMPLE(b, n) vk_renderer_set_supersample(b, n)
#define HW_READ_SHOWN(b, out) vk_renderer_read_shown(b, out)
#define HW_WAITS(b) vk_renderer_waits(b)
#define HW_REQUIRE_ENV "NATIVETM_REQUIRE_VULKAN"
#define HW_NAME "Vulkan"
#elif defined(NATIVETM_TEST_D3D12)
#include "dx_renderer.h"
#define HW_CREATE(vram, scale, tc) dx_renderer_create(vram, scale, tc)
#define HW_DESTROY(b) dx_renderer_destroy(b)
#define HW_READ_SCALED(b, x, y, w, h, out) dx_renderer_read_scaled(b, x, y, w, h, out)
#define HW_READ_PICTURE(b, x, y, w, h, out) dx_renderer_read_picture(b, x, y, w, h, out)
#define HW_SHOW(b, x, y, w, h, out) dx_renderer_show(b, x, y, w, h, out)
#define HW_SET_SUPERSAMPLE(b, n) dx_renderer_set_supersample(b, n)
#define HW_READ_SHOWN(b, out) dx_renderer_read_shown(b, out)
#define HW_WAITS(b) dx_renderer_waits(b)
#define HW_REQUIRE_ENV "NATIVETM_REQUIRE_D3D12"
#define HW_NAME "Direct3D 12"
#else
#error "define NATIVETM_TEST_VULKAN or NATIVETM_TEST_D3D12"
#endif

// CTest treats this exit code as "skipped".
constexpr int kSkip = 77;

// Creates the backend or, when no device exists, exits as skipped (or fails
// when NATIVETM_REQUIRE_VULKAN / NATIVETM_REQUIRE_D3D12 is 1, which CI sets
// where a driver is installed).
inline GpuBackend* hw_or_skip(int scale, int true_colour = 0) {
    GpuBackend* b = HW_CREATE(gpu_vram(), scale, true_colour);
    if (b) return b;
    const char* req = std::getenv(HW_REQUIRE_ENV);
    if (req && req[0] == '1') {
        std::fprintf(stderr, HW_NAME " required but no device was created\n");
        std::exit(1);
    }
    std::printf("SKIP: no " HW_NAME " device\n");
    std::exit(kSkip);
}

// Counts pixels whose 5-bit channels differ by more than `tolerance`, or whose
// mask bit differs.
inline int compare_vram(const uint16_t* want, const uint16_t* got, int tolerance) {
    int bad = 0;
    for (int i = 0; i < 1024 * 512; ++i) {
        uint16_t a = want[i], b = got[i];
        bool differs = ((a ^ b) & 0x8000) != 0;
        for (int s = 0; s < 15 && !differs; s += 5) {
            int d = int((a >> s) & 31) - int((b >> s) & 31);
            differs = d < -tolerance || d > tolerance;
        }
        if (!differs) continue;
        if (bad < 3) std::printf("  (%d,%d): want %04X got %04X\n", i % 1024, i / 1024, a, b);
        ++bad;
    }
    return bad;
}

inline std::vector<uint16_t> vram_snapshot() {
    return std::vector<uint16_t>(gpu_vram(), gpu_vram() + 1024 * 512);
}

inline uint32_t gp_xy(int x, int y) { return (uint32_t(y & 0xFFFF) << 16) | uint32_t(x & 0xFFFF); }

// Full draw area and no offset.
inline void full_area() {
    gpu_gp0_write(0xE3000000);
    gpu_gp0_write(0xE4000000 | (511u << 10) | 1023u);
    gpu_gp0_write(0xE5000000);
}

// Draws `scene` with the software renderer and with Vulkan at each scale, and
// checks the plan's rule: every pixel within 1 step per 5-bit channel, and at
// most 0.5% of the drawn pixels different at all.
inline void check_matches_soft(const std::function<void()>& scene, std::initializer_list<int> scales = {1, 4},
                               int true_colour = 0) {
    gpu_init(soft_renderer_create(gpu_vram()));
    scene();
    auto want = vram_snapshot();
    int drawn = 0;
    for (uint16_t p : want) drawn += p != 0;
    for (int scale : scales) {
        GpuBackend* b = hw_or_skip(scale, true_colour);
        gpu_init(b);
        scene();
        for (int i = 0; i < 1024 * 512; ++i) gpu_vram()[i] = 0x2BAD;
        gpu_sync_vram(0, 0, 1024, 512);
        int far = compare_vram(want.data(), gpu_vram(), 1);
        int any = compare_vram(want.data(), gpu_vram(), 0);
        int allowed = drawn / 200;
        if (far || any > allowed)
            std::printf("  scale %d: %d of %d drawn pixels differ (%d by more than 1 step)\n", scale, any, drawn, far);
        if (far != 0 || any > allowed)
            testing::fail(__FILE__, __LINE__, "scene does not match the software renderer at " + std::to_string(scale) + "x");
        gpu_init(nullptr);
        HW_DESTROY(b);
    }
}

// CPU -> VRAM upload of w x h pixels from pixel(x, y).
inline void gp_upload(int x, int y, int w, int h, const std::function<uint16_t(int, int)>& pixel) {
    gpu_gp0_write(0xA0000000);
    gpu_gp0_write(gp_xy(x, y));
    gpu_gp0_write(gp_xy(w, h));
    int n = w * h;
    for (int i = 0; i < n; i += 2) {
        uint32_t lo = pixel(i % w, i / w);
        uint32_t hi = i + 1 < n ? pixel((i + 1) % w, (i + 1) / w) : 0;
        gpu_gp0_write(lo | (hi << 16));
    }
}
