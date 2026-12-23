// Measuring how evenly pictures are shown.
#include "../testing.h"
#include "frame_stats.h"

TEST(steady_pictures_measure_as_steady) {
    static FrameStats s = {};
    for (int i = 0; i <= 1000; ++i) frame_stats_shown(&s, 1000000000ull + uint64_t(i) * 4166667ull);
    CHECK_EQ(s.total, uint64_t(1000));
    CHECK(frame_stats_ms(&s, 50) > 4.1 && frame_stats_ms(&s, 50) < 4.3);
    CHECK(frame_stats_ms(&s, 99) < 4.3);
    CHECK(frame_stats_average_fps(&s) > 239 && frame_stats_average_fps(&s) < 241);
    CHECK(frame_stats_low_fps(&s) > 235 && frame_stats_low_fps(&s) < 245);
}

TEST(a_few_slow_ones_show_in_the_lows_and_not_in_the_middle) {
    static FrameStats s = {};
    uint64_t t = 1;
    for (int i = 0; i <= 1000; ++i) {
        frame_stats_shown(&s, t);
        t += i % 100 == 50 ? 50000000ull : 4166667ull;
    }
    CHECK(frame_stats_ms(&s, 50) < 4.3);
    CHECK(frame_stats_ms(&s, 99.5) > 49);
    CHECK(frame_stats_low_fps(&s) < 21);
}

TEST(nothing_shown_measures_as_nothing) {
    static FrameStats s = {};
    CHECK(frame_stats_ms(&s, 99) == 0);
    CHECK(frame_stats_low_fps(&s) == 0);
}

int main() { return run_all_tests(); }
