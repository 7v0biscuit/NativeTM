/* Unrounded screen positions of vertices the GTE projected.

   When a game stores a projected screen position (SXY0-2) to memory with
   SWC2, the position the GTE computed before rounding is remembered here,
   keyed by the word's physical address. The GPU looks it up when that word
   arrives by DMA as part of a drawing command; if the game has changed the
   word since, the stored value no longer matches and is ignored. Some games
   project each point once into a table and load it from there with LWC2 for
   every polygon: the position is kept through that too. */
#include <string.h>

#include "gpu.h"
#include "psx_runtime.h"
#include "show.h"

#define PRECISE_SLOTS 65536 /* power of two; games keep drawing commands in well over 100 KB */

typedef struct {
    uint32_t addr; /* physical address + 1; 0 = empty */
    uint32_t word;
    int32_t x16, y16;
    int precise; /* x16/y16 are the word unrounded; if not, it is a clamped one */
    uint32_t point; /* the model point it is of, 0 when unknown */
    float depth;
    int32_t middle16; /* the x it was projected around */
} PreciseSlot;

static PreciseSlot s_slots[PRECISE_SLOTS];

/* The same by the word itself, for games that copy it about as a number. */
#define COPY_SLOTS 16384 /* power of two, and how many projections back counts as recent */
typedef struct {
    uint32_t word, when; /* when = 0: empty */
    GpuProjected at;
} CopySlot;
static CopySlot s_copies[COPY_SLOTS];
static uint32_t s_projections;

static uint32_t copy_slot_of(uint32_t word) { return word * 2654435761u >> 18; }

static uint32_t slot_of(uint32_t phys) { return (phys >> 2) & (PRECISE_SLOTS - 1); }

/* Positions read with MFC2 and not yet stored: the last few only. */
#define PENDING 4
typedef struct {
    uint32_t word;
    int32_t x16, y16;
    int precise;
    uint32_t point;
    float depth;
    int32_t middle16;
} Pending;
static Pending s_pending[PENDING];
static int s_pending_next;
int g_precise_pending;

void rt_precise_reset(void) {
    memset(s_slots, 0, sizeof(s_slots));
    memset(s_copies, 0, sizeof(s_copies));
    s_projections = 0;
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

/* Tables are in RAM or in the scratchpad, drawing commands in RAM. */
static int tracked(uint32_t phys) { return phys < mem_ram_size() || (phys >= 0x1F800000u && phys < 0x1F800400u); }

static void remember(uint32_t word, int32_t x16, int32_t y16, int precise, uint32_t point, float depth, int32_t middle16) {
    CopySlot* c = &s_copies[copy_slot_of(word)];
    const GpuProjected at = {x16, y16, precise, point, depth, middle16};
    if (++s_projections == 0) s_projections = 1;
    c->word = word;
    c->when = s_projections;
    c->at = at;
}

static void record(uint32_t phys, uint32_t word, int32_t x16, int32_t y16, int precise, uint32_t point, float depth, int32_t middle16) {
    PreciseSlot* s = &s_slots[slot_of(phys)];
    s->addr = phys + 1;
    s->word = word;
    s->x16 = x16;
    s->y16 = y16;
    s->precise = precise;
    s->point = point;
    s->depth = depth;
    s->middle16 = middle16;
    remember(word, x16, y16, precise, point, depth, middle16);
}

/* The GTE's OFX, in sixteenths. */
static int32_t middle_of(const CPUContext* ctx) { return (int32_t)ctx->gte.ctrl[24] >> 12; }

int rt_copied_lookup(uint32_t word, GpuProjected* out) {
    const CopySlot* c = &s_copies[copy_slot_of(word)];
    if (!c->when || c->word != word || s_projections - c->when >= COPY_SLOTS) return 0;
    *out = c->at;
    return 1;
}

void rt_swc2(CPUContext* ctx, int reg, uint32_t addr) {
    uint32_t value = rt_mfc2(ctx, reg);
    mem_write32(addr, value);
    int slot = reg == 15 ? 2 : reg - 12; /* SXYP reads as SXY2 */
    if (slot < 0 || slot > 2) return;
    int32_t x16 = 0, y16 = 0;
    float depth = 0.0f;
    const uint32_t point = gte_point(&ctx->gte, slot, &depth, &x16, &y16);
    const int precise = gte_precise_sxy(&ctx->gte, slot, &x16, &y16);
    const uint32_t phys = addr & 0x1FFFFFFCu;
    if (!tracked(phys)) return;
    record(phys, value, x16, y16, precise, point, depth, middle_of(ctx));
}

void rt_lwc2(CPUContext* ctx, int reg, uint32_t addr) {
    const uint32_t value = mem_read32(addr), phys = addr & 0x1FFFFFFCu;
    rt_mtc2(ctx, reg, value);
    if (reg < 12 || reg > 15 || !tracked(phys)) return;
    const PreciseSlot* s = &s_slots[slot_of(phys)];
    if (s->addr != phys + 1 || s->word != value || (!s->precise && !s->point)) return;
    gte_restore_point(&ctx->gte, reg == 15 ? 2 : reg - 12, s->precise, s->x16, s->y16, s->point, s->depth);
}

void rt_precise_note_read(CPUContext* ctx, int reg, uint32_t value) {
    Pending* p = &s_pending[s_pending_next];
    s_pending_next = (s_pending_next + 1) % PENDING;
    p->word = value;
    p->x16 = p->y16 = 0;
    p->depth = 0.0f;
    p->point = gte_point(&ctx->gte, reg == 15 ? 2 : reg - 12, &p->depth, &p->x16, &p->y16);
    p->precise = gte_precise_sxy(&ctx->gte, reg == 15 ? 2 : reg - 12, &p->x16, &p->y16);
    p->middle16 = middle_of(ctx);
    remember(value, p->x16, p->y16, p->precise, p->point, p->depth, p->middle16);
    if (g_precise_pending < PENDING) ++g_precise_pending;
}

void rt_precise_note_write(uint32_t addr, uint32_t value) {
    const uint32_t phys = addr & 0x1FFFFFFCu;
    if (!tracked(phys)) return;
    for (int i = 0; i < g_precise_pending; ++i) {
        const Pending* p = &s_pending[i];
        if (p->word == value) {
            record(phys, value, p->x16, p->y16, p->precise, p->point, p->depth, p->middle16);
            return;
        }
    }
}

uint32_t rt_point_lookup(uint32_t addr, uint32_t word, float* depth, int32_t* x16, int32_t* y16) {
    const uint32_t phys = addr & (mem_ram_size() - 4);
    const PreciseSlot* s = &s_slots[slot_of(phys)];
    if (s->addr != phys + 1 || s->word != word || !s->point) return 0;
    *depth = s->depth;
    *x16 = s->x16;
    *y16 = s->y16;
    return s->point;
}

int rt_vertex_middle(uint32_t addr, uint32_t word, int32_t* middle16) {
    const uint32_t phys = addr & (mem_ram_size() - 4);
    const PreciseSlot* s = &s_slots[slot_of(phys)];
    if (s->addr != phys + 1 || s->word != word) return 0;
    *middle16 = s->middle16;
    return 1;
}

int rt_vertex_from_gte(uint32_t addr, uint32_t word) {
    uint32_t phys = addr & (mem_ram_size() - 4);
    const PreciseSlot* s = &s_slots[slot_of(phys)];
    return s->addr == phys + 1 && s->word == word;
}
