#include "../testing.h"
#include "gpu.h"

TEST(reset_status_reports_ready_and_display_off) {
    gpu_init(nullptr);
    gpu_reset();
    CHECK_EQ(gpu_status(), 0x14802000u);
    CHECK(!gpu_display().enabled);
}

TEST(display_mode_sets_resolution) {
    gpu_init(nullptr);
    gpu_gp1_write(0x08000001);  // 320 wide, 240 lines
    GpuDisplay d = gpu_display();
    CHECK_EQ(d.width, 320);
    CHECK_EQ(d.height, 240);
    CHECK_EQ(d.depth24, 0);
    gpu_gp1_write(0x08000027);  // 640, vres 480 + interlace, 15-bit
    d = gpu_display();
    CHECK_EQ(d.width, 640);
    CHECK_EQ(d.height, 480);
    gpu_gp1_write(0x08000050);  // hres2 = 368, 24-bit colour
    d = gpu_display();
    CHECK_EQ(d.width, 368);
    CHECK_EQ(d.depth24, 1);
    CHECK((gpu_status() & (1u << 21)) != 0);
}

TEST(display_start_and_enable) {
    gpu_init(nullptr);
    gpu_gp1_write(0x05000000 | (256u << 10) | 320u);
    gpu_gp1_write(0x03000000);  // display on
    GpuDisplay d = gpu_display();
    CHECK_EQ(d.x, 320);
    CHECK_EQ(d.y, 256);
    CHECK(d.enabled);
    CHECK((gpu_status() & (1u << 23)) == 0);
    gpu_gp1_write(0x03000001);  // off
    CHECK(!gpu_display().enabled);
}

TEST(draw_mode_shows_in_status) {
    gpu_init(nullptr);
    gpu_gp0_write(0xE1000000 | 0x0A3F | (1u << 11));  // texpage bits + texture disable
    uint32_t s = gpu_status();
    CHECK_EQ(s & 0x7FF, 0x23Fu);  // bits 0-10 (bit 11 of E1 goes to status bit 15)
    CHECK((s & (1u << 15)) != 0);
}

TEST(vram_is_1024_by_512) {
    gpu_init(nullptr);
    uint16_t* v = gpu_vram();
    v[511 * 1024 + 1023] = 0x7FFF;
    CHECK_EQ(int(gpu_vram()[511 * 1024 + 1023]), 0x7FFF);
}

int main() { return run_all_tests(); }
