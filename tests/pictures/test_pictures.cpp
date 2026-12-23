// Reading profile pictures: a PNG, JPGs and GIFs made for these tests.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>

#include "../testing.h"
#include "picture.h"

using namespace nativetm;

static std::vector<uint8_t> file(const char* name) {
    std::ifstream f(std::string(NATIVETM_TEST_PICTURES) + "/" + name, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

static bool near(const Picture& p, size_t frame, int x, int y, int r, int g, int b, int a = 255) {
    const uint8_t* q = &p.frames[frame].rgba[(size_t(y) * size_t(p.side) + size_t(x)) * 4];
    const int want[4] = {r, g, b, a};
    for (int c = 0; c < 4; ++c)
        if (std::abs(q[c] - want[c]) > 12 && !(a == 0 && c < 3)) {
            std::printf("  frame %zu (%d,%d) is %d %d %d %d\n", frame, x, y, q[0], q[1], q[2], q[3]);
            return false;
        }
    return true;
}

static Picture decode(const char* name, int largest = 64, size_t most = 1 << 24) {
    const std::vector<uint8_t> d = file(name);
    Picture p;
    std::string err;
    if (!decode_picture(d.data(), d.size(), largest, most, p, err)) testing::fail(__FILE__, __LINE__, std::string(name) + ": " + err);
    return p;
}

TEST(headers_say_what_a_picture_is) {
    std::string err;
    PictureInfo i;
    const auto check = [&](const char* name, const char* kind, int w, int h) {
        const std::vector<uint8_t> d = file(name);
        CHECK(picture_info(d.data(), d.size(), i, err));
        CHECK_EQ(i.kind, std::string(kind));
        CHECK_EQ(i.w, w);
        CHECK_EQ(i.h, h);
    };
    check("wide.png", "png", 96, 48);
    check("turned.jpg", "jpg", 64, 32);
    check("spin.gif", "gif", 40, 40);
    const char text[] = "<svg xmlns='http://www.w3.org/2000/svg'></svg> not a picture";
    CHECK(!picture_info(reinterpret_cast<const uint8_t*>(text), sizeof text, i, err));
    CHECK(err.find("PNG, JPG or GIF") != std::string::npos);
}

TEST(a_huge_picture_is_refused_before_decoding) {
    std::vector<uint8_t> d = file("wide.png");
    d[16] = 0, d[17] = 0, d[18] = 0x2E, d[19] = 0xE0;  // 12000 wide
    d[20] = 0, d[21] = 0, d[22] = 0x2E, d[23] = 0xE0;
    Picture p;
    std::string err;
    CHECK(!decode_picture(d.data(), d.size(), 64, 1 << 24, p, err));
    CHECK(err.find("too many pixels") != std::string::npos);
}

TEST(the_middle_square_is_used) {
    // Red, green in the middle half, blue; see-through at the bottom.
    const Picture p = decode("wide.png", 24);
    CHECK_EQ(p.side, 24);
    CHECK_EQ(p.frames.size(), size_t(1));
    CHECK(near(p, 0, 2, 2, 0, 200, 0));
    CHECK(near(p, 0, 21, 2, 0, 200, 0));
    CHECK(near(p, 0, 12, 22, 0, 0, 0, 0));
}

TEST(a_small_picture_is_not_blown_up) { CHECK_EQ(decode("wide.png", 512).side, 48); }

TEST(a_photo_is_turned_the_right_way_up) {
    // 64 x 32, left half red, right half blue, marked "turn a quarter to the right".
    const Picture p = decode("turned.jpg", 32);
    CHECK(near(p, 0, 16, 3, 220, 0, 0));
    CHECK(near(p, 0, 16, 28, 0, 0, 220));
}

TEST(a_gif_keeps_every_frame_and_its_timing) {
    const Picture p = decode("spin.gif", 64);
    CHECK_EQ(p.side, 40);
    CHECK_EQ(p.frames.size(), size_t(3));
    CHECK_EQ(p.frames[0].ms, 80);
    CHECK_EQ(p.frames[1].ms, 200);
    CHECK_EQ(p.frames[2].ms, 100);  // one without a delay
    CHECK(near(p, 0, 20, 20, 220, 0, 0));
    CHECK(near(p, 1, 20, 20, 0, 200, 0));
    CHECK(near(p, 2, 20, 20, 0, 0, 220));
    CHECK_EQ(p.total_ms(), 380);
    CHECK(&p.at(0) == &p.frames[0]);
    CHECK(&p.at(100) == &p.frames[1]);
    CHECK(&p.at(300) == &p.frames[2]);
    CHECK(&p.at(385) == &p.frames[0]);  // round again
}

TEST(a_long_gif_gets_smaller_frames) {
    const Picture p = decode("spin.gif", 64, 10000);
    CHECK_EQ(p.frames.size(), size_t(3));
    CHECK(p.side < 40);
    CHECK(near(p, 0, p.side / 2, p.side / 2, 220, 0, 0));
}

TEST(damaged_files_never_crash) {
    std::mt19937 dice(7);
    for (const char* name : {"wide.png", "turned.jpg", "spin.gif"}) {
        const std::vector<uint8_t> good = file(name);
        for (int round = 0; round < 400; ++round) {
            std::vector<uint8_t> d = good;
            for (int k = 0; k < 1 + round % 6; ++k) d[dice() % d.size()] = uint8_t(dice());
            if (round % 3 == 0) d.resize(1 + dice() % d.size());
            Picture p;
            PictureInfo i;
            std::string err;
            if (picture_info(d.data(), d.size(), i, err) && (long long)i.w * i.h > 4000000) continue;
            if (decode_picture(d.data(), d.size(), 48, 1 << 20, p, err)) {
                CHECK(!p.frames.empty());
                for (const auto& f : p.frames) CHECK_EQ(f.rgba.size(), size_t(p.side) * size_t(p.side) * 4);
            } else {
                CHECK(!err.empty());
            }
        }
    }
}

TEST(frames_are_kept_in_a_file) {
    const Picture p = decode("spin.gif");
    const std::string path = (std::filesystem::temp_directory_path() / "nativetm_frames_test").string();
    CHECK(save_frames(path, p));
    Picture back;
    CHECK(load_frames(path, back));
    CHECK_EQ(back.side, p.side);
    CHECK_EQ(back.frames.size(), p.frames.size());
    CHECK(back.frames[1].rgba == p.frames[1].rgba && back.frames[1].ms == 200);
    std::ofstream(path, std::ios::binary | std::ios::trunc) << "NTMPIC01 short";
    CHECK(!load_frames(path, back));
    std::remove(path.c_str());
}

int main() { return run_all_tests(); }
