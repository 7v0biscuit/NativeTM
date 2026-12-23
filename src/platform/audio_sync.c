#include "audio_sync.h"

#define MAX_NUDGE 0.005f

float audio_sync_ratio(int queued, int target) {
    if (target <= 0) return 1.0f;
    /* Full nudge once the queue is off target by half the target. */
    float err = (float)(queued - target) / (float)target * 2.0f;
    if (err > 1.0f) err = 1.0f;
    if (err < -1.0f) err = -1.0f;
    return 1.0f + err * MAX_NUDGE;
}

int audio_sync_should_drop(int queued, int target) { return queued > target * 4; }

void audio_reserve_start(AudioReserve* r, int rate) {
    r->rate = rate;
    r->target = r->least = rate / 20;
    r->most = rate * 3 / 20;
    r->calm = 0;
}

void audio_reserve_ran_dry(AudioReserve* r, int gone_ms) {
    r->calm = 0;
    if (gone_ms > 250) return;
    r->target += r->rate / 40;
    if (r->target > r->most) r->target = r->most;
}

void audio_reserve_played(AudioReserve* r, int frames) {
    r->calm += frames;
    if (r->calm < 30 * r->rate) return;
    r->calm = 0;
    r->target -= r->rate / 100;
    if (r->target < r->least) r->target = r->least;
}

void audio_fade_out(int16_t out[AUDIO_FADE_FRAMES * 2], int left, int right) {
    for (int i = 0; i < AUDIO_FADE_FRAMES; ++i) {
        const int k = AUDIO_FADE_FRAMES - 1 - i;
        out[i * 2] = (int16_t)(left * k / AUDIO_FADE_FRAMES);
        out[i * 2 + 1] = (int16_t)(right * k / AUDIO_FADE_FRAMES);
    }
}

int audio_fade_in(int16_t* samples, int frames, int done) {
    for (int i = 0; i < frames && done < AUDIO_FADE_FRAMES; ++i, ++done) {
        samples[i * 2] = (int16_t)(samples[i * 2] * done / AUDIO_FADE_FRAMES);
        samples[i * 2 + 1] = (int16_t)(samples[i * 2 + 1] * done / AUDIO_FADE_FRAMES);
    }
    return done;
}
