#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "../testing.h"
#include "frame.h"
#include "gpu.h"

namespace {
std::vector<uint8_t> read_file(const std::string& path) {
    std::vector<uint8_t> out;
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return out;
    int c;
    while ((c = std::fgetc(f)) != EOF) out.push_back(uint8_t(c));
    std::fclose(f);
    return out;
}
uint32_t le32(const std::vector<uint8_t>& b, size_t o) {
    return b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (uint32_t(b[o + 3]) << 24);
}
std::vector<uint8_t> frame(int& w, int& h) {
    std::vector<uint8_t> rgb(GPU_FRAME_MAX_BYTES);
    CHECK_EQ(gpu_frame_rgb(rgb.data(), &w, &h), 0);
    return rgb;
}
}  // namespace

TEST(frame_rgb_converts_15bit) {
    gpu_init(nullptr);
    gpu_gp1_write(0x08000001);             // 320x240, 15-bit
    gpu_gp1_write(0x05000000 | 10);        // display starts at x = 10
    gpu_gp1_write(0x03000000);             // display on
    gpu_vram()[10] = 0x001F;
    gpu_vram()[11] = 0x7C00;
    gpu_vram()[12] = 0x0210;
    gpu_vram()[1024 + 10] = 0x03E0;
    int w = 0, h = 0;
    auto rgb = frame(w, h);
    CHECK_EQ(w, 320);
    CHECK_EQ(h, 240);
    CHECK_EQ(int(rgb[0]), 255); CHECK_EQ(int(rgb[1]), 0); CHECK_EQ(int(rgb[2]), 0);
    CHECK_EQ(int(rgb[3]), 0); CHECK_EQ(int(rgb[5]), 255);
    CHECK_EQ(int(rgb[7]), 132);
    CHECK_EQ(int(rgb[320 * 3 + 1]), 255);   // second row, green
}

TEST(frame_rgb_24bit_mode) {
    gpu_init(nullptr);
    gpu_gp1_write(0x08000011);  // 320 wide, 24-bit
    gpu_gp1_write(0x03000000);
    // Bytes R0 G0 B0 R1 G1 B1 = 10 20 30 40 50 60
    gpu_vram()[0] = 0x140A;
    gpu_vram()[1] = 0x281E;
    gpu_vram()[2] = 0x3C32;
    int w = 0, h = 0;
    auto rgb = frame(w, h);
    CHECK_EQ(w, 320);
    const int want[6] = {10, 20, 30, 40, 50, 60};
    for (int i = 0; i < 6; ++i) CHECK_EQ(int(rgb[i]), want[i]);
}

TEST(disabled_display_is_black) {
    gpu_init(nullptr);
    gpu_gp1_write(0x08000001);
    gpu_vram()[0] = 0x7FFF;
    int w = 0, h = 0;
    auto rgb = frame(w, h);
    CHECK_EQ(int(rgb[0]), 0);
}

TEST(bmp_header_and_size) {
    const uint8_t rgb[3 * 2 * 3] = {
        255, 0, 0,  0, 255, 0,  0, 0, 255,   // top row
        1, 2, 3,    4, 5, 6,    7, 8, 9,     // bottom row
    };
    std::string path = "test_frame_out.bmp";
    CHECK_EQ(bmp_write(path.c_str(), rgb, 3, 2), 0);
    auto b = read_file(path);
    CHECK_EQ(b.size(), size_t(54 + 12 * 2));
    if (b.size() != 54 + 12 * 2) return;
    CHECK(b[0] == 'B' && b[1] == 'M');
    CHECK_EQ(le32(b, 2), 78u);
    CHECK_EQ(le32(b, 10), 54u);
    CHECK_EQ(le32(b, 18), 3u);
    CHECK_EQ(le32(b, 22), 2u);
    CHECK_EQ(int(b[28]), 24);
    // Bottom row first, BGR.
    CHECK_EQ(int(b[54]), 3); CHECK_EQ(int(b[55]), 2); CHECK_EQ(int(b[56]), 1);
    CHECK_EQ(int(b[54 + 12]), 0); CHECK_EQ(int(b[54 + 12 + 2]), 255);
    std::remove(path.c_str());
}

TEST(headless_creates_dump_folder) {
    std::string dir = "test_frame_dirs/a/b";
    CHECK_EQ(make_dirs(dir.c_str()), 0);
    CHECK_EQ(make_dirs(dir.c_str()), 0);  // already there is fine
    uint8_t px[3] = {0, 0, 0};
    CHECK_EQ(bmp_write((dir + "/x.bmp").c_str(), px, 1, 1), 0);
    std::remove((dir + "/x.bmp").c_str());
    CHECK(make_dirs("") != 0);
}

// A full path, as tools pass (on Windows it starts with a drive, C:\...).
TEST(creates_folders_from_a_full_path) {
    namespace fs = std::filesystem;
    fs::path dir = fs::temp_directory_path() / "nativetm_make_dirs" / "a" / "b";
    fs::remove_all(fs::temp_directory_path() / "nativetm_make_dirs");
    CHECK_EQ(make_dirs(dir.string().c_str()), 0);
    CHECK(fs::is_directory(dir));
    CHECK_EQ(make_dirs(dir.string().c_str()), 0);
    fs::remove_all(fs::temp_directory_path() / "nativetm_make_dirs");
}

int main() { return run_all_tests(); }
