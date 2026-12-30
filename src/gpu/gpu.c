#include "texkey.h"
#include <string.h>

#include "backend.h"
#include "gpu_internal.h"
#include "predict.h"

GpuState g_gpu;
uint16_t g_vram[GPU_VRAM_HEIGHT * GPU_VRAM_WIDTH];

void gpu_init(GpuBackend* backend) {
    memset(g_vram, 0, sizeof(g_vram));
    g_gpu.backend = backend;
    gpu_reset();
}

void gpu_replace_backend(GpuBackend* backend) {
    g_gpu.backend = backend;
    if (backend->write) backend->write(backend->self, 0, 0, 1024, 512);
}

void gpu_reset(void) {
    GpuBackend* backend = g_gpu.backend;
    memset(&g_gpu, 0, sizeof(g_gpu));
    g_gpu.backend = backend;
    texkey_reset();
    g_gpu.display_disabled = 1;
    g_gpu.area_x1 = 0;
    g_gpu.area_y1 = 0;
    gpu_gp0_reset();
}

GpuBackend* gpu_backend(void) { return gpu_predict_real(g_gpu.backend); }

void gpu_sync_vram(int x, int y, int w, int h) {
    if (g_gpu.backend && g_gpu.backend->sync_read) g_gpu.backend->sync_read(g_gpu.backend->self, x, y, w, h);
}

uint16_t* gpu_vram(void) { return g_vram; }

void gpu_gp0_write(uint32_t word) { gpu_gp0_word(word, GPU_NO_ADDR); }
void gpu_gp0_write_from(uint32_t word, uint32_t addr) { gpu_gp0_word(word, addr & 0x7FFFFCu); }

uint32_t gpu_read(void) { return gpu_gp0_read(); }

void gpu_gp1_write(uint32_t word) {
    uint32_t v = word & 0x00FFFFFFu;
    switch (word >> 24) {
        case 0x00: gpu_reset(); break;
        case 0x01: gpu_gp0_reset(); break;
        case 0x02: g_gpu.irq = 0; break;
        case 0x03: g_gpu.display_disabled = (int)(v & 1); break;
        case 0x04: g_gpu.dma_direction = (int)(v & 3); break;
        case 0x05: {
            const int x = (int)(v & 0x3FF), y = (int)((v >> 10) & 0x1FF);
            const int moved = x != g_gpu.display_x || y != g_gpu.display_y;
            g_gpu.display_x = x;
            g_gpu.display_y = y;
            if (moved) gpu_predict_flip();
            break;
        }
        case 0x06: case 0x07: break; /* display ranges: not needed for output */
        case 0x08: g_gpu.display_mode = v & 0x7F; break;
        default: break;
    }
}

uint32_t gpu_status(void) {
    uint32_t m = g_gpu.display_mode;
    uint32_t s = g_gpu.texpage & 0x7FFu;
    s |= (uint32_t)g_gpu.set_mask << 11;
    s |= (uint32_t)g_gpu.check_mask << 12;
    s |= 1u << 13;                                  /* interlace field */
    s |= (uint32_t)((g_gpu.texpage >> 11) & 1) << 15;
    s |= ((m >> 6) & 1) << 16;
    s |= (m & 3) << 17;
    s |= ((m >> 2) & 1) << 19;
    s |= ((m >> 3) & 1) << 20;
    s |= ((m >> 4) & 1) << 21;
    s |= ((m >> 5) & 1) << 22;
    s |= (uint32_t)g_gpu.display_disabled << 23;
    s |= (uint32_t)g_gpu.irq << 24;
    s |= 1u << 26;                                  /* ready for commands */
    if (g_gpu.download_active) s |= 1u << 27;       /* ready to send VRAM */
    s |= 1u << 28;                                  /* ready for DMA blocks */
    s |= (uint32_t)g_gpu.dma_direction << 29;
    if (g_gpu.dma_direction) s |= 1u << 25;         /* DMA request */
    return s;
}

GpuDisplay gpu_display(void) {
    static const int widths[4] = {256, 320, 512, 640};
    uint32_t m = g_gpu.display_mode;
    GpuDisplay d;
    d.x = g_gpu.display_x;
    d.y = g_gpu.display_y;
    d.width = (m & 0x40) ? 368 : widths[m & 3];
    d.height = ((m & 0x04) && (m & 0x20)) ? 480 : 240;
    d.depth24 = (int)((m >> 4) & 1);
    d.enabled = !g_gpu.display_disabled;
    return d;
}
