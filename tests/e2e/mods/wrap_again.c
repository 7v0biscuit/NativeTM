/* A second mod on the function wrap_entry.c changes. Files stack in name
   order, so wrap_entry.c wraps this one, which wraps the game's. */
#include "recomp.h"

void func_80010000(CPUContext* ctx) {
    static int calls;
    if (calls++ == 0) rt_log_once("wrap_again ran for %08X", 0x80010000u);
    original_func_80010000(ctx);
}
