/* Frame smoothing: recording what each frame is made of and drawing it ahead. */
#include "predict.h"

#include <stdlib.h>
#include <string.h>

#include "gpu_internal.h"
#include "motion.h"

#define MAX_SHAPES 16384
#define MAX_TOUCH 64
/* Uploads into the picture this small can stay: Twisted Metal III, 4 and Small
   Brawl write two pixels into its corner every frame. A larger one is part of
   the picture, a movie say, and nothing is drawn over it. */
#define SMALL_TOUCH 16

typedef struct {
    PredShape* shapes;
    int n, cap;
    int overflow;
} ShapeList;

static struct {
    int on;
    GpuBackend* real;     /* the renderer under the recording layer */
    GpuBackend layer;     /* what the front end draws through */
    ShapeList cur, newest, prev;
    PredMotion *motion, *prev_motion; /* of newest's and of prev's shapes */
    int motion_cap, prev_motion_cap;
    int prev_motion_ok;
    PredCamera camera, prev_camera;
    int eased;            /* newest starts out away from its real place */
    int touch[MAX_TOUCH][4], touches; /* uploads and copies in the frame being drawn */
    int touch_overflow;
    GpuDisplay shown;     /* the area newest was shown in */
    int newest_ok;
    int since, step;
    int active;           /* a predicted frame is drawn */
    uint16_t* keep;       /* the 1x copy of the shown area while it is */
    size_t keep_cap;
} P;

static void add_shape(ShapeList* l, const PredShape* s) {
    if (l->n >= MAX_SHAPES) {
        l->overflow = 1;
        return;
    }
    if (l->n == l->cap) {
        const int cap = l->cap ? l->cap * 2 : 1024;
        PredShape* grown = (PredShape*)realloc(l->shapes, (size_t)cap * sizeof *grown);
        if (!grown) {
            l->overflow = 1;
            return;
        }
        l->shapes = grown;
        l->cap = cap;
    }
    l->shapes[l->n++] = *s;
}

static void layer_triangle(void* self, const GpuDrawState* s, const GpuVertex v[3]) {
    (void)self;
    PredShape p;
    memset(&p, 0, sizeof p);
    p.kind = PRED_TRI;
    p.s = *s;
    memcpy(p.v, v, 3 * sizeof *v);
    add_shape(&P.cur, &p);
    if (P.real->triangle) P.real->triangle(P.real->self, s, v);
}

static void layer_rect(void* self, const GpuDrawState* s, int x, int y, int w, int h, const GpuVertex* tl) {
    (void)self;
    PredShape p;
    memset(&p, 0, sizeof p);
    p.kind = PRED_RECT;
    p.s = *s;
    p.v[0] = *tl;
    p.x = x;
    p.y = y;
    p.w = w;
    p.h = h;
    add_shape(&P.cur, &p);
    if (P.real->rect) P.real->rect(P.real->self, s, x, y, w, h, tl);
}

static void layer_line(void* self, const GpuDrawState* s, const GpuVertex v[2]) {
    (void)self;
    PredShape p;
    memset(&p, 0, sizeof p);
    p.kind = PRED_LINE;
    p.s = *s;
    memcpy(p.v, v, 2 * sizeof *v);
    add_shape(&P.cur, &p);
    if (P.real->line) P.real->line(P.real->self, s, v);
}

static void layer_fill(void* self, int x, int y, int w, int h, uint16_t colour) {
    (void)self;
    PredShape p;
    memset(&p, 0, sizeof p);
    p.kind = PRED_FILL;
    p.x = x;
    p.y = y;
    p.w = w;
    p.h = h;
    p.colour = colour;
    /* A fill isn't clipped by the draw area: its own rectangle is its area. */
    p.s.clip_x0 = (int16_t)x;
    p.s.clip_y0 = (int16_t)y;
    p.s.clip_x1 = (int16_t)(x + w - 1);
    p.s.clip_y1 = (int16_t)(y + h - 1);
    add_shape(&P.cur, &p);
    if (P.real->fill) P.real->fill(P.real->self, x, y, w, h, colour);
}

static void touched(int x, int y, int w, int h) {
    if (P.touches >= MAX_TOUCH) {
        P.touch_overflow = 1;
        return;
    }
    P.touch[P.touches][0] = x;
    P.touch[P.touches][1] = y;
    P.touch[P.touches][2] = w;
    P.touch[P.touches][3] = h;
    ++P.touches;
}

static void layer_copy(void* self, int sx, int sy, int dx, int dy, int w, int h) {
    (void)self;
    touched(dx, dy, w, h);
    if (P.real->copy) P.real->copy(P.real->self, sx, sy, dx, dy, w, h);
}

static void layer_write(void* self, int x, int y, int w, int h) {
    (void)self;
    touched(x, y, w, h);
    if (P.real->write) P.real->write(P.real->self, x, y, w, h);
}

static void layer_sync_read(void* self, int x, int y, int w, int h) {
    (void)self;
    if (P.real->sync_read) P.real->sync_read(P.real->self, x, y, w, h);
}

GpuBackend* gpu_predict_real(GpuBackend* b) { return b && b == &P.layer ? P.real : b; }

/* Moves a shape by (dx, dy) pixels: frames are kept relative to the picture
   they are shown in, since double-buffered games draw each frame elsewhere. */
static void shift(PredShape* s, int dx, int dy) {
    for (int i = 0; i < 3; ++i) {
        s->v[i].x += dx * 16;
        s->v[i].y += dy * 16;
        s->v[i].exact_x += dx * 16;
        s->v[i].exact_y += dy * 16;
    }
    s->x += dx;
    s->y += dy;
    s->s.clip_x0 = (int16_t)(s->s.clip_x0 + dx);
    s->s.clip_x1 = (int16_t)(s->s.clip_x1 + dx);
    s->s.clip_y0 = (int16_t)(s->s.clip_y0 + dy);
    s->s.clip_y1 = (int16_t)(s->s.clip_y1 + dy);
}

static void clear_frames(void) {
    P.cur.n = P.newest.n = P.prev.n = 0;
    P.cur.overflow = P.newest.overflow = P.prev.overflow = 0;
    P.touches = 0;
    P.touch_overflow = 0;
    P.newest_ok = 0;
    P.prev_motion_ok = 0;
    P.eased = 0;
    P.since = 0;
    P.step = 1;
}

void gpu_predict_enable(int on) {
    if (P.active) gpu_predict_end();
    GpuBackend* real = gpu_predict_real(g_gpu.backend);
    if (on && real) {
        P.real = real;
        memset(&P.layer, 0, sizeof P.layer);
        P.layer.self = &P;
        P.layer.triangle = layer_triangle;
        P.layer.rect = layer_rect;
        P.layer.line = layer_line;
        P.layer.fill = layer_fill;
        P.layer.copy = layer_copy;
        P.layer.write = layer_write;
        P.layer.sync_read = layer_sync_read;
        g_gpu.backend = &P.layer;
        P.on = 1;
    } else {
        g_gpu.backend = real;
        P.on = 0;
    }
    clear_frames();
}

int gpu_predict_enabled(void) { return P.on; }

static int overlaps(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh) {
    return ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah;
}

void gpu_predict_flip(void) {
    if (!P.on) return;
    const GpuDisplay d = gpu_display();
    /* The frame just drawn is what the new area shows: keep the shapes drawn
       into it, after the previous frame's. */
    const int resized = d.width != P.shown.width || d.height != P.shown.height;
    const float shown = P.newest_ok ? (float)P.since / (float)P.step : -1.0f;
    ShapeList old = P.prev;
    P.prev = P.newest;
    P.newest = old;
    PredMotion* old_motion = P.prev_motion;
    const int old_cap = P.prev_motion_cap;
    P.prev_motion = P.motion;
    P.prev_motion_cap = P.motion_cap;
    P.prev_motion_ok = P.newest_ok;
    P.prev_camera = P.camera;
    P.motion = old_motion;
    P.motion_cap = old_cap;
    if (resized) P.prev.n = 0;
    P.newest.n = 0;
    P.newest.overflow = P.cur.overflow;
    for (int i = 0; i < P.cur.n; ++i) {
        const PredShape* s = &P.cur.shapes[i];
        if (overlaps(s->s.clip_x0, s->s.clip_y0, s->s.clip_x1 - s->s.clip_x0 + 1, s->s.clip_y1 - s->s.clip_y0 + 1, d.x,
                     d.y, d.width, d.height)) {
            PredShape rel = *s;
            shift(&rel, -d.x, -d.y);
            add_shape(&P.newest, &rel);
        }
    }
    int ok = !P.newest.overflow && !P.prev.overflow && !P.touch_overflow && d.enabled && !d.depth24 &&
             d.x + d.width <= GPU_VRAM_WIDTH && d.y + d.height <= GPU_VRAM_HEIGHT;
    int touched_px = 0;
    for (int i = 0; ok && i < P.touches; ++i)
        if (overlaps(P.touch[i][0], P.touch[i][1], P.touch[i][2], P.touch[i][3], d.x, d.y, d.width, d.height))
            touched_px += P.touch[i][2] * P.touch[i][3];
    if (touched_px > SMALL_TOUCH) ok = 0;
    P.newest_ok = ok;
    P.shown = d;
    P.cur.n = 0;
    P.cur.overflow = 0;
    P.touches = 0;
    P.touch_overflow = 0;
    if (P.motion_cap < P.newest.n) {
        PredMotion* grown = (PredMotion*)realloc(P.motion, (size_t)P.newest.n * sizeof *grown);
        if (!grown) {
            P.newest_ok = 0;
        } else {
            P.motion = grown;
            P.motion_cap = P.newest.n;
        }
    }
    P.eased = 0;
    if (P.newest_ok) {
        const PredFrame before = {P.prev.shapes, P.prev_motion_ok ? P.prev_motion : NULL, P.prev.n, P.prev_camera};
        motion_flat_ground(P.newest.shapes, P.newest.n);
        motion_find(&before, P.newest.shapes, P.newest.n, shown, P.motion, &P.camera);
        for (int i = 0; i < P.newest.n && !P.eased; ++i)
            for (int c = 0; c < 3; ++c) P.eased |= P.motion[i].off_x[c] != 0.0f || P.motion[i].off_y[c] != 0.0f;
    }
    P.step = P.since < 1 ? 1 : P.since > 8 ? 8 : P.since;
    P.since = 0;
}

void gpu_predict_vblank(void) {
    if (P.since < 1000) ++P.since;
}

int gpu_predict_step(void) { return P.step; }

float gpu_predict_t(int k, int count) {
    return gpu_predict_at((float)k / (float)(count < 1 ? 1 : count));
}

float gpu_predict_at(float within) {
    const float t = ((float)(P.since - 1) + within) / (float)P.step;
    return t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
}

static void replay(const PredShape* s) {
    GpuBackend* b = P.real;
    switch (s->kind) {
        case PRED_TRI:
            if (b->triangle) b->triangle(b->self, &s->s, s->v);
            break;
        case PRED_RECT:
            if (b->rect) b->rect(b->self, &s->s, s->x, s->y, s->w, s->h, &s->v[0]);
            break;
        case PRED_LINE:
            if (b->line) b->line(b->self, &s->s, s->v);
            break;
        default:
            gpu_fill_1x(s->x, s->y, s->w, s->h, s->colour);
            if (b->fill) b->fill(b->self, s->x, s->y, s->w, s->h, s->colour);
            break;
    }
}

int gpu_predict_begin(float t) {
    if (!P.on || P.active || !P.newest_ok || P.newest.n == 0 || P.prev.n == 0) return -1;
    if (t < 0.0f || (t == 0.0f && !P.eased)) return -1; /* the real picture is it */
    if (!P.real->save_region || !P.real->restore_region) return -1;
    const GpuDisplay d = gpu_display();
    if (d.x != P.shown.x || d.y != P.shown.y || d.width != P.shown.width || d.height != P.shown.height) return -1;
    const size_t need = (size_t)d.width * (size_t)d.height;
    if (P.keep_cap < need) {
        uint16_t* grown = (uint16_t*)realloc(P.keep, need * sizeof *grown);
        if (!grown) return -1;
        P.keep = grown;
        P.keep_cap = need;
    }
    /* The 1x copy goes aside as it is. A hardware renderer brings it up to
       date when something reads it, so there is nothing to wait for here. */
    for (int y = 0; y < d.height; ++y)
        memcpy(P.keep + (size_t)y * (size_t)d.width, &g_vram[(d.y + y) * GPU_VRAM_WIDTH + d.x],
               (size_t)d.width * sizeof *P.keep);
    P.real->save_region(P.real->self, d.x, d.y, d.width, d.height);
    P.active = 1;
    for (int i = 0; i < P.newest.n; ++i) {
        PredShape moved;
        motion_move(&P.newest.shapes[i], &P.motion[i], t, &moved);
        shift(&moved, d.x, d.y);
        replay(&moved);
    }
    return 0;
}

void gpu_predict_end(void) {
    if (!P.active) return;
    const GpuDisplay d = P.shown;
    P.real->restore_region(P.real->self, d.x, d.y, d.width, d.height);
    for (int y = 0; y < d.height; ++y)
        memcpy(&g_vram[(d.y + y) * GPU_VRAM_WIDTH + d.x], P.keep + (size_t)y * (size_t)d.width,
               (size_t)d.width * sizeof *P.keep);
    P.active = 0;
}
