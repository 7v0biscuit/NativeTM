#include "psx_runtime.h"

uint32_t rt_mfc0(CPUContext* ctx, int reg) { return ctx->cop0[reg & 31]; }
void rt_mtc0(CPUContext* ctx, int reg, uint32_t value) { ctx->cop0[reg & 31] = value; }

/* Return from exception: pop the 3-level interrupt-enable/kernel-mode stack in SR. */
void rt_rfe(CPUContext* ctx) {
    uint32_t sr = ctx->cop0[12];
    ctx->cop0[12] = (sr & ~0xFu) | ((sr >> 2) & 0xFu);
}

uint32_t rt_mfc2(CPUContext* ctx, int reg) { return ctx->gte_data[reg & 31]; }
void rt_mtc2(CPUContext* ctx, int reg, uint32_t value) { ctx->gte_data[reg & 31] = value; }
uint32_t rt_cfc2(CPUContext* ctx, int reg) { return ctx->gte_ctrl[reg & 31]; }
void rt_ctc2(CPUContext* ctx, int reg, uint32_t value) { ctx->gte_ctrl[reg & 31] = value; }

/* GTE math is not implemented yet: each command is reported once. */
void rt_gte_command(CPUContext* ctx, uint32_t raw) {
    (void)ctx;
    rt_log_once("GTE command %02X not implemented", raw & 0x3F);
}
