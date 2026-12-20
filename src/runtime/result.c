#include "result.h"

#include <string.h>

static RecompResultReader s_reader;

void rt_result_set_reader(const RecompResultReader* r) {
    if (r) s_reader = *r;
    else memset(&s_reader, 0, sizeof s_reader);
}

int rt_result_has_reader(void) {
    return s_reader.over_bytes != 0 &&
           (s_reader.winner_bytes != 0 || (s_reader.p1_bytes != 0 && s_reader.p2_bytes != 0));
}

static uint32_t read(uint32_t bytes, uint32_t addr) {
    if (bytes == 1) return mem_read8(addr);
    if (bytes == 2) return mem_read16(addr);
    return mem_read32(addr);
}

int rt_result_poll(void) {
    if (!rt_result_has_reader()) return RT_RESULT_NONE;
    if (read(s_reader.over_bytes, s_reader.over_addr) != s_reader.over_value) return RT_RESULT_NONE;
    if (s_reader.winner_bytes == 0) {
        const int p1 = read(s_reader.p1_bytes, s_reader.p1_addr) == s_reader.p1_value;
        const int p2 = read(s_reader.p2_bytes, s_reader.p2_addr) == s_reader.p2_value;
        return p1 && !p2 ? RT_RESULT_P1 : p2 && !p1 ? RT_RESULT_P2 : RT_RESULT_NONE;
    }
    const uint32_t w = read(s_reader.winner_bytes, s_reader.winner_addr);
    return w == 1 ? RT_RESULT_P1 : w == 2 ? RT_RESULT_P2 : RT_RESULT_NONE;
}
