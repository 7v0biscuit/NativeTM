// check_wav FILE MIN_SECONDS MIN_PEAK: checks a 44100 Hz stereo 16-bit WAV
// lasts at least MIN_SECONDS and reaches MIN_PEAK somewhere.
#include <cstdio>
#include <cstdlib>
#include <vector>

int main(int argc, char** argv) {
    if (argc != 4) {
        std::fprintf(stderr, "usage: check_wav FILE MIN_SECONDS MIN_PEAK\n");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) {
        std::fprintf(stderr, "cannot open %s\n", argv[1]);
        return 1;
    }
    std::vector<unsigned char> d;
    int c;
    while ((c = std::fgetc(f)) != EOF) d.push_back(static_cast<unsigned char>(c));
    std::fclose(f);
    auto u32 = [&](size_t o) { return d[o] | d[o + 1] << 8 | d[o + 2] << 16 | unsigned(d[o + 3]) << 24; };
    if (d.size() < 44 || u32(24) != 44100 || d[22] != 2 || d[34] != 16 || u32(40) != d.size() - 44) {
        std::fprintf(stderr, "%s is not a complete 44100 Hz stereo 16-bit WAV\n", argv[1]);
        return 1;
    }
    double seconds = (d.size() - 44) / 4.0 / 44100.0;
    int peak = 0;
    for (size_t o = 44; o + 1 < d.size(); o += 2) {
        int v = std::abs(int(short(d[o] | d[o + 1] << 8)));
        if (v > peak) peak = v;
    }
    std::printf("%s: %.3f s, peak %d\n", argv[1], seconds, peak);
    if (seconds < std::atof(argv[2]) || peak < std::atoi(argv[3])) return 1;
    return 0;
}
