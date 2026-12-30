/* Interface between the GPU front end and a renderer (software, Vulkan, D3D12). */
#ifndef NATIVETM_GPU_BACKEND_H
#define NATIVETM_GPU_BACKEND_H

#include <stdint.h>

#include "gpu.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Positions are in 1/16 pixel units, already offset by the draw offset. */
typedef struct {
    int32_t x, y;
    uint8_t r, g, b;
    uint8_t u, v;
    float depth; /* 0: not known. For GPU_PERSPECTIVE */
    /* For frame smoothing only, renderers ignore it: the model point this
       corner is (0: none known) and its unrounded position. */
    uint32_t point;
    int32_t exact_x, exact_y;
} GpuVertex;

enum {
    GPU_TEXTURED = 1 << 0,
    GPU_RAW = 1 << 1,       /* texture colour not modulated */
    GPU_GOURAUD = 1 << 2,
    GPU_SEMI = 1 << 3,      /* semi-transparent */
    GPU_DITHER = 1 << 4,
    GPU_SET_MASK = 1 << 5,
    GPU_CHECK_MASK = 1 << 6,
    /* Texture coordinates follow the surface into the distance, by the depth
       of its corners, all known. The console spreads them evenly over the
       screen, which bends textures and makes them swim. */
    GPU_PERSPECTIVE = 1 << 7,
};

typedef struct {
    uint16_t texpage;   /* E1 bits: base x/y, semi mode, depth */
    uint16_t clut;      /* CLUT attribute: x/16 in bits 0-5, y in bits 6-14 */
    uint32_t texwindow; /* E2 bits 0-19 */
    int16_t clip_x0, clip_y0, clip_x1, clip_y1; /* draw area, inclusive */
    uint8_t flags;
    uint8_t semi_mode;  /* 0: B/2+F/2, 1: B+F, 2: B-F, 3: B+F/4 */
} GpuDrawState;

struct GpuBackend {
    void* self;
    void (*triangle)(void* self, const GpuDrawState* s, const GpuVertex v[3]);
    /* Rectangles and sprites; tl carries colour and the top-left texcoord. */
    void (*rect)(void* self, const GpuDrawState* s, int x, int y, int w, int h, const GpuVertex* tl);
    void (*line)(void* self, const GpuDrawState* s, const GpuVertex v[2]);
    /* VRAM operations the front end has already applied to its 1x copy. A GPU
       backend mirrors them; the software renderer draws into that copy, so it
       can leave them empty. */
    void (*fill)(void* self, int x, int y, int w, int h, uint16_t colour);
    void (*copy)(void* self, int sx, int sy, int dx, int dy, int w, int h);
    void (*write)(void* self, int x, int y, int w, int h);
    /* Called before the CPU reads VRAM: bring the 1x copy up to date. */
    void (*sync_read)(void* self, int x, int y, int w, int h);
    /* Frame smoothing: keep an area of VRAM aside, then put it back exactly
       (a predicted frame is drawn over it in between). The front end keeps
       its 1x copy itself. Optional: without them there is no smoothing. */
    void (*save_region)(void* self, int x, int y, int w, int h);
    void (*restore_region)(void* self, int x, int y, int w, int h);
};

/* A picture that stays on the graphics card, ready for the window to draw.
   `image` is a VkImage or an ID3D12Resource*, 8-bit BGRA. It is the same one
   from picture to picture until `serial` changes; the one before it stays
   valid until the change after that. */
typedef struct {
    uint64_t image;
    int w, h;
    uint32_t serial;
} GpuShown;

/* Software renderer drawing straight into the front end's 1x VRAM. */
GpuBackend* soft_renderer_create(uint16_t* vram);

#ifdef __cplusplus
}
#endif

#endif
