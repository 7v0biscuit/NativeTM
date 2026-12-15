// Keeping the sound queue near its target by nudging playback speed,
// instead of dropping whole frames of sound (which clicks).
#include "../testing.h"
#include "audio_sync.h"

namespace {
const int T = 4410;  // target: 100 ms at 44 100 Hz
}

TEST(on_target_plays_at_normal_speed) {
    CHECK(audio_sync_ratio(T, T) == 1.0f);
}

TEST(a_long_queue_plays_slightly_faster) {
    float r = audio_sync_ratio(T * 3 / 2, T);
    CHECK(r > 1.0f);
    CHECK(r <= 1.005f);
}

TEST(a_short_queue_plays_slightly_slower) {
    float r = audio_sync_ratio(T / 2, T);
    CHECK(r < 1.0f);
    CHECK(r >= 0.995f);
}

TEST(the_change_never_exceeds_half_a_percent) {
    CHECK(audio_sync_ratio(T * 100, T) == 1.005f);
    CHECK(audio_sync_ratio(0, T) == 0.995f);
}

TEST(only_a_huge_backlog_is_dropped) {
    CHECK(!audio_sync_should_drop(T * 3, T));
    CHECK(audio_sync_should_drop(T * 5, T));
}

int main() { return run_all_tests(); }
