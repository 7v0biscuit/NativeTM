// Frame pacing: how long to wait so frames come out at a steady rate.
#include "../testing.h"
#include "pacer.h"

namespace {
const uint64_t P = 16666667;  // one 60 Hz frame in nanoseconds
}

TEST(first_frame_starts_the_clock_without_waiting) {
    FramePacer p = {0};
    CHECK_EQ(int(pacer_wait_ns(&p, 1000, P)), 0);
}

TEST(fast_frames_wait_for_the_rest_of_the_period) {
    FramePacer p = {0};
    pacer_wait_ns(&p, 1000, P);
    // The next frame finished 4 ms later: wait out the remaining ~12.7 ms.
    CHECK_EQ(pacer_wait_ns(&p, 1000 + 4000000, P), P - 4000000);
    // Deadlines advance by whole periods, so the rate doesn't drift.
    CHECK_EQ(pacer_wait_ns(&p, 1000 + P + 1000000, P), P - 1000000);
}

TEST(slightly_late_frames_catch_up_without_waiting) {
    FramePacer p = {0};
    pacer_wait_ns(&p, 0, P);
    CHECK_EQ(int(pacer_wait_ns(&p, P + 3000000, P)), 0);  // 3 ms late
    // The deadline stays on the grid: the next frame gets 3 ms less time.
    CHECK_EQ(pacer_wait_ns(&p, P + 3000000 + 10000000, P), 2 * P - (P + 13000000));
}

TEST(far_behind_resets_instead_of_racing) {
    FramePacer p = {0};
    pacer_wait_ns(&p, 0, P);
    // A one-second stall (window dragged, debugger): start over from now
    // rather than running dozens of frames flat out to catch up.
    const uint64_t now = 1000000000;
    CHECK_EQ(int(pacer_wait_ns(&p, now, P)), 0);
    CHECK_EQ(pacer_wait_ns(&p, now + 1000000, P), P - 1000000);
}

int main() { return run_all_tests(); }
