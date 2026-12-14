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

#ifdef __cplusplus
}
#endif

#endif
