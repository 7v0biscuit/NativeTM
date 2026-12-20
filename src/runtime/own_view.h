/* Online own view: during a split-screen match each player sees only their
   own half of the picture, which the 3D maths chip has squashed to hold a
   whole view (see docs/design/2026-12-20-online-own-view-design.md). */
#ifndef NATIVETM_OWN_VIEW_H
#define NATIVETM_OWN_VIEW_H

#include "gpu.h"
#include "psx_runtime.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 1 when the game has a split view and it is up now (read from memory). */
int own_view_active(const RecompOnlineView* v);
/* The part of display d that player (1 or 2) sees: the top or left half for
   controller 1, bottom or right for 2. Movies (24-bit), a blank display and
   split 0 come back whole. */
GpuDisplay own_view_area(GpuDisplay d, uint32_t split, int player);

#ifdef __cplusplus
}
#endif
#endif
