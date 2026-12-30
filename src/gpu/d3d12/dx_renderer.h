/* Direct3D 12 GPU backend (Windows). Draws at `scale` times the
   PlayStation's resolution (1-8) into VRAM kept on the graphics card. Same
   behaviour as the Vulkan backend. */
#ifndef NATIVETM_DX_RENDERER_H
#define NATIVETM_DX_RENDERER_H

#include <stdint.h>

#include "backend.h"

#ifdef __cplusplus
extern "C" {
#endif

/* vram is the front end's 1x copy (gpu_vram()). Returns NULL when Direct3D 12
   or a hardware adapter is unavailable, or scale is outside 1-8. Microsoft's
   software adapter (WARP) is used only when NATIVETM_D3D12_WARP=1. */
GpuBackend* dx_renderer_create(uint16_t* vram, int scale, int true_colour);
void dx_renderer_destroy(GpuBackend* backend);
/* Adapter name, UTF-8. */
const char* dx_renderer_device_name(GpuBackend* backend);
/* The graphics card stopped answering (a driver reset or update, an unplugged
   card): make a new renderer. */
int dx_renderer_lost(GpuBackend* backend);
/* The same on the window's device (an ID3D12Device* and its direct
   ID3D12CommandQueue*), so that it can draw what dx_renderer_show makes. */
GpuBackend* dx_renderer_create_on(void* device, void* queue, uint16_t* vram, int scale, int true_colour);
/* Copies a rectangle of the scaled image (scaled pixels) into a picture for
   the window and sends off everything drawn so far, waiting for none of it.
   Say so with dx_renderer_window_drew once the window has drawn it. */
int dx_renderer_show(GpuBackend* backend, int x, int y, int w, int h, GpuShown* out);
/* Anti-aliasing: with 2, the picture dx_renderer_show makes is half the size
   of the area asked for, each pixel the average of a 2x2 block. 1: as drawn. */
void dx_renderer_set_supersample(GpuBackend* backend, int n);
void dx_renderer_window_drew(GpuBackend* backend);
/* Tests: the picture last shown, and how often the game waited for the card. */
int dx_renderer_read_shown(GpuBackend* backend, uint8_t* bgra);
int dx_renderer_waits(GpuBackend* backend);
/* Tests: be lost after this many more submits. */
void dx_renderer_lose_after(GpuBackend* backend, int submits);
/* Copies a rectangle of the scaled VRAM texture (scaled pixels) into `rgba`,
   4 bytes per pixel, rows packed. Returns 0, or -1 when it does not fit the
   read-back buffer or the device fails. */
int dx_renderer_read_scaled(GpuBackend* backend, int x, int y, int w, int h, uint8_t* rgba);
/* The same with blue first, for showing: up to 640x512 console pixels at once. */
int dx_renderer_read_picture(GpuBackend* backend, int x, int y, int w, int h, uint8_t* bgra);

#ifdef __cplusplus
}
#endif

#endif
