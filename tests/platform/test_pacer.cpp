// Frame pacing: how long to wait so frames come out at a steady rate.
#include <algorithm>
#include "../testing.h"
#include "pacer.h"

namespace {
const uint64_t P = 16666667;  // one 60 Hz frame in nanoseconds
}

TEST(first_frame_starts_the_clock_without_waiting) {
    FramePacer p = {};
    CHECK_EQ(int(pacer_wait_ns(&p, 1000, P)), 0);
}

TEST(fast_frames_wait_for_the_rest_of_the_period) {
    FramePacer p = {};
    pacer_wait_ns(&p, 1000, P);
    // The next frame finished 4 ms later: wait out the remaining ~12.7 ms.
    CHECK_EQ(pacer_wait_ns(&p, 1000 + 4000000, P), P - 4000000);
    // Deadlines advance by whole periods, so the rate doesn't drift.
    CHECK_EQ(pacer_wait_ns(&p, 1000 + P + 1000000, P), P - 1000000);
}

TEST(slightly_late_frames_catch_up_without_waiting) {
    FramePacer p = {};
    pacer_wait_ns(&p, 0, P);
    CHECK_EQ(int(pacer_wait_ns(&p, P + 3000000, P)), 0);  // 3 ms late
    // The deadline stays on the grid: the next frame gets 3 ms less time.
    CHECK_EQ(pacer_wait_ns(&p, P + 3000000 + 10000000, P), 2 * P - (P + 13000000));
}

TEST(far_behind_resets_instead_of_racing) {
    FramePacer p = {};
    pacer_wait_ns(&p, 0, P);
    // A one-second stall (window dragged, debugger): start over from now
    // rather than running dozens of frames flat out to catch up.
    const uint64_t now = 1000000000;
    CHECK_EQ(int(pacer_wait_ns(&p, now, P)), 0);
    CHECK_EQ(pacer_wait_ns(&p, now + 1000000, P), P - 1000000);
}

TEST(input_is_read_as_late_as_the_next_frame_allows) {
    FramePacer p = {};
    pacer_wait_ns(&p, 0, P);
    pacer_wait_ns(&p, P, P);  // a frame shown at P; the next is due at 2P
    // The game needs 3 ms for a frame and we keep 1 ms spare: read input
    // 4 ms before the next deadline instead of straight away.
    CHECK_EQ(pacer_late_input_wait_ns(&p, P + 500000, 3000000, 1000000), P - 500000 - 4000000);
}

TEST(no_late_input_wait_when_the_frame_needs_all_the_time) {
    FramePacer p = {};
    pacer_wait_ns(&p, 0, P);
    pacer_wait_ns(&p, P, P);
    CHECK_EQ(int(pacer_late_input_wait_ns(&p, P, P, 1000000)), 0);
    CHECK_EQ(int(pacer_late_input_wait_ns(&p, 3 * P, 1000, 1000000)), 0);  // already past the deadline
    FramePacer fresh = {};
    CHECK_EQ(int(pacer_late_input_wait_ns(&fresh, 5, 1000, 1000)), 0);  // no deadline yet
}

TEST(work_estimate_is_the_slowest_recent_frame) {
    WorkEstimate e = {{0}, 0, 0};
    CHECK_EQ(int(work_estimate_ns(&e)), 0);
    work_add(&e, 2000000);
    work_add(&e, 5000000);
    work_add(&e, 3000000);
    CHECK_EQ(work_estimate_ns(&e), uint64_t(5000000));
    // A slow frame is forgotten once WORK_SAMPLES newer frames have passed.
    for (int i = 0; i < WORK_SAMPLES; ++i) work_add(&e, 1000000);
    CHECK_EQ(work_estimate_ns(&e), uint64_t(1000000));
}

TEST(every_screen_rate_gets_all_its_pictures_evenly_spaced) {
    for (int hz : {30, 60, 75, 120, 144, 165, 240}) {
        int shown = 0;
        double last = -1, widest = 0, narrowest = 1e9;
        for (uint64_t f = 600; f < 660; ++f) {
            float at[PICTURES_MAX];
            const int n = pacer_pictures(f, hz, at);
            for (int i = 0; i < n; ++i) {
                CHECK(at[i] >= 0.0f && at[i] < 1.0f);
                const double now = double(f) + at[i];
                if (last >= 0) widest = std::max(widest, now - last), narrowest = std::min(narrowest, now - last);
                last = now;
            }
            shown += n;
        }
        CHECK_EQ(shown, hz);
        CHECK(widest - narrowest < 1e-3);
    }
}

// Plays `frames` console frames on a pretend clock: the game takes game_ns a
// frame and each picture draw_ns. Returns the seconds it took.
static double play(int frames, int hz, uint64_t game_ns, uint64_t draw_ns, int* shown, int stall_every = 0) {
    FramePacer p = {};
    uint64_t now = 1000000000ull;
    const uint64_t start = now;
    *shown = 0;
    for (int f = 0; f < frames; ++f) {
        now += game_ns + (stall_every && f % stall_every == 0 ? 40000000ull : 0);
        float at[PICTURES_MAX];
        const int n = pacer_pictures(uint64_t(f), hz, at);
        for (int i = 0; i < n; ++i) {
            if (pacer_skip(&p, now, 1000000000ull / hz)) continue;
            now += draw_ns;
            now += pacer_wait_ns(&p, now, 1000000000ull / hz);
            ++*shown;
        }
    }
    return double(now - start) / 1e9;
}

TEST(a_slow_computer_drops_pictures_and_keeps_the_games_speed) {
    int shown = 0;
    double took = play(600, 240, 1000000, 1000000, &shown);  // plenty of time
    CHECK(took > 9.9 && took < 10.1);
    CHECK_EQ(shown, 2400);
    took = play(600, 240, 1000000, 6000000, &shown);  // a picture takes longer than it is shown for
    CHECK(took > 9.9 && took < 10.1);
    CHECK(shown > 1200 && shown < 1700);
    took = play(600, 240, 1000000, 1000000, &shown, 30);  // the game itself stalls now and then
    CHECK(took > 9.9 && took < 10.1);
    took = play(600, 60, 1000000, 20000000, &shown);  // even without smoothing
    CHECK(took > 9.9 && took < 10.2);
}

TEST(frames_without_a_picture_take_their_time_too) {
    // Below 60 pictures a second some console frames show none. Their sound
    // still has to come at an even pace, and so do the controller reads.
    CHECK_EQ(pacer_early_ns(0, 30), uint64_t(0));
    CHECK_EQ(pacer_early_ns(1, 30) / 1000, uint64_t(16666));
    CHECK_EQ(pacer_early_ns(3, 45) / 1000, uint64_t(16666));
    CHECK_EQ(pacer_early_ns(7, 240), uint64_t(0));
    for (bool late_input : {false, true})
        for (int hz : {30, 40, 45, 50, 59}) {
            FramePacer p = {};
            uint64_t now = 1000000000ull, last = 0, widest = 0;
            for (uint64_t f = 0; f < 600; ++f) {
                now += 2000000;  // the game's own work, after which its sound is queued
                if (f > 10) widest = std::max(widest, now - last);
                last = now;
                float at[PICTURES_MAX];
                const int n = pacer_pictures(f, hz, at);
                for (int i = 0; i < n; ++i) now += pacer_wait_ns(&p, now, 1000000000ull / hz);
                if (!n) now += pacer_until_ns(&p, now, pacer_early_ns(f, hz));
                if (late_input) now += pacer_late_input_wait_ns(&p, now, 2000000, 2000000 + pacer_early_ns(f + 1, hz));
            }
            CHECK(widest < 28000000);
            CHECK(now > 1000000000ull + 9900000000ull && now < 1000000000ull + 10100000000ull);
        }
}

TEST(a_computer_far_too_slow_still_shows_pictures) {
    int shown = 0;
    play(600, 240, 30000000, 5000000, &shown);
    CHECK(shown >= 100);
}

int main() { return run_all_tests(); }
