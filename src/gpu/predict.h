/* Frame blending: in-between pictures for screens faster than the game.

   A game frame is everything drawn between two changes of the displayed
   area. Each shape of the newest frame is matched with the previous frame's
   (motion.h). Pictures are shown one game step late: each is drawn with every
   shape at its moment between where it was in the previous frame and where it
   is in the newest, so only places the game really drew are ever shown. */
#ifndef NATIVETM_GPU_PREDICT_H
#define NATIVETM_GPU_PREDICT_H

#include <stdint.h>

#include "backend.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { PRED_TRI, PRED_RECT, PRED_LINE, PRED_FILL };

typedef struct {
    uint8_t kind;
    GpuDrawState s;
    GpuVertex v[3];  /* triangle: 3, line: 2, rectangle: v[0] (colour, texcoord) */
    int x, y, w, h;  /* rectangle and fill */
    uint16_t colour; /* fill */
} PredShape;

/* Shapes that moved further than this in one game step jumped (a cut). */
#define PRED_MAX_STEP_PX 48

/* ---- the GPU front end's side ----------------------------------------- */

/* Turns smoothing on (drawing is recorded from then on) or off. */
void gpu_predict_enable(int on);
int gpu_predict_enabled(void);
/* Once per console refresh, before the frame is shown. */
void gpu_predict_vblank(void);
/* The game step: console refreshes between its last two frames (1 to 8). */
int gpu_predict_step(void);
/* How far from the previous frame to the newest (0 to 1) picture k of
   `count` this refresh is. */
float gpu_predict_t(int k, int count);
/* The same, for a picture `within` (0-1) of the way through the refresh. */
float gpu_predict_at(float within);
/* Draws the shown area with the newest frame's shapes t of the way from the
   previous frame (0) to the newest (1): 0 when drawn (read the picture, then
   call gpu_predict_end), -1 when there is nothing to blend and the newest
   frame stands as it is. */
int gpu_predict_begin(float t);
void gpu_predict_end(void);

/* Used by the front end: the displayed area's start changed (a new frame),
   and the backend under the recording layer. */
void gpu_predict_flip(void);
GpuBackend* gpu_predict_real(GpuBackend* b);

#ifdef __cplusplus
}
#endif

#endif
