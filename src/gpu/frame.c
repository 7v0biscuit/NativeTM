/* Converts the displayed part of VRAM to RGB. */
#include <string.h>

#include "frame.h"
#include "gpu.h"

int gpu_frame_rgb(uint8_t* out, int* width, int* height) { return gpu_frame_rgb_area(gpu_display(), out, width, height); }

int gpu_frame_rgb_area(GpuDisplay d, uint8_t* out, int* width, int* height) {
    const uint16_t* vram = gpu_vram();
    *width = d.width;
    *height = d.height;
    if (!d.enabled) {
        memset(out, 0, (size_t)d.width * (size_t)d.height * 3);
        return 0;
    }
    for (int y = 0; y < d.height; ++y) {
        const uint16_t* row = vram + ((d.y + y) & (GPU_VRAM_HEIGHT - 1)) * GPU_VRAM_WIDTH;
        uint8_t* o = out + (size_t)y * (size_t)d.width * 3;
        for (int x = 0; x < d.width; ++x, o += 3) {
            if (d.depth24) {
                /* Three bytes per pixel, packed across 16-bit VRAM words. */
                int byte = d.x * 2 + x * 3;
                for (int c = 0; c < 3; ++c, ++byte) {
                    uint16_t w = row[(byte / 2) & (GPU_VRAM_WIDTH - 1)];
                    o[c] = (uint8_t)((byte & 1) ? w >> 8 : w);
                }
            } else {
                uint16_t p = row[(d.x + x) & (GPU_VRAM_WIDTH - 1)];
                int r = p & 31, g = (p >> 5) & 31, b = (p >> 10) & 31;
                o[0] = (uint8_t)((r << 3) | (r >> 2));
                o[1] = (uint8_t)((g << 3) | (g >> 2));
                o[2] = (uint8_t)((b << 3) | (b >> 2));
            }
        }
    }
    return 0;
}
