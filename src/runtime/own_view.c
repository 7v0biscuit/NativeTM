#include "own_view.h"


int own_view_active(const RecompOnlineView* v) {
    if (!v || (v->split != 1 && v->split != 2) || !v->when_bytes) return 0;
    return rt_cond_holds(v->when_bytes, v->when_addr, v->when_value);
}

uint32_t own_view_split(const RecompOnlineView* v) {
    if (!v->other_bytes || !rt_cond_holds(v->other_bytes, v->other_addr, v->other_value)) return v->split;
    return v->split == 1 ? 2 : 1;
}

static int s_up, s_count;

void own_view_hold_reset(void) { s_up = 0; s_count = 0; }

int own_view_hold(int active) {
    /* s_count: frames in a row the condition has disagreed with s_up. */
    if (!!active == s_up) {
        s_count = 0;
    } else if (++s_count >= (s_up ? OWN_VIEW_HOLD_FRAMES : OWN_VIEW_RISE_FRAMES)) {
        s_up = !s_up;
        s_count = 0;
    }
    return s_up;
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
