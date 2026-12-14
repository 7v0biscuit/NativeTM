/* Unrounded screen positions of vertices the GTE projected.

   When a game stores a projected screen position (SXY0-2) to memory with
   SWC2, the position the GTE computed before rounding is remembered here,
   keyed by the word's physical address. The GPU looks it up when that word
   arrives by DMA as part of a drawing command; if the game has changed the
   word since, the stored value no longer matches and is ignored. */
#include <string.h>

#include "psx_runtime.h"

#define PRECISE_SLOTS 8192 /* power of two */

typedef struct {
    uint32_t addr; /* physical address + 1; 0 = empty */
    uint32_t word;
    int32_t x16, y16;
    int precise; /* x16/y16 hold an unrounded position */
} PreciseSlot;

static PreciseSlot s_slots[PRECISE_SLOTS];

static uint32_t slot_of(uint32_t phys) { return (phys >> 2) & (PRECISE_SLOTS - 1); }

void rt_precise_reset(void) { memset(s_slots, 0, sizeof(s_slots)); }

int rt_precise_lookup(uint32_t addr, uint32_t word, int32_t* x16, int32_t* y16) {
    uint32_t phys = addr & 0x1FFFFCu;
    const PreciseSlot* s = &s_slots[slot_of(phys)];
    if (s->addr != phys + 1 || s->word != word || !s->precise) return 0;
    *x16 = s->x16;
    *y16 = s->y16;
    return 1;
}

void rt_swc2(CPUContext* ctx, int reg, uint32_t addr) {
    uint32_t value = rt_mfc2(ctx, reg);
    mem_write32(addr, value);
    int slot = reg == 15 ? 2 : reg - 12; /* SXYP reads as SXY2 */
    if (slot < 0 || slot > 2) return;
    int32_t x16 = 0, y16 = 0;
    int precise = gte_precise_sxy(&ctx->gte, slot, &x16, &y16);
    /* Only RAM is tracked; that is where DMA reads drawing commands from. */
    uint32_t phys = addr & 0x1FFFFFFCu;
    if (phys >= 0x200000u) return;
    PreciseSlot* s = &s_slots[slot_of(phys)];
    s->addr = phys + 1;
    s->word = value;
    s->x16 = x16;
    s->y16 = y16;
    s->precise = precise;
}

int rt_vertex_from_gte(uint32_t addr, uint32_t word) {
    uint32_t phys = addr & 0x1FFFFCu;
    const PreciseSlot* s = &s_slots[slot_of(phys)];
    return s->addr == phys + 1 && s->word == word;
}
