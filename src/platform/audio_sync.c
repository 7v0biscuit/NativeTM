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

int audio_sync_silence(int queued, int target) { return queued < target / 4 ? target - queued : 0; }
