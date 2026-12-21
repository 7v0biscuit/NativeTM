/* Frame pacing: keeps frames at a steady rate on a fixed grid of deadlines. */
#ifndef NATIVETM_PACER_H
#define NATIVETM_PACER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint64_t next_ns; /* the next frame's deadline; 0 before the first frame */
} FramePacer;

/* Called when a frame is finished at time now_ns: returns how long to wait
   before showing the next one. A frame that ran late gets no wait and the
   deadlines stay on their grid; after a long stall (more than 4 periods) the
   grid starts again from now. */
uint64_t pacer_wait_ns(FramePacer* p, uint64_t now_ns, uint64_t period_ns);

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
