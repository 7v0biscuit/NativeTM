/* Vulkan GPU backend. Draws at `scale` times the PlayStation's resolution
   (1-8) into VRAM kept on the graphics card. */
#ifndef NATIVETM_VK_RENDERER_H
#define NATIVETM_VK_RENDERER_H

#include <stdint.h>

#include "backend.h"

#ifdef __cplusplus
extern "C" {
#endif

/* vram is the front end's 1x copy (gpu_vram()). Returns NULL when Vulkan or a
   suitable device is unavailable, or scale is outside 1-8. true_colour keeps
   8-bit colour instead of rounding to the console's 5 bits. */
GpuBackend* vk_renderer_create(uint16_t* vram, int scale, int true_colour);
void vk_renderer_destroy(GpuBackend* backend);
const char* vk_renderer_device_name(GpuBackend* backend);
/* The graphics card stopped answering (a driver reset or update, an unplugged
   card): make a new renderer. */
int vk_renderer_lost(GpuBackend* backend);
/* Copies a rectangle of the scaled image (scaled pixels) into a picture for
   the window and sends off everything drawn so far, waiting for none of it. */
int vk_renderer_show(GpuBackend* backend, int x, int y, int w, int h, GpuShown* out);
/* Anti-aliasing: with 2, the picture vk_renderer_show makes is half the size
   of the area asked for, each pixel the average of a 2x2 block. 1: as drawn. */
void vk_renderer_set_supersample(GpuBackend* backend, int n);
/* The device a window needs to draw such a picture. -1 when it can't show any. */
typedef struct {
    void *instance, *physical, *device;
    uint32_t queue_family;
} VkSharedDevice;
int vk_renderer_shared_device(GpuBackend* backend, VkSharedDevice* out);
/* Tests: the picture last shown, and how often the game waited for the card. */
int vk_renderer_read_shown(GpuBackend* backend, uint8_t* bgra);
int vk_renderer_waits(GpuBackend* backend);
/* Tests: be lost after this many more submits. */
void vk_renderer_lose_after(GpuBackend* backend, int submits);
/* Copies a rectangle of the scaled VRAM image (scaled pixels) into `rgba`,
   4 bytes per pixel, rows packed. Returns 0, or -1 when it does not fit the
   read-back buffer or the device fails. For full-resolution frame dumps. */
int vk_renderer_read_scaled(GpuBackend* backend, int x, int y, int w, int h, uint8_t* rgba);
/* The same with blue first, for showing: up to 640x512 console pixels at once. */
int vk_renderer_read_picture(GpuBackend* backend, int x, int y, int w, int h, uint8_t* bgra);

#ifdef __cplusplus
}
#endif

#endif
