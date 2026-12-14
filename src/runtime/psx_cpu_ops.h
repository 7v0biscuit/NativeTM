/* Instruction semantics shared by recompiled code and the reference interpreter. */
#ifndef NATIVETM_PSX_CPU_OPS_H
#define NATIVETM_PSX_CPU_OPS_H

#include "psx_runtime.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline void rt_div(CPUContext* ctx, uint32_t a, uint32_t b) {
    int32_t n = (int32_t)a, d = (int32_t)b;
    if (d == 0) {
        ctx->lo = n < 0 ? 1u : 0xFFFFFFFFu;
        ctx->hi = a;
    } else if (a == 0x80000000u && d == -1) {
        ctx->lo = 0x80000000u;
        ctx->hi = 0;
    } else {
        ctx->lo = (uint32_t)(n / d);
        ctx->hi = (uint32_t)(n % d);
    }
}

static inline void rt_divu(CPUContext* ctx, uint32_t a, uint32_t b) {
    if (b == 0) {
        ctx->lo = 0xFFFFFFFFu;
        ctx->hi = a;
    } else {
        ctx->lo = a / b;
        ctx->hi = a % b;
    }
}

static inline void rt_mult(CPUContext* ctx, uint32_t a, uint32_t b) {
    int64_t p = (int64_t)(int32_t)a * (int64_t)(int32_t)b;
    ctx->lo = (uint32_t)p;
    ctx->hi = (uint32_t)((uint64_t)p >> 32);
}

static inline void rt_multu(CPUContext* ctx, uint32_t a, uint32_t b) {
    uint64_t p = (uint64_t)a * (uint64_t)b;
    ctx->lo = (uint32_t)p;
    ctx->hi = (uint32_t)(p >> 32);
}

/* Unaligned word access (little-endian). Each returns the new register value. */
static inline uint32_t rt_lwl(uint32_t rt, uint32_t addr) {
    uint32_t shift = (addr & 3) * 8;
    uint32_t word = mem_read32(addr & ~3u);
    return (rt & (0x00FFFFFFu >> shift)) | (word << (24 - shift));
}

static inline uint32_t rt_lwr(uint32_t rt, uint32_t addr) {
    uint32_t shift = (addr & 3) * 8;
    uint32_t word = mem_read32(addr & ~3u);
    return (rt & ~(0xFFFFFFFFu >> shift)) | (word >> shift);
}

static inline void rt_swl(uint32_t rt, uint32_t addr) {
    uint32_t shift = (addr & 3) * 8;
    uint32_t aligned = addr & ~3u;
    uint32_t word = mem_read32(aligned);
    mem_write32(aligned, (word & ~(0xFFFFFFFFu >> (24 - shift))) | (rt >> (24 - shift)));
}

static inline void rt_swr(uint32_t rt, uint32_t addr) {
    uint32_t shift = (addr & 3) * 8;
    uint32_t aligned = addr & ~3u;
    uint32_t word = mem_read32(aligned);
    mem_write32(aligned, (word & ~(0xFFFFFFFFu << shift)) | (rt << shift));
}

#ifdef __cplusplus
}
#endif

#endif
