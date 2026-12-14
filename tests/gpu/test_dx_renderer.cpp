#include <cstring>

#include "../testing.h"
#include "hw_scenes.h"

TEST(device_created_or_skipped) {
    GpuBackend* b = hw_or_skip(1);
    const char* name = dx_renderer_device_name(b);
    CHECK(name != nullptr && std::strlen(name) > 0);
    std::printf("device: %s\n", name);
    dx_renderer_destroy(b);
}

TEST(scale_out_of_range_rejected) {
    CHECK(dx_renderer_create(gpu_vram(), 0, 0) == nullptr);
    CHECK(dx_renderer_create(gpu_vram(), 9, 0) == nullptr);
}

TEST(huge_scale_fails_cleanly) {
    // 8x is an 8192x4096 image: either it is created or creation reports
    // failure; it must not crash.
    GpuBackend* b = dx_renderer_create(gpu_vram(), 8, 1);
    if (b) dx_renderer_destroy(b);
    CHECK(true);
}

int main() {
    GpuBackend* probe = hw_or_skip(1);
    dx_renderer_destroy(probe);
    return run_all_tests();
}
