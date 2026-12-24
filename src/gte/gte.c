/* GTE registers and their read/write quirks. The commands are in gte_ops.c. */
#include "gte.h"
#include "gte_internal.h"

static uint32_t sext16(uint32_t v) { return (uint32_t)(int32_t)(int16_t)(uint16_t)v; }

/* ORGB/IRGB read: each IR as 5 bits, IR/0x80 saturated to 0..0x1F. */
static uint32_t orgb(const Gte* g) {
    uint32_t out = 0;
    for (int i = 0; i < 3; ++i) {
        int32_t v = (int16_t)(uint16_t)g->data[9 + i] >> 7;
        if (v < 0) v = 0;
        if (v > 0x1F) v = 0x1F;
        out |= (uint32_t)v << (5 * i);
    }
    return out;
}

static uint32_t leading_sign_bits(uint32_t v) {
    if (v & 0x80000000u) v = ~v;
    uint32_t n = 0;
    while (n < 32 && !(v & (0x80000000u >> n))) ++n;
    return n;
}

uint32_t gte_read_data(const Gte* g, int reg) {
    reg &= 31;
    switch (reg) {
    case 1: case 3: case 5: case 8: case 9: case 10: case 11:
        return sext16(g->data[reg]);
    case 7: case 16: case 17: case 18: case 19:
        return g->data[reg] & 0xFFFFu;
    case 15:
        return g->data[14];
    case 28: case 29:
        return orgb(g);
    case 31:
        return leading_sign_bits(g->data[30]);
    default:
        return g->data[reg];
    }
}

void gte_write_data(Gte* g, int reg, uint32_t value) {
    reg &= 31;
    switch (reg) {
    case 15:
        g->data[12] = g->data[13];
        g->data[13] = g->data[14];
        g->data[14] = value;
        gte_precise_push(g, 0, 0, 0, 0, 0.0f);
        return;
    case 28:
        g->data[9] = (value & 0x1F) << 7;
        g->data[10] = ((value >> 5) & 0x1F) << 7;
        g->data[11] = ((value >> 10) & 0x1F) << 7;
        g->data[28] = value;
        return;
    case 29: case 31:
        return; /* read-only */
    default:
        g->data[reg] = value;
        if (reg >= 12 && reg <= 14) g->precise_valid[reg - 12] = 0;
        return;
    }
}

uint32_t gte_read_ctrl(const Gte* g, int reg) {
    reg &= 31;
    switch (reg) {
    case 4: case 12: case 20: case 26: case 27: case 29: case 30:
        return sext16(g->ctrl[reg]);
    default:
        return g->ctrl[reg];
    }
}

void gte_write_ctrl(Gte* g, int reg, uint32_t value) {
    reg &= 31;
    if (reg == 31) {
        value &= 0x7FFFF000u;
        if (value & GTE_FLAG_ERRORS) value |= 0x80000000u;
    }
    g->ctrl[reg] = value;
}

int gte_precise_sxy(const Gte* g, int i, int32_t* x16, int32_t* y16) {
    if (i < 0 || i > 2 || !g->precise_valid[i]) return 0;
    *x16 = g->precise_x16[i];
    *y16 = g->precise_y16[i];
    return 1;
}

void gte_restore_point(Gte* g, int i, int valid, int32_t x16, int32_t y16, uint32_t point, float depth) {
    if (i < 0 || i > 2) return;
    g->precise_x16[i] = x16;
    g->precise_y16[i] = y16;
    g->precise_valid[i] = (uint8_t)valid;
    g->point[i] = point;
    g->depth[i] = depth;
}

uint32_t gte_point(const Gte* g, int i, float* depth, int32_t* x16, int32_t* y16) {
    if (i < 0 || i > 2 || !g->point[i]) return 0;
    *depth = g->depth[i];
    *x16 = g->precise_x16[i];
    *y16 = g->precise_y16[i];
    return g->point[i];
}

void gte_precise_push(Gte* g, int valid, int32_t x16, int32_t y16, uint32_t point, float depth) {
    for (int i = 0; i < 2; ++i) {
        g->precise_x16[i] = g->precise_x16[i + 1];
        g->precise_y16[i] = g->precise_y16[i + 1];
        g->precise_valid[i] = g->precise_valid[i + 1];
        g->point[i] = g->point[i + 1];
        g->depth[i] = g->depth[i + 1];
    }
    g->precise_x16[2] = x16;
    g->precise_y16[2] = y16;
    g->precise_valid[2] = (uint8_t)valid;
    g->point[2] = point;
    g->depth[2] = depth;
}
