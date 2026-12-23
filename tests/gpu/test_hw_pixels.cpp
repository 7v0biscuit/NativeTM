// 10-bit pixels from the graphics card as the 8-bit ones a window shows.
#include <cstring>

#include "../testing.h"
#include "hw_pixels.h"

TEST(every_level_of_each_channel_is_rounded_and_put_in_its_place) {
    for (uint32_t v = 0; v < 1024; ++v) {
        const uint32_t p[2] = {v | (1023 - v) << 10 | (v ^ 512) << 20 | 3u << 30, v};
        uint8_t src[8], rgba[8], bgra[8];
        std::memcpy(src, p, 8);
        hw_pixels_from_10bit(rgba, src, 2, 0);
        hw_pixels_from_10bit(bgra, src, 2, 1);
        const auto to8 = [](uint32_t c) { return int((c * 255 + 511) / 1023); };
        CHECK_EQ(int(rgba[0]), to8(v));
        CHECK_EQ(int(rgba[1]), to8(1023 - v));
        CHECK_EQ(int(rgba[2]), to8(v ^ 512));
        CHECK_EQ(int(rgba[3]), 255);
        CHECK_EQ(int(rgba[7]), 0);
        CHECK_EQ(int(bgra[0]), int(rgba[2]));
        CHECK_EQ(int(bgra[1]), int(rgba[1]));
        CHECK_EQ(int(bgra[2]), int(rgba[0]));
        CHECK_EQ(int(bgra[3]), 255);
    }
}

int main() { return run_all_tests(); }
