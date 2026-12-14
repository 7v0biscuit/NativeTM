// Helpers for the Vulkan backend tests: skipping without a device, and
// comparing VRAM images.
#pragma once
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "backend.h"
#include "gpu.h"
#include "vk_renderer.h"

// CTest treats this exit code as "skipped".
constexpr int kSkip = 77;

// Creates the backend or, when no device exists, exits as skipped (or fails
// when NATIVETM_REQUIRE_VULKAN=1, which CI sets where a driver is installed).
inline GpuBackend* vk_or_skip(int scale, int true_colour = 0) {
    GpuBackend* b = vk_renderer_create(gpu_vram(), scale, true_colour);
    if (b) return b;
    const char* req = std::getenv("NATIVETM_REQUIRE_VULKAN");
    if (req && req[0] == '1') {
        std::fprintf(stderr, "Vulkan required but no device was created\n");
        std::exit(1);
    }
    std::printf("SKIP: no Vulkan device\n");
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
