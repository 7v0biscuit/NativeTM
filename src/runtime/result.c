#include "result.h"

#include <stdint.h>
#include <string.h>

static RecompResultReader s_reader;

static int s_last, s_held;
/* Both cars were in the match at once. Until then one may only be loading. */
static int s_started;

void rt_result_set_reader(const RecompResultReader* r) {
    if (r) s_reader = *r;
    else memset(&s_reader, 0, sizeof s_reader);
    s_last = RT_RESULT_NONE;
    s_held = 0;
    s_started = 0;
}

int rt_result_settle(int verdict) {
    if (verdict != s_last) {
        s_last = verdict;
        s_held = 0;
    }
    if (verdict == RT_RESULT_NONE) return RT_RESULT_NONE;
    if (s_held < RT_RESULT_HOLD) ++s_held;
    return s_held >= RT_RESULT_HOLD ? verdict : RT_RESULT_NONE;
}

int rt_result_has_reader(void) {
    return s_reader.over_bytes != 0 &&
           (s_reader.winner_bytes != 0 || (s_reader.p1_bytes != 0 && s_reader.p2_bytes != 0));
}

int rt_result_started(void) { return s_started; }

static uint32_t read(uint32_t bytes, uint32_t addr) {
    bytes &= 0xFF;
    if (bytes == 1) return mem_read8(addr);
    if (bytes == 2) return mem_read16(addr);
    return mem_read32(addr);
}

int rt_cond_holds(uint32_t bytes, uint32_t addr, uint32_t value) {
    const uint32_t size = bytes & 0xFF;
    const uint32_t raw = read(size, addr);
    int64_t a, b;
    if (bytes & RECOMP_COND_SIGNED) {
        const int shift = 32 - 8 * (int)size;
        a = (int32_t)(raw << shift) >> shift;
        b = (int32_t)(value << shift) >> shift;
    } else {
        a = raw;
        b = size == 4 ? value : value & ((1u << (8 * size)) - 1);
    }
    switch ((bytes >> RECOMP_COND_OP_SHIFT) & 0xF) {
    case RECOMP_COND_NE: return a != b;
    case RECOMP_COND_LT: return a < b;
    case RECOMP_COND_LE: return a <= b;
    case RECOMP_COND_GT: return a > b;
    case RECOMP_COND_GE: return a >= b;
    default: return a == b;
    }
}

int rt_result_poll(void) {
    if (!rt_result_has_reader()) return RT_RESULT_NONE;
    if (!rt_cond_holds(s_reader.over_bytes, s_reader.over_addr, s_reader.over_value)) return RT_RESULT_NONE;
    if (s_reader.winner_bytes == 0) {
        const int p1 = rt_cond_holds(s_reader.p1_bytes, s_reader.p1_addr, s_reader.p1_value);
        const int p2 = rt_cond_holds(s_reader.p2_bytes, s_reader.p2_addr, s_reader.p2_value);
        if (!p1 && !p2) s_started = 1;
        if (!s_started) return RT_RESULT_NONE;
        return p1 && !p2 ? RT_RESULT_P1 : p2 && !p1 ? RT_RESULT_P2 : RT_RESULT_NONE;
    }
    s_started = 1; /* a game that names the winner itself */
    const uint32_t w = read(s_reader.winner_bytes, s_reader.winner_addr);
    return w == 1 ? RT_RESULT_P1 : w == 2 ? RT_RESULT_P2 : RT_RESULT_NONE;
}
