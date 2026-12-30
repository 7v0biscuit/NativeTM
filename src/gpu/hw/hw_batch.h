/* The half of a hardware renderer that does not depend on the graphics API:
   building vertices from PlayStation primitives, batching them, tracking
   which texture pages were drawn to, and splitting VRAM rectangles at the
   edges. A backend supplies the API calls through HwBatchOps. */
#ifndef NATIVETM_HW_BATCH_H
#define NATIVETM_HW_BATCH_H

#include <stdint.h>

#include "backend.h"

#ifdef __cplusplus
extern "C" {
#endif

#include "hw_layers.h"

/* Native-pixel rectangle inside VRAM (no wrapping). */
typedef struct { int x, y, w, h; } HwRect;

/* One vertex as the draw shader reads it (44 bytes). */
typedef struct {
    float x, y;      /* native pixels */
    uint8_t r, g, b, a;
    float u, v;      /* texel units */
    float near_by;   /* 1 at the corner nearest the eye, less further away; 1 without perspective */
    uint32_t tex;    /* texpage | clut << 16 */
    uint32_t window; /* E2 bits */
    uint32_t flags;  /* GpuDrawState flags | semi_mode << 8 | HW_* pass bits */
    uint32_t layer;  /* texture pack replacement: its layer + 1, or 0 */
} HwVertex;

/* Pass bits of a textured semi-transparent primitive (see draw.hlsl). */
#define HW_OPAQUE_PART (1u << 10) /* texels without bit 15 */
#define HW_SEMI_PART (1u << 11)   /* texels with bit 15, blended */

typedef struct {
    void* self;
    /* Draw vertices [first, first + count) with the native clip as scissor. */
    void (*draw)(void* self, uint32_t first, uint32_t count, const HwRect* clip);
    /* Copy native rectangles from VRAM to the texture the shaders sample.
       Pending vertices have already been drawn. */
    void (*copy_to_sample)(void* self, const HwRect* rects, uint32_t n);
    /* Vertex storage is full: submit everything, wait, and call
       hw_batch_reset so the storage can be reused. */
    void (*flush)(void* self);
    /* Optional: put a TEXPACK_SIZE square RGBA texture pack replacement in a
       layer of the replacement array. Pending vertices have been drawn.
       Returns 0, or -1 if it could not. */
    int (*upload_layer)(void* self, int layer, const uint8_t* rgba);
} HwBatchOps;

typedef struct {
    HwBatchOps ops;
    HwVertex* storage;
    uint32_t capacity, count, start;
    HwRect clip;          /* scissor of the pending vertices */
    int alone;            /* pending pass reads the pixels under it */
    uint32_t dirty_pages; /* 64x256 pages written since copied to the sample texture */
    HwLayers layers;      /* texture pack replacements in the array */
} HwBatch;

void hw_batch_init(HwBatch* b, HwVertex* storage, uint32_t capacity, HwBatchOps ops);
/* The replacement layer + 1 for a primitive drawn with this state, putting
   the texture pack's image in a layer first if needed; 0 when none. */
uint32_t hw_layer_for(HwBatch* b, const GpuDrawState* st);
/* Draws pending vertices; call before any other VRAM operation. */
void hw_emit(HwBatch* b);
/* After a submit has finished with the storage. */
void hw_batch_reset(HwBatch* b);
/* Records that a native rectangle (may wrap) of VRAM was written. */
void hw_mark_dirty(HwBatch* b, int x, int y, int w, int h);

void hw_triangle(HwBatch* b, const GpuDrawState* st, const GpuVertex v[3]);
void hw_rect(HwBatch* b, const GpuDrawState* st, int x, int y, int w, int h, const GpuVertex* tl);
void hw_line(HwBatch* b, const GpuDrawState* st, const GpuVertex v[2]);

/* Splits a rectangle that may run past the right/bottom edge of VRAM into up
   to four pieces inside it. Returns the count. */
int hw_split(int x, int y, int w, int h, HwRect out[4]);

/* A VRAM-to-VRAM copy cut where source or destination crosses an edge: each
   piece moves (sx, sy) -> (dx, dy), w x h, all inside VRAM. Backends copy
   every source piece to the sample texture first, then every piece to its
   destination, so overlapping copies move intact. Returns the count (<= 9). */
typedef struct { int sx, sy, dx, dy, w, h; } HwCopy;
int hw_copy_pieces(int sx, int sy, int dx, int dy, int w, int h, HwCopy out[9]);

#ifdef __cplusplus
}
#endif

#endif
