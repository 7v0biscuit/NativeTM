/* Keeping the sound queue near a target length. The game makes sound at the
   console's rate while the sound card plays at its own clock; the two drift
   apart. Rather than dropping whole frames of sound when the queue runs long
   (an audible click), playback speed is nudged by at most half a percent. */
#ifndef NATIVETM_AUDIO_SYNC_H
#define NATIVETM_AUDIO_SYNC_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Playback speed for a queue holding `queued` frames when `target` is
   wanted: 1.0 on target, up to 1.005 when long, down to 0.995 when short. */
float audio_sync_ratio(int queued, int target);

/* How much sound is kept in reserve for moments when the game is late: 50 ms,
   up to 150 ms on a computer where it runs out. */
typedef struct {
    int target, least, most; /* frames */
    int rate, calm;          /* frames played since it last ran out */
} AudioReserve;
void audio_reserve_start(AudioReserve* r, int rate);
/* It ran out; the game was gone for so long. Over a quarter of a second is
   not a hiccup (the window was dragged, the computer slept). */
void audio_reserve_ran_dry(AudioReserve* r, int gone_ms);
void audio_reserve_played(AudioReserve* r, int frames);

/* Sound that runs out fades away from its last sample, and what comes after
   the gap fades in: a sudden stop or start is a click. Stereo. */
enum { AUDIO_FADE_FRAMES = 256 };
void audio_fade_out(int16_t out[AUDIO_FADE_FRAMES * 2], int left, int right);
/* `done` is how much of the fade was applied already; returns it afterwards. */
int audio_fade_in(int16_t* samples, int frames, int done);

/* Whether the queue is so far behind (over 4x the target, e.g. after the
   game stalled) that new sound should be dropped to catch up. */
int audio_sync_should_drop(int queued, int target);

#ifdef __cplusplus
}
#endif
#endif
