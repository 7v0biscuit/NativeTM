// Resampling XA audio (37 800 or 18 900 Hz) to the 44 100 Hz output.
#include <cmath>
#include <vector>

#include "../testing.h"
#include "resample.h"
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// Pushes a sine at `hz` sampled at in_rate, and returns how far the output is
// from the best-fitting sine at the same frequency (RMS, after the start-up).
static double sine_error(uint32_t in_rate, double hz, double amp) {
    Resampler rs;
    resampler_init(&rs, in_rate, 44100);
    std::vector<int16_t> out;
    int16_t buf[16];
    for (int n = 0; n < (int)in_rate / 2; ++n) {
        int16_t s = (int16_t)std::lround(amp * std::sin(2 * M_PI * hz * n / in_rate));
        int got = resampler_push(&rs, s, s, buf, 8);
        for (int i = 0; i < got; ++i) out.push_back(buf[i * 2]);
    }
    // Least-squares fit of a*sin + b*cos over the settled part.
    size_t first = 2000;
    if (out.size() < 20000) return 1e9;  // nowhere near a second's worth: fail
    double ss = 0, cc = 0, sc = 0, ys = 0, yc = 0;
    for (size_t i = first; i < out.size(); ++i) {
        double w = 2 * M_PI * hz * i / 44100;
        double s = std::sin(w), c = std::cos(w);
        ss += s * s; cc += c * c; sc += s * c; ys += out[i] * s; yc += out[i] * c;
    }
    double det = ss * cc - sc * sc, a = (ys * cc - yc * sc) / det, b = (yc * ss - ys * sc) / det;
    double err = 0;
    for (size_t i = first; i < out.size(); ++i) {
        double w = 2 * M_PI * hz * i / 44100;
        double e = out[i] - (a * std::sin(w) + b * std::cos(w));
        err += e * e;
    }
    return std::sqrt(err / (out.size() - first));
}

TEST(produces_44100_frames_per_second) {
    Resampler rs;
    resampler_init(&rs, 37800, 44100);
    int16_t buf[16];
    long total = 0;
    for (int n = 0; n < 37800; ++n) total += resampler_push(&rs, 0, 0, buf, 8);
    CHECK(total >= 44099 && total <= 44101);
    resampler_init(&rs, 18900, 44100);
    total = 0;
    for (int n = 0; n < 18900; ++n) total += resampler_push(&rs, 0, 0, buf, 8);
    CHECK(total >= 44099 && total <= 44101);
}

TEST(high_notes_come_through_cleanly) {
    // 8 kHz at 37 800 Hz: straight-line interpolation is off by over 10 %.
    CHECK(sine_error(37800, 8000, 10000) < 100);
    CHECK(sine_error(18900, 6000, 10000) < 100);
}

TEST(low_notes_are_exact) {
    CHECK(sine_error(37800, 440, 10000) < 20);
}

TEST(keeps_full_loudness) {
    Resampler rs;
    resampler_init(&rs, 37800, 44100);
    int16_t buf[16];
    int last = 0;
    for (int n = 0; n < 4000; ++n) {
        int got = resampler_push(&rs, 12000, -12000, buf, 8);
        if (got) last = buf[(got - 1) * 2];
    }
    CHECK(last > 11990 && last < 12010);
}

int main() { return run_all_tests(); }
