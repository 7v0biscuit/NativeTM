// Keeping the sound queue near its target by nudging playback speed,
// instead of dropping whole frames of sound (which clicks).
#include <cstdlib>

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

TEST(the_reserve_grows_when_sound_runs_out_and_shrinks_when_all_is_well) {
    AudioReserve r;
    audio_reserve_start(&r, 44100);
    const int normal = r.target;
    CHECK_EQ(normal, 2205);  // 50 ms
    audio_reserve_ran_dry(&r, 40);
    CHECK_EQ(r.target, normal + 1102);  // 25 ms more
    for (int i = 0; i < 50; ++i) audio_reserve_ran_dry(&r, 40);
    CHECK_EQ(r.target, 44100 * 3 / 20);  // never over 150 ms
    // A window being dragged or a sleeping PC says nothing about hiccups.
    AudioReserve calm;
    audio_reserve_start(&calm, 44100);
    audio_reserve_ran_dry(&calm, 900);
    CHECK_EQ(calm.target, normal);
    // Half a minute without trouble gives a little back, down to the start.
    const int most = r.target;
    for (int i = 0; i < 29 * 60; ++i) audio_reserve_played(&r, 735);
    CHECK_EQ(r.target, most);
    for (int i = 0; i < 2 * 60; ++i) audio_reserve_played(&r, 735);
    CHECK(r.target < most && r.target > normal);
    for (int i = 0; i < 60 * 60 * 20; ++i) audio_reserve_played(&r, 735);
    CHECK_EQ(r.target, normal);
}

TEST(sound_that_runs_out_ends_and_starts_softly) {
    int16_t tail[AUDIO_FADE_FRAMES * 2];
    audio_fade_out(tail, 12000, -8000);
    CHECK(tail[0] > 11800 && tail[1] < -7800);
    CHECK(std::abs(tail[AUDIO_FADE_FRAMES * 2 - 2]) < 120 && std::abs(tail[AUDIO_FADE_FRAMES * 2 - 1]) < 120);
    for (int i = 2; i < AUDIO_FADE_FRAMES * 2; i += 2) CHECK(tail[i] <= tail[i - 2]);
    int16_t head[AUDIO_FADE_FRAMES * 2 + 4];
    for (int16_t& v : head) v = 10000;
    int done = 0;
    done = audio_fade_in(head, 100, done);  // it may come in pieces
    done = audio_fade_in(head + 200, AUDIO_FADE_FRAMES + 2 - 100, done);
    CHECK(head[0] < 100 && head[1] < 100);
    CHECK(head[AUDIO_FADE_FRAMES] > 4500 && head[AUDIO_FADE_FRAMES] < 5500);
    CHECK_EQ(int(head[AUDIO_FADE_FRAMES * 2]), 10000);
    CHECK_EQ(int(head[AUDIO_FADE_FRAMES * 2 + 3]), 10000);
}

int main() { return run_all_tests(); }
