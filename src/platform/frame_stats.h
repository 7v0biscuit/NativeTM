/* How evenly pictures are shown: the time from each to the next. */
#ifndef NATIVETM_FRAME_STATS_H
#define NATIVETM_FRAME_STATS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { FRAME_STATS_STEP_US = 50, FRAME_STATS_STEPS = 4000 }; /* up to 200 ms */

typedef struct {
    uint32_t count[FRAME_STATS_STEPS + 1]; /* the last one holds everything longer */
    uint64_t total, last_ns, sum_ns;
} FrameStats;

/* A picture was shown at now_ns. */
void frame_stats_shown(FrameStats* s, uint64_t now_ns);
/* The time, in milliseconds, that `percent` of the pictures took at most. */
double frame_stats_ms(const FrameStats* s, double percent);
/* Pictures a second: on average, and over the slowest one in a hundred. */
double frame_stats_average_fps(const FrameStats* s);
double frame_stats_low_fps(const FrameStats* s);

#ifdef __cplusplus
}
#endif

#endif
