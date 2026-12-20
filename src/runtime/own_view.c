#include "own_view.h"

static uint32_t read_value(uint32_t bytes, uint32_t addr) {
    if (bytes == 1) return mem_read8(addr);
    if (bytes == 2) return mem_read16(addr);
    return mem_read32(addr);
}

int own_view_active(const RecompOnlineView* v) {
    if (!v || (v->split != 1 && v->split != 2) || !v->when_bytes) return 0;
    return read_value(v->when_bytes, v->when_addr) == v->when_value;
}

GpuDisplay own_view_area(GpuDisplay d, uint32_t split, int player) {
    if (d.depth24 || !d.enabled || (split != 1 && split != 2) || (player != 1 && player != 2)) return d;
    if (split == 1) {
        d.height /= 2;
        if (player == 2) d.y += d.height;
    } else {
        d.width /= 2;
        if (player == 2) d.x += d.width;
    }
    return d;
}
