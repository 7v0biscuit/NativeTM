/* PlayStation GPU front end: VRAM, state, and the GP0/GP1 command ports. */
#ifndef NATIVETM_GPU_H
#define NATIVETM_GPU_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GPU_VRAM_WIDTH 1024
#define GPU_VRAM_HEIGHT 512

typedef struct GpuBackend GpuBackend;

typedef struct {
    int x, y;          /* top-left of the displayed area in VRAM */
    int width, height; /* in pixels */
    int depth24;       /* 24-bit colour (movies) instead of 15-bit */
    int enabled;
} GpuDisplay;

/* backend may be NULL: drawing commands are then decoded but not drawn. */
void gpu_init(GpuBackend* backend);
void gpu_reset(void);
/* Carries on with another backend mid-game: it is given all of VRAM as the 1x
   copy has it. */
void gpu_replace_backend(GpuBackend* backend);
GpuBackend* gpu_backend(void); /* the backend passed to gpu_init */
/* Brings the 1x VRAM copy up to date from the backend for a region (wrapping
   at the edges), e.g. before saving a frame. */
void gpu_sync_vram(int x, int y, int w, int h);
void gpu_gp0_write(uint32_t word);
/* A GP0 word read from main RAM at physical address `addr` (by DMA). */
void gpu_gp0_write_from(uint32_t word, uint32_t addr);
#define GPU_NO_ADDR 0xFFFFFFFFu
/* Optional hook giving the unrounded position (1/16 pixel, before the draw
   offset) of a vertex word stored at `addr`. Returns 0 when it has none. */
typedef int (*GpuPreciseLookup)(uint32_t addr, uint32_t word, int32_t* x16, int32_t* y16);
void gpu_set_precise_lookup(GpuPreciseLookup fn);
/* Optional hook, for frame smoothing: the model point a vertex word stored at
   addr is the projection of (0: none), its depth and unrounded position. */
typedef uint32_t (*GpuPointLookup)(uint32_t addr, uint32_t word, float* depth, int32_t* x16, int32_t* y16);
void gpu_set_point_lookup(GpuPointLookup fn);
/* Whether a vertex word read from addr is a screen position the GTE
   projected (1) or one the game made itself (0). */
typedef int (*GpuFrom3dLookup)(uint32_t addr, uint32_t word);
/* Widescreen: narrows everything not projected by the GTE by 3/4 around the
   middle of the display (NULL turns it off). */
void gpu_set_widescreen_2d(GpuFrom3dLookup fn);
/* Split view (own view online): while the drawing area is half the display
   (mode 1: half its height, 2: half its width), what the game draws flat is
   moved halfway toward the nearer edge of that area, so it keeps its size
   once the half is stretched to the full picture. 0 or NULL turns it off. */
void gpu_set_split_2d(int mode, GpuFrom3dLookup fn);
/* Some games copy projected positions about as plain numbers. `copied` finds a
   recent projection to exactly the screen position in word; from_gte is the
   test above. A shape's corners found this way count as projected when another
   of its corners is known to be, or when all of them are found: one flat corner
   may well be where some point is, but hardly a whole flat shape. */
typedef struct GpuProjected {
    int32_t x16, y16;
    int precise;    /* x16/y16 are word unrounded, not a position further out */
    uint32_t point; /* 0: unknown */
    float depth;
    int32_t middle16; /* the x it was projected around */
} GpuProjected;
typedef int (*GpuCopiedLookup)(uint32_t word, GpuProjected* out);
/* The x, in sixteenths, that a vertex word read from addr was projected
   around. Returns 0 when that isn't known. */
typedef int (*GpuMiddleLookup)(uint32_t addr, uint32_t word, int32_t* middle16);
/* Draw textures in perspective where the depth of every corner is known
   (gpu_set_point_lookup), instead of evenly over the screen as the console does. */
void gpu_set_true_textures(int on);
/* Smooth textures (hardware renderers): blend the four nearest texels instead
   of showing the nearest one, as the console did. Off by default. */
void gpu_set_smooth_textures(int on);
int gpu_smooth_textures(void);
void gpu_set_copied_lookup(GpuFrom3dLookup from_gte, GpuCopiedLookup copied, GpuMiddleLookup middle);
void gpu_gp1_write(uint32_t word);
uint32_t gpu_read(void);   /* GPUREAD */
uint32_t gpu_status(void); /* GPUSTAT */
uint16_t* gpu_vram(void);  /* 1024x512, row-major */
/* Puts a picture into VRAM, as an upload by the game would. */
void gpu_put(int x, int y, int w, int h, const uint16_t* pixels);
GpuDisplay gpu_display(void);

#ifdef __cplusplus
}
#endif

#endif
