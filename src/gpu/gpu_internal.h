/* State shared by the GPU front-end source files. */
#ifndef NATIVETM_GPU_INTERNAL_H
#define NATIVETM_GPU_INTERNAL_H

#include "gpu.h"

typedef struct {
    GpuBackend* backend;
    /* GP0 environment */
    uint16_t texpage;        /* E1 bits 0-13 */
    uint32_t texwindow;      /* E2 bits 0-19 */
    int area_x0, area_y0, area_x1, area_y1;
    int offset_x, offset_y;
    int set_mask, check_mask;
    /* GP1 display */
    int display_x, display_y;
    uint32_t display_mode;   /* GP1(08) bits 0-6 */
    int display_disabled;
    int dma_direction;
    int irq;
    /* command assembly */
    uint32_t cmd[16];
    uint32_t cmd_addr[16]; /* where each word came from, or GPU_NO_ADDR */
    int cmd_len, cmd_need;
    int polyline;            /* inside a polyline packet */
    /* CPU -> VRAM transfer in progress */
    int upload_active, upload_x, upload_y, upload_w, upload_h, upload_i;
    /* VRAM -> CPU transfer in progress */
    int download_active, download_x, download_y, download_w, download_h, download_i;
} GpuState;

extern GpuState g_gpu;
extern uint16_t g_vram[GPU_VRAM_HEIGHT * GPU_VRAM_WIDTH];

void gpu_gp0_reset(void);
void gpu_gp0_word(uint32_t word, uint32_t addr);
uint32_t gpu_gp0_read(void);
/* Fills the 1x copy (wrapping at the edges), as GP0(02) does. */
void gpu_fill_1x(int x, int y, int w, int h, uint16_t colour);

#endif
