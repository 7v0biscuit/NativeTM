/* GP0: drawing and transfer commands. */
#include "gpu_internal.h"

void gpu_gp0_reset(void) {
    g_gpu.cmd_len = 0;
    g_gpu.cmd_need = 0;
    g_gpu.polyline = 0;
    g_gpu.upload_active = 0;
    g_gpu.download_active = 0;
}

uint32_t gpu_gp0_read(void) { return 0; }

void gpu_gp0_word(uint32_t word) {
    if ((word >> 24) == 0xE1) g_gpu.texpage = (uint16_t)(word & 0x3FFF);
}
