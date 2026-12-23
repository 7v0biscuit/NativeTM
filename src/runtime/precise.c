/* Unrounded screen positions of vertices the GTE projected.

   When a game stores a projected screen position (SXY0-2) to memory with
   SWC2, the position the GTE computed before rounding is remembered here,
   keyed by the word's physical address. The GPU looks it up when that word
   arrives by DMA as part of a drawing command; if the game has changed the
   word since, the stored value no longer matches and is ignored. */
#include <string.h>

#include "psx_runtime.h"
#include "show.h"

#define PRECISE_SLOTS 8192 /* power of two */

typedef struct {
    uint32_t addr; /* physical address + 1; 0 = empty */
    uint32_t word;
    int32_t x16, y16;
    int precise; /* x16/y16 hold an unrounded position */
} PreciseSlot;

static PreciseSlot s_slots[PRECISE_SLOTS];

static uint32_t slot_of(uint32_t phys) { return (phys >> 2) & (PRECISE_SLOTS - 1); }

/* Positions read with MFC2 and not yet stored: the last few only. */
#define PENDING 4
typedef struct {
    uint32_t word;
    int32_t x16, y16;
    int precise;
} Pending;
static Pending s_pending[PENDING];
static int s_pending_next;
int g_precise_pending;

void rt_precise_reset(void) {
    memset(s_slots, 0, sizeof(s_slots));
    memset(s_pending, 0, sizeof(s_pending));
    s_pending_next = 0;
    g_precise_pending = 0;
}

int rt_precise_lookup(uint32_t addr, uint32_t word, int32_t* x16, int32_t* y16) {
    if (show_exact(addr, x16, y16)) return 1;
    uint32_t phys = addr & (mem_ram_size() - 4);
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
    if (phys >= mem_ram_size()) return;
    PreciseSlot* s = &s_slots[slot_of(phys)];
    s->addr = phys + 1;
    s->word = value;
    s->x16 = x16;
    s->y16 = y16;
    s->precise = precise;
}

static void record(uint32_t phys, uint32_t word, int32_t x16, int32_t y16, int precise) {
    PreciseSlot* s = &s_slots[slot_of(phys)];
    s->addr = phys + 1;
    s->word = word;
    s->x16 = x16;
    s->y16 = y16;
    s->precise = precise;
}

void rt_precise_note_read(CPUContext* ctx, int reg, uint32_t value) {
    Pending* p = &s_pending[s_pending_next];
    s_pending_next = (s_pending_next + 1) % PENDING;
    p->word = value;
    p->x16 = p->y16 = 0;
    p->precise = gte_precise_sxy(&ctx->gte, reg == 15 ? 2 : reg - 12, &p->x16, &p->y16);
    if (g_precise_pending < PENDING) ++g_precise_pending;
}

void rt_precise_note_write(uint32_t addr, uint32_t value) {
    const uint32_t phys = addr & 0x1FFFFFFCu;
    if (phys >= mem_ram_size()) return;
    for (int i = 0; i < g_precise_pending; ++i) {
        const Pending* p = &s_pending[i];
        if (p->word == value) {
            record(phys, value, p->x16, p->y16, p->precise);
            return;
        }
    }
}

int rt_vertex_from_gte(uint32_t addr, uint32_t word) {
    uint32_t phys = addr & (mem_ram_size() - 4);
    const PreciseSlot* s = &s_slots[slot_of(phys)];
    return s->addr == phys + 1 && s->word == word;
}
