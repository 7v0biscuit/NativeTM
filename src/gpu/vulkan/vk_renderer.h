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

#ifdef __cplusplus
}
#endif

#endif
