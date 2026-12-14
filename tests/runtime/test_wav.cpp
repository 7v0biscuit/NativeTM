// The WAV writer used by --dump-audio.
#include <cstdio>
#include <cstring>
#include <vector>

#include "../testing.h"
#include "wav.h"

namespace {
std::vector<unsigned char> slurp(const char* path) {
    std::vector<unsigned char> d;
    FILE* f = std::fopen(path, "rb");
    if (!f) return d;
    int c;
    while ((c = std::fgetc(f)) != EOF) d.push_back(static_cast<unsigned char>(c));
    std::fclose(f);
    return d;
}
uint32_t u32(const std::vector<unsigned char>& d, size_t o) {
    return d[o] | d[o + 1] << 8 | d[o + 2] << 16 | uint32_t(d[o + 3]) << 24;
}
uint16_t u16(const std::vector<unsigned char>& d, size_t o) { return uint16_t(d[o] | d[o + 1] << 8); }
}  // namespace

TEST(header_describes_44100_stereo_16_bit) {
    const char* path = "test_wav_header.wav";
    WavFile* w = wav_open(path, 44100, 2);
    CHECK(w != nullptr);
    const int16_t s[6] = {1, -1, 1000, -1000, 32767, -32768};
    CHECK_EQ(wav_write(w, s, 3), 0);
    CHECK_EQ(wav_write(w, s, 2), 0);
    CHECK_EQ(wav_close(w), 0);
    auto d = slurp(path);
    CHECK_EQ(int(d.size()), 44 + 5 * 4);
    CHECK(std::memcmp(d.data(), "RIFF", 4) == 0);
    CHECK_EQ(int(u32(d, 4)), 36 + 5 * 4);
    CHECK(std::memcmp(d.data() + 8, "WAVEfmt ", 8) == 0);
    CHECK_EQ(int(u32(d, 16)), 16);
    CHECK_EQ(int(u16(d, 20)), 1);  // PCM
    CHECK_EQ(int(u16(d, 22)), 2);
    CHECK_EQ(int(u32(d, 24)), 44100);
    CHECK_EQ(int(u32(d, 28)), 44100 * 4);
    CHECK_EQ(int(u16(d, 32)), 4);
    CHECK_EQ(int(u16(d, 34)), 16);
    CHECK(std::memcmp(d.data() + 36, "data", 4) == 0);
    CHECK_EQ(int(u32(d, 40)), 5 * 4);
    CHECK_EQ(int(int16_t(u16(d, 44 + 8))), 32767);
    CHECK_EQ(int(int16_t(u16(d, 44 + 10))), -32768);
    std::remove(path);
}

TEST(open_fails_for_unwritable_path) {
    CHECK(wav_open("no_such_dir_for_wav/x.wav", 44100, 2) == nullptr);
}

int main() { return run_all_tests(); }
