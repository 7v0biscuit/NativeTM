/* Twisted Metal 2: corrections that keep the game logic right at 60 updates
   a second (--game-logic 60). Built in under any player mods; does nothing at
   the original pace.

   The game measures time in 60ths of a second and normally runs 20 updates
   a second, so each update is a step of 3 ticks. Raising its update cap to
   60 makes each step 1 tick. Most of the game scales by the step already;
   what follows corrects the parts that count updates instead of time, each
   measured against the original pace.

   Every number here is an address or a record offset in the USA program
   (the [game] program hash in config.toml); another release drops this file. */
#include "recomp.h"

#define CAP 0x801809E8u   /* updates a second the game allows (20 on the disc) */
#define CLOCK 0x801809ECu /* game time in ticks */
#define RATE 0x8017EBFAu  /* updates a second the game measured */


static int at_60(void) { return rt_logic_rate() == 60u && (int16_t)mem_read16(RATE) == 60; }

/* x / 3, rounded down, with what is left kept for next time, so that a small
   amount added each update still adds up the same per second. */
static int32_t third(int32_t x, int32_t* left) {
    const int64_t total = (int64_t)x + *left;
    int64_t q = total / 3;
    if (total < 0 && q * 3 != total) --q;
    *left = (int32_t)(total - q * 3);
    return (int32_t)q;
}

/* One slot of state per record, found by its address. */
#define SLOTS 16
static int slot_of(uint32_t* keys, uint32_t key) {
    int i = 0;
    while (i < SLOTS - 1 && keys[i] != 0 && keys[i] != key) ++i;
    keys[i] = key;
    return i;
}

/* A counter the game moves by one each update: at 60, keep only the moves
   that land on the original pace's ticks. */
static void counter_step(uint32_t addr, int16_t* last, int* seen, int dir) {
    int16_t v = (int16_t)mem_read16(addr);
    if (*seen && v == *last + dir && mem_read32(CLOCK) % 3u != 0) {
        v = *last;
        mem_write16(addr, (uint16_t)v);
    }
    *last = v;
    *seen = 1;
}

/* Once per update: works out the step and the measured rate. A repeating
   count to 200 also moves once per update. */
void func_80155214(CPUContext* ctx) {
    static int16_t last;
    static int seen;
    if (rt_logic_rate() == 60u) {
        if (at_60()) counter_step(0x80180B40u, &last, &seen, 1);
        mem_write32(CAP, 60u);
    }
    original_func_80155214(ctx);
}

/* The number of updates so far, read by the computer cars' driving: kept in
   original updates. */
void func_80155370(CPUContext* ctx) {
    original_func_80155370(ctx);
    if (at_60()) ctx->r[2] /= 3u;
}

/* A player's three per-update counters (+0x006 counts down, +0x7F6 up, and
   the turbo meter at +0x7FA drains), kept at the original pace. On land the
   handling call moves them; while the car is in the water 0x8010388C does
   instead. Both report here, with the same state per player. */
static uint32_t players[2];
static void player_counters(uint32_t player) {
    static int16_t last[2][3];
    static int seen[2][3];
    int i = players[0] == player ? 0 : players[1] == player ? 1 : players[0] == 0 ? 0 : 1;
    players[i] = player;
    counter_step(player + 0x006u, &last[i][0], &seen[i][0], -1);
    counter_step(player + 0x7F6u, &last[i][1], &seen[i][1], 1);
    counter_step(player + 0x7FAu, &last[i][2], &seen[i][2], -1);
}

/* Fills in a car's handling numbers each update (a0 = the handling block,
   a1 = the computer car's record, or 0 and 1 for the two players, whose
   records start 0x14C bytes before their handling blocks). The game cuts some to a
   third at 60. Speed is also stored a third as large, so the speed-up, the
   coasting slowdown and the brake (+180, +176, +204) need a ninth. The
   steering lock (+100), the wheel's speed-up near lock (+98) and the wheel
   angle past which the car slows (+112) stay at full size. The same call
   moves two counters on each car once per update, and a player's turbo
   meter drains by one each update turbo is held.
   Five more numbers (+184, +192, +196, +200 and +208, each from a base at
   +82 to +90 and a factor at +118; +196 and +208 set a car's top speed) are
   worked out by the game with the updates per second, rounding down twice
   along the way. At 60 the in-between numbers are a third as large, so the
   rounding takes up to a tenth off: computer cars topped out about 10%
   slower and fell behind. They are worked out as at the original pace and
   then cut to a third with the remainder carried. */
void func_800FF878(CPUContext* ctx) {
    static uint32_t keys[SLOTS];
    static int32_t left[SLOTS][3];
    static int16_t last[SLOTS][3];
    static int seen[SLOTS][3];
    const uint32_t handling = ctx->r[4];
    const uint32_t car = ctx->r[5];
    original_func_800FF878(ctx);
    if (!at_60()) return;
    const int i = slot_of(keys, handling);
    static const uint32_t ninth[3] = {176u, 180u, 204u};
    for (int k = 0; k < 3; ++k) {
        const uint32_t a = handling + ninth[k];
        mem_write32(a, (uint32_t)third((int32_t)mem_read32(a), &left[i][k]));
    }
    static int32_t sped[SLOTS][5];
    static const uint32_t outs[5] = {184u, 200u, 192u, 196u, 208u};
    const int64_t factor = (int64_t)(int16_t)mem_read16(handling + 118u) * 32;
    for (int k = 0; k < 5; ++k) {
        const int64_t base = (int16_t)mem_read16(handling + 82u + 2u * (uint32_t)k);
        const int64_t at_20 = (base * 57 / 100) * factor / 100;
        mem_write32(handling + outs[k], (uint32_t)third((int32_t)at_20, &sped[i][k]));
    }
    static const uint32_t full[3] = {98u, 100u, 112u};
    for (int k = 0; k < 3; ++k) {
        const uint32_t a = handling + full[k];
        mem_write16(a, (uint16_t)(int16_t)((int16_t)mem_read16(a) * 3));
    }
    if (car < 0x80000000u) {
        player_counters(handling - 0x14Cu);
    } else {
        counter_step(car + 0x82Eu, &last[i][0], &seen[i][0], -1);
        counter_step(car + 0x836u, &last[i][1], &seen[i][1], 1);
    }
}


/* A player's car in the water (a0 = its record): the handling call is
   skipped, and this moves the player's counters instead. */
void original_func_8010388C(CPUContext* ctx);
void func_8010388C(CPUContext* ctx) {
    const uint32_t car = ctx->r[4];
    original_func_8010388C(ctx);
    if (at_60() && car != 0 && (car == players[0] || car == players[1])) player_counters(car);
}

/* Counts how many updates a car (a0; a1 = 1 for the player) has been
   settled, at +0x244 in the player's record and +0xE8 in a computer car's;
   from 3 the game saves where it is as the spot to put it back if it falls
   off. Kept in original updates, so the spot is saved as late. */
void original_func_800E2DD0(CPUContext* ctx);
void func_800E2DD0(CPUContext* ctx) {
    static uint32_t keys[SLOTS];
    static int16_t last[SLOTS];
    static int seen[SLOTS];
    const uint32_t car = ctx->r[4], settled = car + ((ctx->r[5] & 0xFFu) ? 0x244u : 0xE8u);
    original_func_800E2DD0(ctx);
    if (!at_60()) return;
    const int i = slot_of(keys, car);
    counter_step(settled, &last[i], &seen[i], 1);
}

/* True once for each original tick (every 3 of the game clock) that has
   passed since the caller's last update. */
static int crossed(uint32_t* last) {
    const uint32_t t = mem_read32(CLOCK) / 3u;
    const int r = t != *last;
    *last = t;
    return r;
}

/* Makes a shot or a weapon (a0 = what to make). The gun asks for one each
   update its trigger is held (the call from 0x80103AB4, s1 = the gun), 20 a
   second on the console; at 60 it gets one only on updates that cross an
   original tick. */
void original_func_800D3244(CPUContext* ctx);
void func_800D3244(CPUContext* ctx) {
    static uint32_t last[SLOTS], keys[SLOTS];
    if (rt_logic_rate() == 60u && ctx->ra == 0x80103AB4u && !crossed(&last[slot_of(keys, ctx->r[17])])) return;
    original_func_800D3244(ctx);
}

/* Draws the gun's tracer and muzzle effects when the trigger asked for a
   shot this update (a0 = the gun): once per original tick at 60, like the
   shot itself. */
void original_func_80104F70(CPUContext* ctx);
void func_80104F70(CPUContext* ctx) {
    static uint32_t last[SLOTS], keys[SLOTS];
    if (rt_logic_rate() == 60u && !crossed(&last[slot_of(keys, ctx->r[4])])) return;
    original_func_80104F70(ctx);
}

/* Weapons in flight (missiles, mines and the like) and effects (the gun's
   tracers among them) move by fixed amounts per update: at 60 they update
   only on updates that cross an original tick. */
void original_func_800DC348(CPUContext* ctx);
void func_800DC348(CPUContext* ctx) {
    static uint32_t last;
    if (rt_logic_rate() == 60u && !crossed(&last)) return;
    original_func_800DC348(ctx);
}
void original_func_800D87B4(CPUContext* ctx);
void func_800D87B4(CPUContext* ctx) {
    static uint32_t last;
    if (rt_logic_rate() == 60u && !crossed(&last)) return;
    original_func_800D87B4(ctx);
}

/* Particle effects (sparks, smoke and the like, 150 slots): each update
   moves every particle by its speed and steps its animation. At 60 they
   update only on updates that cross an original tick. */
void original_func_80110A40(CPUContext* ctx);
void func_80110A40(CPUContext* ctx) {
    static uint32_t last;
    if (rt_logic_rate() == 60u && !crossed(&last)) return;
    original_func_80110A40(ctx);
}

/* An arena object that moves along its own path (its turn and position at
   0x8019EBB8 to 0x8019EBE4) steps once per update in 0x80126464. At 60 it
   steps only on updates that cross an original tick. */
void original_func_80126464(CPUContext* ctx);
void func_80126464(CPUContext* ctx) {
    static uint32_t last;
    if (rt_logic_rate() == 60u && !crossed(&last)) return;
    original_func_80126464(ctx);
}

/* Every 100 updates 0x800FBC44 rolls three new random values (kept at
   0x80183F00 to 0x80183F08, the countdown at 0x80183F10). At 60 it runs only
   on updates that cross an original tick, so they change as often as on the
   console. */
void original_func_800FBC44(CPUContext* ctx);
void func_800FBC44(CPUContext* ctx) {
    static uint32_t last;
    if (rt_logic_rate() == 60u && !crossed(&last)) return;
    original_func_800FBC44(ctx);
}

/* The camera routine 0x80102CC4 counts updates at 0x80180AE4 and acts once
   the count reaches 41. Kept in original updates at 60, so it waits as long
   as on the console. */
void original_func_80102CC4(CPUContext* ctx);
void func_80102CC4(CPUContext* ctx) {
    static int16_t last;
    static int seen;
    original_func_80102CC4(ctx);
    if (at_60()) counter_step(0x80180AE4u, &last, &seen, 1);
}
