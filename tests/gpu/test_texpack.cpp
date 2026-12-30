#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include "../testing.h"
#include "texkey.h"
#include "texpack.h"

namespace fs = std::filesystem;

namespace {
fs::path fresh_dir(const char* name) {
    fs::path d = fs::temp_directory_path() / ("nativetm_texpack_" + std::string(name));
    fs::remove_all(d);
    fs::create_directories(d);
    return d;
}

void write_png(const fs::path& file, int size, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    std::vector<uint8_t> px((size_t)size * size * 4);
    for (size_t i = 0; i < px.size(); i += 4) px[i] = r, px[i + 1] = g, px[i + 2] = b, px[i + 3] = a;
    stbi_write_png(file.string().c_str(), size, size, 4, px.data(), size * 4);
}

std::string name_of(const TexKey& k) {
    char n[40];
    texkey_name(&k, n);
    return n;
}

const TexKey kA{0x1111, 0x2222, 0}, kB{0x3333, 0, 2}, kOther{0x4444, 0x5555, 1};
}  // namespace

TEST(a_pack_lists_its_texture_names) {
    fs::path d = fresh_dir("list");
    write_png(d / name_of(kA), 256, 1, 2, 3, 255);
    write_png(d / name_of(kB), 256, 4, 5, 6, 255);
    std::ofstream(d / "readme.txt") << "hello";
    CHECK_EQ(texpack_open(d.string().c_str()), 2);
    CHECK(texpack_has(&kA));
    CHECK(texpack_has(&kB));
    CHECK(!texpack_has(&kOther));
    texpack_close();
    CHECK(!texpack_has(&kA));
    fs::remove_all(d);
}

TEST(smaller_images_are_scaled_up) {
    fs::path d = fresh_dir("scale");
    std::vector<uint8_t> px(256 * 256 * 4, 0);
    px[0] = 200, px[3] = 255;           // pixel (0, 0) red
    px[4 + 1] = 100, px[4 + 3] = 255;   // pixel (1, 0) green
    stbi_write_png((d / name_of(kA)).string().c_str(), 256, 256, 4, px.data(), 256 * 4);
    CHECK_EQ(texpack_open(d.string().c_str()), 1);
    std::vector<uint8_t> out(1024 * 1024 * 4);
    CHECK_EQ(texpack_load(&kA, out.data()), 0);
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x) {
            CHECK_EQ(out[((size_t)y * 1024 + x) * 4], 200);
            CHECK_EQ(out[((size_t)y * 1024 + x + 4) * 4 + 1], 100);
        }
    CHECK_EQ(out[((size_t)0 * 1024 + 8) * 4 + 3], 0);
    texpack_close();
    fs::remove_all(d);
}

TEST(bad_images_are_skipped) {
    fs::path d = fresh_dir("bad");
    write_png(d / name_of(kA), 300, 9, 9, 9, 255);
    std::ofstream(d / name_of(kB), std::ios::binary) << "not a picture";
    CHECK_EQ(texpack_open(d.string().c_str()), 2);
    std::vector<uint8_t> out(1024 * 1024 * 4);
    const int messages = texpack_messages();
    CHECK_EQ(texpack_load(&kA, out.data()), -1);
    CHECK_EQ(texpack_load(&kB, out.data()), -1);
    CHECK_EQ(texpack_messages() - messages, 2);
    CHECK(!texpack_has(&kA));
    CHECK(!texpack_has(&kB));
    texpack_close();
    fs::remove_all(d);
}

int main() { return run_all_tests(); }
