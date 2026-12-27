/* Unrounded screen positions of vertices the GTE projected.

   When a game stores a projected screen position (SXY0-2) to memory with
   SWC2, the position the GTE computed before rounding is remembered here,
   keyed by the word's physical address. The GPU looks it up when that word
   arrives by DMA as part of a drawing command; if the game has changed the
   word since, the stored value no longer matches and is ignored. Some games
   project each point once into a table and load it from there with LWC2 for
   every polygon: the position is kept through that too. */
#include <math.h>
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
#define COPY_SETS 16384 /* power of two */
#define COPY_WAYS 8     /* words that can share a set, so that a busy frame loses none */
#define COPY_RECENT 65536 /* how many projections back still counts: more than a frame's, stored and read */
typedef struct {
    uint32_t word, when; /* when = 0: empty */
    GpuProjected at;
} CopySlot;
static CopySlot s_copies[COPY_SETS][COPY_WAYS];
static uint32_t s_projections;

/* Screen positions are near one another: mixed twice, or they share few sets. */
static CopySlot* copies_of(uint32_t word) {
    uint32_t h = word * 2654435761u;
    h = (h ^ h >> 15) * 2246822519u;
    return s_copies[h >> 18];
}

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
    CopySlot *set = copies_of(word), *c = &set[0]; /* its own place, or the oldest one's */
    for (int i = 0; i < COPY_WAYS; ++i) {
        if (set[i].when && set[i].word == word) {
            c = &set[i];
            break;
        }
        if (set[i].when < c->when) c = &set[i];
    }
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
    const CopySlot* set = copies_of(word);
    for (int i = 0; i < COPY_WAYS; ++i)
        if (set[i].when && set[i].word == word) {
            if (s_projections - set[i].when >= COPY_RECENT) return 0;
            *out = set[i].at;
            return 1;
        }
    return 0;
}

/* The corner a projected word in memory is, by its place or as a copy. */
static int corner_at(uint32_t addr, GpuProjected* out) {
    const uint32_t word = mem_read32(addr), phys = addr & (mem_ram_size() - 4);
    const PreciseSlot* s = &s_slots[slot_of(phys)];
    if (s->addr == phys + 1 && s->word == word && s->point) {
        const GpuProjected p = {s->x16, s->y16, s->precise, s->point, s->depth, s->middle16};
        *out = p;
        return 1;
    }
    return rt_copied_lookup(word, out) && out->point;
}

static int half_way(uint32_t a, uint32_t b, uint32_t mid) {
    for (int k = 0; k < 32; k += 16) {
        const int off = ((int16_t)(a >> k) + (int16_t)(b >> k)) / 2 - (int16_t)(mid >> k);
        if (off < -2 || off > 2) return 0;
    }
    return 1;
}

static GpuProjected between(const GpuProjected* a, const GpuProjected* b) {
    const double za = a->depth, zb = b->depth, all = za + zb;
    GpuProjected m;
    m.x16 = (int32_t)floor((a->x16 * za + b->x16 * zb) / all + 0.5);
    m.y16 = (int32_t)floor((a->y16 * za + b->y16 * zb) / all + 0.5);
    m.precise = 1;
    m.point = (((a->point + b->point) * 16777619u) ^ (a->point ^ b->point)) | 0x80000000u;
    m.depth = (float)(all / 2.0);
    m.middle16 = a->middle16;
    return m;
}

void rt_halved(uint32_t corners, uint32_t middles) {
    static const uint8_t k_sides[4][2] = {{0, 2}, {1, 0}, {1, 3}, {3, 2}};
    GpuProjected at[4], mid[4];
    uint32_t word[4];
    for (uint32_t i = 0; i < 4; ++i) {
        const uint32_t from = mem_read32(corners + i * 4);
        if (!tracked(from & 0x1FFFFFFCu) || !corner_at(from, &at[i])) return;
        word[i] = mem_read32(from);
    }
    for (uint32_t i = 0; i < 4; ++i) {
        const int a = k_sides[i][0], b = k_sides[i][1];
        const uint32_t made = mem_read32(middles + i * 4);
        mid[i] = between(&at[a], &at[b]);
        if (half_way(word[a], word[b], made)) remember(made, mid[i].x16, mid[i].y16, 1, mid[i].point, mid[i].depth, mid[i].middle16);
    }
    const uint32_t made = mem_read32(middles + 16);
    if (half_way(mem_read32(middles), mem_read32(middles + 8), made)) {
        const GpuProjected c = between(&mid[0], &mid[2]);
        remember(made, c.x16, c.y16, 1, c.point, c.depth, c.middle16);
    }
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
