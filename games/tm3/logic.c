/* Twisted Metal III: corrections that keep the game logic right at 60
   updates a second (--game-logic 60). Built in under any player mods; does
   nothing at the original pace.

   The game runs 30 updates a second, waiting for two screen refreshes
   between updates, and its logic moves things by fixed amounts per update.
   At 60 the wait is one refresh. Cars then keep half of each update's
   change to their movement, counters that step once per update keep every
   other step, and objects other than cars (pickups, projectiles, effects)
   update on every other tick, so they keep the original pace exactly.

   Every number here is an address or a record offset in the USA program
   (the [game] program hash in config.toml); another release drops this file. */
#include "recomp.h"

#define REFRESHES 0x8007E9D8u /* screen refreshes since the last update */
#define FRAME 0x800895A8u     /* counts updates */

static int at_60(void) { return rt_logic_rate() == 60u; }
static int odd_tick(void) { return (mem_read32(FRAME) & 1u) != 0; }
static int is_car(uint32_t a) { return a >= 0x80010000u && a < 0x801F0000u; }

/* One slot per car record, so carried remainders stay with their car. */
#define SLOTS 8
static uint32_t slot_keys[SLOTS];
static int slot_of(uint32_t car) {
    int s = 0;
    while (s < SLOTS - 1 && slot_keys[s] && slot_keys[s] != car) ++s;
    slot_keys[s] = car;
    return s;
}

/* Half of d, with the remainder carried so nothing is lost to rounding. */
static int32_t half(int32_t d, int32_t* left) {
    int32_t t = d + *left;
    int32_t q = t >= 0 ? t / 2 : -((-t + 1) / 2);
    *left = t - q * 2;
    return q;
}

/* Waits until enough refreshes have passed for the next update. One more
   refresh counted up front makes it wait one instead of two. Five game-wide
   counters that step once per update keep every other step. */
void func_8003E084(CPUContext* ctx) {
    static uint32_t last[5];
    static int seen;
    static const uint32_t COUNTERS[5] = {0x800D1B50u, 0x800D1B68u, 0x800D1B6Cu, 0x800D1B80u, 0x800D1B84u};
    if (at_60()) mem_write32(REFRESHES, mem_read32(REFRESHES) + 1u);
    original_func_8003E084(ctx);
    if (!at_60()) return;
    for (int i = 0; i < 5; ++i) {
        uint32_t v = mem_read32(COUNTERS[i]);
        if (seen && v == last[i] + 1u && odd_tick()) { v = last[i]; mem_write32(COUNTERS[i], v); }
        last[i] = v;
    }
    seen = 1;
}

/* Car record values that change smoothly (positions, headings, speeds, the
   turbo meter at +0xFEC):
   word and halfword offsets, and which halfwords are angles that wrap. */
static const uint16_t W32[] = {0x60, 0x6c, 0xb0, 0xbc, 0xfc, 0x100, 0x10c, 0x14c, 0x150, 0x15c, 0x614, 0x618, 0x61c, 0x620, 0x624, 0x628, 0x62c, 0x630, 0x634, 0x640, 0x648, 0x6b0, 0x6b8, 0x720, 0x728, 0x790, 0x798, 0x800, 0x808, 0x870, 0x878, 0x8e0, 0x8e8, 0x950, 0x958, 0xa90, 0xac0, 0xb20, 0xb50, 0xbb0, 0xfcc, 0xfd0, 0xfec};
static const uint16_t H16[] = {0x610, 0x9d0, 0x9e8, 0xa00, 0xa18, 0xa30, 0xa48, 0xa60, 0xa78, 0xaa8, 0xad8, 0xaf0, 0xb08, 0xb38, 0xb68, 0xb80, 0xb98, 0xbc8, 0xbe0, 0xbf8, 0xc10, 0xc28, 0xc40, 0xc58, 0x50, 0x52, 0x54, 0x5e, 0x6a, 0xa0, 0xa2, 0xa4, 0xac, 0xae, 0xba, 0x10a, 0x15a, 0x600, 0x602, 0x604, 0x606, 0x608, 0x60a, 0x60c, 0x60e, 0x63c, 0x63e, 0x644, 0x646, 0x64e, 0x650, 0x656, 0x658, 0x660, 0x662, 0x69a, 0x6ac, 0x6ae, 0x6b4, 0x6b6, 0x6be, 0x6c0, 0x6c6, 0x6c8, 0x6d0, 0x6d2, 0x70a, 0x71c, 0x71e, 0x724, 0x726, 0x72e, 0x730, 0x736, 0x738, 0x73a, 0x740, 0x742, 0x77a, 0x78c, 0x78e, 0x794, 0x796, 0x79c, 0x79e, 0x7a0, 0x7a6, 0x7a8, 0x7b0, 0x7b2, 0x7ea, 0x7fc, 0x7fe, 0x804, 0x806, 0x80c, 0x80e, 0x810, 0x816, 0x818, 0x81a, 0x81c, 0x81e, 0x822, 0x86c, 0x86e, 0x874, 0x876, 0x87e, 0x880, 0x886, 0x888, 0x88a, 0x88c, 0x88e, 0x892, 0x8dc, 0x8de, 0x8e4, 0x8e6, 0x8ec, 0x8ee, 0x8f0, 0x8f6, 0x8f8, 0x8fa, 0x8fc, 0x8fe, 0x902, 0x94c, 0x94e, 0x954, 0x956, 0x95c, 0x95e, 0x960, 0x966, 0x968, 0x96a, 0x96e, 0x972, 0x9cc, 0x9ce, 0x9e4, 0x9e6, 0x9fc, 0x9fe, 0xa14, 0xa16, 0xa2c, 0xa44, 0xa5c, 0xa74, 0xa76, 0xa8c, 0xa8e, 0xaa4, 0xaa6, 0xabc, 0xabe, 0xad4, 0xad6, 0xaec, 0xaee, 0xb04, 0xb06, 0xb1c, 0xb1e, 0xb34, 0xb36, 0xb4c, 0xb4e, 0xb64, 0xb66, 0xb7c, 0xb7e, 0xb94, 0xb96, 0xbac, 0xbae, 0xbc4, 0xbc6, 0xbdc, 0xbde, 0xbf4, 0xbf6, 0xc0c, 0xc0e, 0xc24, 0xc26, 0xc3c, 0xc3e, 0xc54, 0xc56};
static const uint8_t ANG[] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
#define NW (sizeof W32 / sizeof W32[0])
#define NH (sizeof H16 / sizeof H16[0])
static int32_t left_w[SLOTS][NW];
static int32_t left_h[SLOTS][NH];

/* Runs a car's movement or speed routine, then keeps half of the change it
   made to each smooth value. Big jumps (respawns, teleports) stay whole. */
static void halve_changes(CPUContext* ctx, void (*fn)(CPUContext*)) {
    const uint32_t car = ctx->r[4];
    if (!at_60() || !is_car(car)) { fn(ctx); return; }
    const int s = slot_of(car);
    int32_t ow[NW];
    int16_t oh[NH];
    for (unsigned i = 0; i < NW; ++i) ow[i] = (int32_t)mem_read32(car + W32[i]);
    for (unsigned i = 0; i < NH; ++i) oh[i] = (int16_t)mem_read16(car + H16[i]);
    fn(ctx);
    for (unsigned i = 0; i < NW; ++i) {
        const int32_t d = (int32_t)mem_read32(car + W32[i]) - ow[i];
        if (d > 200000 || d < -200000) continue;
        mem_write32(car + W32[i], (uint32_t)(ow[i] + half(d, &left_w[s][i])));
    }
    for (unsigned i = 0; i < NH; ++i) {
        int32_t d = (int16_t)mem_read16(car + H16[i]) - oh[i];
        if (ANG[i]) d = (int16_t)(uint16_t)d;
        else if (d > 3000 || d < -3000) continue;
        mem_write16(car + H16[i], (uint16_t)(oh[i] + half(d, &left_h[s][i])));
    }
}
void func_8001F948(CPUContext* ctx) { halve_changes(ctx, original_func_8001F948); }
/* 0x8001A390 also sets each car's 0 to 3 cycle (+0xD08) from the update
   count. At 60 it is set from the count at the original pace instead, half
   the update count, so it still goes through all four values at the
   original pace. */
void func_8001A390(CPUContext* ctx) {
    const uint32_t car = ctx->r[4];
    halve_changes(ctx, original_func_8001A390);
    if (at_60() && is_car(car)) mem_write16(car + 0xD08u, (uint16_t)((mem_read32(FRAME) >> 1) & 3u));
}

/* A car's measured speed (+0xD40) is 60 times how far it moved in one
   update, so at 60 it reads half. The computer drivers steer by it. */
void func_8001A1C8(CPUContext* ctx) {
    const uint32_t car = ctx->r[4];
    const int ok = is_car(car);
    const int16_t before = ok ? (int16_t)mem_read16(car + 0xD40u) : 0;
    original_func_8001A1C8(ctx);
    if (!at_60() || !ok) return;
    const int16_t now = (int16_t)mem_read16(car + 0xD40u);
    if (now != before) {
        int32_t d = 2 * (int32_t)now;
        if (d > 32767) d = 32767;
        if (d < -32768) d = -32768;
        mem_write16(car + 0xD40u, (uint16_t)d);
    }
}

/* The per-car update. The gun reload (+0x100E) counts down once per update,
   so a newly set value N becomes 2N+1 (N+1 updates of wait become 2N+2).
   A refilling meter (+0xFF4, +2 a step) and three computer driver counters
   (+0xF5C, +0xF60, +0xF64) keep every other step.
   So do two countdowns started when a special is fired (+0x110E from 29 and
   +0x1128 from 59, set in 0x80018054), which ran out in half the time. */
void func_80018338(CPUContext* ctx) {
    static int32_t last_w[SLOTS][4];
    static int16_t last_special[SLOTS][2];
    static const uint16_t SPECIAL[2] = {0x110Eu, 0x1128u};
    static int seen[SLOTS];
    static const uint16_t STEPPED[4] = {0xFF4u, 0xF5Cu, 0xF60u, 0xF64u};
    const uint32_t car = ctx->r[4];
    const int ok = is_car(car);
    const int16_t gun_before = ok ? (int16_t)mem_read16(car + 0x100Eu) : 0;
    original_func_80018338(ctx);
    if (!at_60() || !ok) return;
    const int16_t gun = (int16_t)mem_read16(car + 0x100Eu);
    if (gun > gun_before && gun > 0 && gun < 1000) mem_write16(car + 0x100Eu, (uint16_t)(2 * gun + 1));
    const int s = slot_of(car);
    for (int i = 0; i < 4; ++i) {
        int32_t w = (int32_t)mem_read32(car + STEPPED[i]);
        const int32_t d = w - last_w[s][i];
        const int step = i == 0 ? d == 2 : (d == 1 || d == -1);
        if (seen[s] && step && odd_tick()) { w = last_w[s][i]; mem_write32(car + STEPPED[i], (uint32_t)w); }
        last_w[s][i] = w;
    }
    for (int i = 0; i < 2; ++i) {
        int16_t t = (int16_t)mem_read16(car + SPECIAL[i]);
        if (seen[s] && t == last_special[s][i] - 1 && odd_tick()) {
            t = last_special[s][i];
            mem_write16(car + SPECIAL[i], (uint16_t)t);
        }
        last_special[s][i] = t;
    }
    seen[s] = 1;
}

/* Damage dealt every update while touching something (the contact handler
   returning to 0x8004B718, the burning effect returning to 0x8001894C) is
   halved, carrying the remainder per car. One-off hits stay whole. */
void func_80023ADC(CPUContext* ctx) {
    static int32_t left[SLOTS];
    const uint32_t ra = ctx->r[31], car = ctx->r[4];
    if (at_60() && (ra == 0x8004B718u || ra == 0x8001894Cu)) {
        const int s = slot_of(car);
        const int32_t t = (int32_t)ctx->r[6] + left[s];
        const int32_t q = t / 2;
        left[s] = t - q * 2;
        ctx->r[6] = (uint32_t)q;
    }
    original_func_80023ADC(ctx);
}

/* Updates of objects other than cars: pickups, projectiles, effects and
   car attachments. At 60 they run on every other tick. */
static int skip_tick(void) { return at_60() && odd_tick(); }
void func_8002BEA0(CPUContext* ctx) { if (!skip_tick()) original_func_8002BEA0(ctx); }
void func_8002C448(CPUContext* ctx) { if (!skip_tick()) original_func_8002C448(ctx); }
void func_80027404(CPUContext* ctx) { if (!skip_tick()) original_func_80027404(ctx); }
void func_80038B5C(CPUContext* ctx) { if (!skip_tick()) original_func_80038B5C(ctx); }

/* 0x80035FB4 moves an animated part's frame (+12 of its record, a0) on by
   its speed, then 0x8003607C draws the part and walks its children. At 60
   a step taken on an odd update is put back after the part is drawn, so
   animations run at the original pace. */
void original_func_80035FB4(CPUContext* ctx);
void func_80035FB4(CPUContext* ctx) {
    const uint32_t part = ctx->r[4];
    const uint16_t before = mem_read16(part + 12u);
    original_func_80035FB4(ctx);
    if (skip_tick()) mem_write16(part + 12u, before);
}

/* Each car counts updates towards a timed top-up (0x80033C54, the count at
   +0x1008, 1350 updates on the disc). At 60 it keeps every other step, so
   the top-up comes as late as at the original pace. */
void original_func_80033C54(CPUContext* ctx);
void func_80033C54(CPUContext* ctx) { if (!skip_tick()) original_func_80033C54(ctx); }

/* 0x80018D60 keeps your last presses with the clock time of each (in your
   car's record from +0xFA4) and checks them against the button codes. It
   reads the clock once, at 0x80019608. At 60 the clock counts updates twice
   as fast, so codes had to be entered in half the time: that one read is
   halved, so codes get as long as on the console. */
void original_func_8003A0E4(CPUContext* ctx);
void func_8003A0E4(CPUContext* ctx) { /* reads the game clock */
    const uint32_t ra = ctx->r[31];
    original_func_8003A0E4(ctx);
    if (at_60() && ra == 0x80019608u) ctx->r[2] >>= 1;
}
