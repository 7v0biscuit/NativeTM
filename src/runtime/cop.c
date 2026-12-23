#include "psx_runtime.h"
#include "show.h"

uint32_t rt_mfc0(CPUContext* ctx, int reg) { return ctx->cop0[reg & 31]; }
void rt_mtc0(CPUContext* ctx, int reg, uint32_t value) { ctx->cop0[reg & 31] = value; }

/* Return from exception: pop the 3-level interrupt-enable/kernel-mode stack in SR. */
void rt_rfe(CPUContext* ctx) {
    uint32_t sr = ctx->cop0[12];
    ctx->cop0[12] = (sr & ~0xFu) | ((sr >> 2) & 0xFu);
}

uint32_t rt_mfc2(CPUContext* ctx, int reg) {
    const uint32_t v = gte_read_data(&ctx->gte, reg);
    if (reg >= 12 && reg <= 15) rt_precise_note_read(ctx, reg, v);
    return v;
}
void rt_mtc2(CPUContext* ctx, int reg, uint32_t value) { gte_write_data(&ctx->gte, reg, value); }
uint32_t rt_cfc2(CPUContext* ctx, int reg) { return gte_read_ctrl(&ctx->gte, reg); }
void rt_ctc2(CPUContext* ctx, int reg, uint32_t value) { gte_write_ctrl(&ctx->gte, reg, value); }
void rt_gte_command(CPUContext* ctx, uint32_t raw) {
    if (g_show_watch) show_note(&ctx->gte, raw);
    gte_command(&ctx->gte, raw);
}
