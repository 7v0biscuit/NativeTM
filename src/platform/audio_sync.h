/* Keeping the sound queue near a target length. The game makes sound at the
   console's rate while the sound card plays at its own clock; the two drift
   apart. Rather than dropping whole frames of sound when the queue runs long
   (an audible click), playback speed is nudged by at most half a percent. */
#ifndef NATIVETM_AUDIO_SYNC_H
#define NATIVETM_AUDIO_SYNC_H

#ifdef __cplusplus
extern "C" {
#endif

/* Playback speed for a queue holding `queued` frames when `target` is
   wanted: 1.0 on target, up to 1.005 when long, down to 0.995 when short. */
float audio_sync_ratio(int queued, int target);

/* Frames of silence to queue before new sound: enough to reach the target when
   the queue has (nearly) run dry, else 0. */
int audio_sync_silence(int queued, int target);

/* Whether the queue is so far behind (over 4x the target, e.g. after the
   game stalled) that new sound should be dropped to catch up. */
int audio_sync_should_drop(int queued, int target);

#ifdef __cplusplus
}
#endif
#endif
