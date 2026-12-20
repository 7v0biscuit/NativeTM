/* Turning the displayed part of VRAM into an image, and saving it. */
#ifndef NATIVETM_GPU_FRAME_H
#define NATIVETM_GPU_FRAME_H

#include <stdint.h>

#include "gpu.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Largest frame: 640x480 RGB. */
#define GPU_FRAME_MAX_BYTES (640 * 480 * 3)

/* Writes the displayed area as 8-bit RGB (black when the display is off).
   Returns 0 on success. */
int gpu_frame_rgb(uint8_t* out, int* width, int* height);
/* The same for a given area of VRAM (e.g. one player's half). */
int gpu_frame_rgb_area(GpuDisplay d, uint8_t* out, int* width, int* height);
/* Writes a 24-bit BMP. Returns 0 on success. */
int bmp_write(const char* path, const uint8_t* rgb, int width, int height);
/* Creates a folder and any missing parents. Returns 0 on success. */
int make_dirs(const char* path);

#ifdef __cplusplus
}
#endif

#endif
