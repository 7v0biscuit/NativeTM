/* Frame pacing: keeps frames at a steady rate on a fixed grid of deadlines. */
#ifndef NATIVETM_PACER_H
#define NATIVETM_PACER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint64_t next_ns; /* the next frame's deadline; 0 before the first frame */
    int skipped;      /* pictures left out in a row */
} FramePacer;

/* Called when a frame is finished at time now_ns: returns how long to wait
   before showing the next one. A frame that ran late gets no wait and the
   deadlines stay on their grid; after a long stall (more than 4 periods, and
   more than PACER_STALL_NS) the grid starts again from now. */
enum { PACER_STALL_NS = 100000000 };
uint64_t pacer_wait_ns(FramePacer* p, uint64_t now_ns, uint64_t period_ns);

/* Called before drawing a picture: whether to leave it out because the last
   ones took too long, so that the game keeps its speed. Its turn then counts
   as over. One in every PACER_SKIP_MAX + 1 is always drawn. */
enum { PACER_SKIP_MAX = 11 };
int pacer_skip(FramePacer* p, uint64_t now_ns, uint64_t period_ns);

/* The pictures a screen running at `hz` shows during console refresh number
   `frame` (60 a second). Writes how far into the refresh each one falls (0 to
   just under 1) and returns how many there are; none is possible below 60 Hz.
   `at` holds up to PICTURES_MAX. Over a second they are exactly hz pictures,
   evenly spaced. */
enum { PICTURES_MAX = 9 };
int pacer_pictures(uint64_t frame, int hz, float at[PICTURES_MAX]);

/* Below 60 Hz: how long before the next picture the console refresh `frame`
   is over, or 0 when it shows one itself. */
uint64_t pacer_early_ns(uint64_t frame, int hz);

/* How long to wait until `early_ns` before the next picture. The deadlines
   stay as they are. */
uint64_t pacer_until_ns(const FramePacer* p, uint64_t now_ns, uint64_t early_ns);

/* Late input: after a frame is shown, how long to wait before reading the
   controllers so that the game's next frame, taking work_ns, finishes
   margin_ns before its deadline. 0 when there is no time to spare. */
uint64_t pacer_late_input_wait_ns(const FramePacer* p, uint64_t now_ns, uint64_t work_ns, uint64_t margin_ns);

/* How long the game's frames take: the slowest of the last WORK_SAMPLES. */
enum { WORK_SAMPLES = 32 };
typedef struct {
    uint64_t ns[WORK_SAMPLES];
    int count, next;
} WorkEstimate;
void work_add(WorkEstimate* e, uint64_t ns);
uint64_t work_estimate_ns(const WorkEstimate* e);

#ifdef __cplusplus
}
#endif

#endif
