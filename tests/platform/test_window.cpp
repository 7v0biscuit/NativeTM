// The picture inside the window: the largest 4:3 (or 16:9) rectangle, centred.
#include "../testing.h"
#include "window.h"

TEST(fit_exact_4_3) {
    WindowRect r = window_fit(960, 720);
    CHECK_EQ(r.x, 0);
    CHECK_EQ(r.y, 0);
    CHECK_EQ(r.w, 960);
    CHECK_EQ(r.h, 720);
}

TEST(fit_wide_window_pillarboxes) {
    WindowRect r = window_fit(1920, 1080);
    CHECK_EQ(r.x, 240);
    CHECK_EQ(r.y, 0);
    CHECK_EQ(r.w, 1440);
    CHECK_EQ(r.h, 1080);
}

TEST(fit_tall_window_letterboxes) {
    WindowRect r = window_fit(800, 800);
    CHECK_EQ(r.x, 0);
    CHECK_EQ(r.y, 100);
    CHECK_EQ(r.w, 800);
    CHECK_EQ(r.h, 600);
}

TEST(fit_tiny_window_is_not_empty) {
    WindowRect r = window_fit(1, 1);
    CHECK(r.w >= 1);
    CHECK(r.h >= 1);
}

TEST(fit_widescreen_fills_a_16_9_window) {
    WindowRect r = window_fit_aspect(1920, 1080, 16, 9);
    CHECK_EQ(r.x, 0);
    CHECK_EQ(r.y, 0);
    CHECK_EQ(r.w, 1920);
    CHECK_EQ(r.h, 1080);
}

TEST(fit_widescreen_letterboxes_a_4_3_window) {
    WindowRect r = window_fit_aspect(960, 720, 16, 9);
    CHECK_EQ(r.x, 0);
    CHECK_EQ(r.y, 90);
    CHECK_EQ(r.w, 960);
    CHECK_EQ(r.h, 540);
}

int main() { return run_all_tests(); }
