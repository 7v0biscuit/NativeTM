#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#include "../testing.h"
#include "gpu.h"
#include "texdump.h"
#include "texkey.h"

namespace fs = std::filesystem;

namespace {
const uint16_t kPage4 = 1;                    // x 64, y 0, 4-bit
const uint16_t kClut = (0 & 63) | (480u << 6);  // palette at (0, 480)

void setup() {
    gpu_reset();
    texdump_set_dir(nullptr);
    std::vector<uint16_t> page(64 * 256, 0);
    page[0] = 0x0021;  // texel 0 uses entry 1, texel 1 entry 2
    gpu_put(64, 0, 64, 256, page.data());
    uint16_t pal[16] = {0x0000, 0x001F, 0x7FFF};
    gpu_put(0, 480, 16, 1, pal);
}

fs::path fresh_dir(const char* name) {
    fs::path d = fs::temp_directory_path() / ("nativetm_texdump_" + std::string(name));
    fs::remove_all(d);
    return d;
}
}  // namespace

TEST(decode_reads_4_bit_texels_through_the_palette) {
    setup();
    std::vector<uint8_t> rgba(256 * 256 * 4);
    texdump_decode(kPage4, kClut, rgba.data());
    // Texel 0: entry 1, red at full.
    CHECK_EQ(rgba[0], 255); CHECK_EQ(rgba[1], 0); CHECK_EQ(rgba[2], 0); CHECK_EQ(rgba[3], 255);
    // Texel 1: entry 2, white.
    CHECK_EQ(rgba[4], 255); CHECK_EQ(rgba[5], 255); CHECK_EQ(rgba[6], 255); CHECK_EQ(rgba[7], 255);
    // Texel 2: entry 0, transparent.
    CHECK_EQ(rgba[11], 0);
}

TEST(a_texture_is_dumped_once_under_its_name) {
    setup();
    fs::path d = fresh_dir("once");
    texdump_set_dir(d.string().c_str());
    const int before = texdump_count();
    texdump_draw(kPage4, kClut);
    texdump_draw(kPage4, kClut);
    CHECK_EQ(texdump_count() - before, 1);
    TexKey k{};
    texkey_of(kPage4, kClut, &k);
    char name[40];
    texkey_name(&k, name);
    const fs::path file = d / name;
    CHECK(fs::exists(file));
    int w = 0, h = 0, n = 0;
    unsigned char* px = stbi_load(file.string().c_str(), &w, &h, &n, 4);
    CHECK(px != nullptr);
    CHECK_EQ(w, 256);
    CHECK_EQ(h, 256);
    std::vector<uint8_t> want(256 * 256 * 4);
    texdump_decode(kPage4, kClut, want.data());
    CHECK(px && std::equal(want.begin(), want.end(), px));
    stbi_image_free(px);
    texdump_set_dir(nullptr);
    fs::remove_all(d);
}

TEST(an_unwritable_dump_folder_is_reported_once) {
    setup();
    fs::path d = fresh_dir("bad");
    fs::create_directories(d);
    std::ofstream(d / "file") << "x";
    const std::string bad = (d / "file" / "sub").string();
    const int count = texdump_count(), messages = texdump_messages();
    texdump_set_dir(bad.c_str());
    texdump_draw(kPage4, kClut);
    texdump_draw(kPage4, kClut + 1);
    CHECK_EQ(texdump_count(), count);
    CHECK_EQ(texdump_messages() - messages, 1);
    texdump_set_dir(nullptr);
    fs::remove_all(d);
}

int main() { return run_all_tests(); }
