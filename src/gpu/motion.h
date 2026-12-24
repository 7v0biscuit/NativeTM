/* Where every corner of a frame was one game step earlier. */
#ifndef NATIVETM_GPU_MOTION_H
#define NATIVETM_GPU_MOTION_H

#include "predict.h"

#ifdef __cplusplus
extern "C" {
#endif

/* How much is known of a corner's past. */
enum {
    MOTION_NONE,   /* nothing: it stays where it is */
    MOTION_SCREEN, /* its place on the screen */
    MOTION_SPACE   /* its place and depth */
};

typedef struct {
    uint8_t how[3];
    int32_t x[3], y[3]; /* 1/16 pixels, unrounded; a rectangle's in [0] */
    float z[3];
    float z_now[3]; /* its depth now, which a corner without a point borrows */
    /* How far from its real place it was last shown, in 1/16 pixels: the
       prediction was that much out. It goes away over the next step, instead
       of all at once, which would show as a jolt. */
    float off_x[3], off_y[3];
    uint8_t sure[3]; /* 2: from its counterpart; 1: from the scenery's movement */
    int match; /* its counterpart in the earlier frame, or -1 */
} PredMotion;

/* The scenery's movement: (x*z, y*z, z, 1) of a corner now to (x*z, y*z, z)
   of the same one a step earlier, in pixels. */
typedef struct {
    int ok;
    double m[3][4];
} PredCamera;

/* A finished frame's shapes, their motion and the camera's. */
typedef struct {
    const PredShape* shapes;
    const PredMotion* motion; /* NULL: unknown */
    int count;
    PredCamera camera;
} PredFrame;

/* The first game works out most of its ground's corners itself, so their depth
   isn't known. Where the known corners of a texture lie on one flat surface,
   the others get the depth it has there, and count as points of it. */
void motion_flat_ground(PredShape* shapes, int n);

/* Finds the motion of each of cur's nc shapes since prev. Shapes made of model
   points are told apart by them; the rest pair by texture and nearness. What
   has just come into view moves as the scenery does. shown: how many steps
   ahead prev was last drawn (0 to 1), or below 0 when it was shown as it is. */
void motion_find(const PredFrame* prev, const PredShape* cur, int nc, float shown, PredMotion* out, PredCamera* camera);

/* cur carried t game steps (0 to 1) along its motion, from where it was shown. */
void motion_move(const PredShape* cur, const PredMotion* m, float t, PredShape* out);

#ifdef __cplusplus
}
#endif

#endif
