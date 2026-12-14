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
