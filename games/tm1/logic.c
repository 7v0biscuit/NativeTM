/* Twisted Metal: corrections that keep the game logic right at 60 updates a
   second (--game-logic 60). Built in under any player mods; does nothing at
   the original pace.

   The game measures time in 60ths of a second and normally runs 20 updates
   a second, so each update is a step of 3 ticks. Raising its update cap to
   60 makes each step 1 tick. Most of the game scales by the step already;
   what follows corrects the parts that count updates instead of time, each
   measured against the original pace.

   Every number here is an address or a record offset in the USA program
   (the [game] program hash in config.toml); another release drops this file. */
#include "recomp.h"

#define CAP 0x8018E82Cu   /* updates a second the game allows (20 on the disc) */
#define CLOCK 0x8018E830u /* game time in ticks */
#define RATE 0x8018E892u  /* updates a second the game measured */

#define PLAYER_CAR 0x801A179Cu
#define PLAYER2_CAR 0x801A1C40u /* the second player's car in a two-player match; unused in one-player */
#define PLAYER_HANDLING (PLAYER_CAR + 312u)
#define SHOTS 0x8019B584u
#define SHOT_COUNT 40
#define SHOT_SIZE 60u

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

/* One slot of state per car record, found by its address. */
#define CARS 16
static int car_slot(uint32_t* keys, uint32_t key) {
    int i = 0;
    while (i < CARS && keys[i] && keys[i] != key) ++i;
    if (i == CARS) i = 0;
    keys[i] = key;
    return i;
}

/* One slot of state per wheel record (four per car), found by its address. */
#define WHEELS 64
static int wheel_slot(uint32_t* keys, uint32_t key) {
    int i = 0;
    while (i < WHEELS && keys[i] && keys[i] != key) ++i;
    if (i == WHEELS) i = 0;
    keys[i] = key;
    return i;
}

/* Counters that count updates, kept at the original pace: one that counts
   up only moves on once per 3-tick step, and a timer that was just set gets
   3 times the updates. Checked once per update. */
static void counter_step(uint32_t addr, int16_t* last, int* seen, int dir) {
    int16_t v = (int16_t)mem_read16(addr);
    if (*seen && v == *last + dir && mem_read32(CLOCK) % 3u != 0) {
        v = *last;
        mem_write16(addr, (uint16_t)v);
    }
    *last = v;
    *seen = 1;
}

/* Both players' cars and two game-wide counters. */
enum { UP, DOWN, TIMER };
static void slow_counters(void) {
    static const struct {
        uint32_t addr;
        int size, kind;
    } list[] = {
        {PLAYER_CAR + 0x26Eu, 2, UP},    /* updates since a reset, checked against 3 */
        {PLAYER_CAR + 0x490u, 2, TIMER}, /* a timer set in updates */
        {PLAYER_CAR + 0x492u, 2, UP},    /* a repeating count to 80 that paces its weapons and driving */
        {PLAYER_CAR + 0x48Eu, 2, DOWN},  /* a countdown in updates */
        {PLAYER_CAR + 0x45Au, 2, DOWN},  /* a weapon reload, counted down each update */
        {PLAYER2_CAR + 0x26Eu, 2, UP},   /* the same five for the second player's car */
        {PLAYER2_CAR + 0x490u, 2, TIMER},
        {PLAYER2_CAR + 0x492u, 2, UP},
        {PLAYER2_CAR + 0x48Eu, 2, DOWN},
        {PLAYER2_CAR + 0x45Au, 2, DOWN},
        {0x8018E9A8u, 2, UP},            /* a repeating count of updates */
        {0x8019C730u, 2, DOWN},          /* a countdown of about 2 seconds, set when something happens */
    };
    enum { N = sizeof list / sizeof list[0] };
    static int32_t last[N];
    static int seen;
    const int new_step = mem_read32(CLOCK) % 3u == 0;
    for (int i = 0; i < N; ++i) {
        const uint32_t a = list[i].addr;
        int32_t v = list[i].size == 2 ? (int16_t)mem_read16(a) : (int32_t)mem_read32(a);
        if (seen) {
            if (list[i].kind == UP && v == last[i] + 1 && !new_step) v = last[i];
            if (list[i].kind == DOWN && v == last[i] - 1 && !new_step) v = last[i];
            if (list[i].kind == TIMER && v > last[i]) v *= 3;
            if (list[i].size == 2) mem_write16(a, (uint16_t)v);
            else mem_write32(a, (uint32_t)v);
        }
        last[i] = v;
    }
    seen = 1;
}

/* The shot update runs once per update: the place to raise the cap. */
void original_func_8010F260(CPUContext* ctx);
void func_8010F260(CPUContext* ctx) {
    if (rt_logic_rate() == 60u) {
        if (at_60()) slow_counters();
        mem_write32(CAP, 60u);
    }
    original_func_8010F260(ctx);
}

/* Each car's handling values, refilled every update for its record. The
   refill already scales some of them by the step; at 60 the steering lock and
   the wheel angle past which the car slows are worked out from those and come
   out a third of their size, and the
   acceleration, braking and drag values need the step once more. */
void original_func_80125710(CPUContext* ctx);
void func_80125710(CPUContext* ctx) {
    const uint32_t handling = ctx->r[4];
    original_func_80125710(ctx);
    if (!at_60()) return;
    static uint32_t keys[CARS];
    static int32_t left[CARS][3];
    const int i = car_slot(keys, handling);
    mem_write32(handling + 212u, (uint32_t)((int32_t)mem_read32(handling + 212u) * 3));
    mem_write32(handling + 236u, (uint32_t)((int32_t)mem_read32(handling + 236u) * 3));
    static const uint32_t thirds[3] = {160u, 164u, 188u};
    for (int k = 0; k < 3; ++k)
        mem_write32(handling + thirds[k], (uint32_t)third((int32_t)mem_read32(handling + thirds[k]), &left[i][k]));

}

/* The turn rate, worked out from the speed and the wheel each update, loses
   up to a unit to rounding each time: once per 3 ticks at the original pace,
   every tick at 60. What the original turns over 3 ticks, rounding and all,
   is spread over the 3 updates instead.

   The same routine lets the wheel go back to the centre when you stop
   steering: once per update it snaps to 0 below a threshold (handling + 208)
   and otherwise halves (or, for some cars, loses a sixteenth). At 60 that
   happened every tick, so the wheel came back three times as fast and the
   car stopped turning sooner after you let go. Now a release step happens
   only on every third tick, with the threshold at its original size. */
static int32_t toward_zero_div(int32_t v, int32_t d) { return v / d; }
static int is_release(int32_t old, int32_t now) {
    if (old == 0 || now == old) return 0;
    return now == 0 || now == toward_zero_div(old, 2) || now == old - toward_zero_div(old, 16);
}
void original_func_80112A1C(CPUContext* ctx);
void func_80112A1C(CPUContext* ctx) {
    const uint32_t car = ctx->r[4];
    const int player = (ctx->r[5] & 0xFFu) != 0;
    const uint32_t physics = car + (player ? 896u : 1084u), handling = car + (player ? 312u : 524u);
    const int32_t wheel_before = (int16_t)mem_read16(physics);
    original_func_80112A1C(ctx);
    if (!at_60()) return;
    const int32_t wheel_after = (int16_t)mem_read16(physics);
    if (is_release(wheel_before, wheel_after)) {
        if (mem_read32(CLOCK) % 3u != 0) {
            mem_write16(physics, (uint16_t)wheel_before);
        } else if (wheel_after != 0 && wheel_after != wheel_before - toward_zero_div(wheel_before, 16)) {
            const int32_t limit = 3 * (int32_t)mem_read32(handling + 208u);
            const int32_t mag = wheel_before < 0 ? -wheel_before : wheel_before;
            if (mag < limit) mem_write16(physics, 0);
        }
    }
    const int32_t speed = (int32_t)mem_read32(physics + 24u), wheel = (int16_t)mem_read16(physics);
    const int32_t div = (int32_t)mem_read32(handling + 124u);
    if (div == 0 || (speed / 32) * wheel / div != (int32_t)mem_read32(physics + 52u)) return;
    static uint32_t keys[CARS];
    static int32_t left[CARS];
    const int i = car_slot(keys, car);
    const int32_t three = ((3 * speed) / 32) * wheel / div;
    mem_write32(physics + 52u, (uint32_t)third(three, &left[i]));
}

/* The gun's cooldown (a0 = the car) counts down once per update and lets
   the next shot go one update after it reaches 0. At 60 a new cooldown of c
   lasts 3 * (c + 1) updates, the same time as before. (Its heat, 54 bytes
   on, already falls by game time and needs nothing.) */
void original_func_80132B78(CPUContext* ctx);
void func_80132B78(CPUContext* ctx) {
    const uint32_t w = ctx->r[4] + ((ctx->r[5] & 0xFFu) ? 1112u : 1300u);
    const int16_t c0 = (int16_t)mem_read16(w);
    original_func_80132B78(ctx);
    if (!at_60()) return;
    const int16_t c1 = (int16_t)mem_read16(w);
    if (c1 > c0) mem_write16(w, (uint16_t)(int16_t)(c1 * 3 + 2));
}

/* Each wheel's record (a0) keeps a count of updates, 0x26 bytes on, that
   runs while the wheel is on a slope such as the Canal's banks and goes back
   to 0 after. What reads it hasn't been pinned down, so like the other
   per-update counts it moves on only once per 3-tick step at 60. */
void original_func_8011F5A0(CPUContext* ctx);
void func_8011F5A0(CPUContext* ctx) {
    const uint32_t wheel = ctx->r[4];
    original_func_8011F5A0(ctx);
    if (!at_60()) return;
    static uint32_t keys[WHEELS];
    static int16_t last[WHEELS];
    static int seen[WHEELS];
    const int i = wheel_slot(keys, wheel);
    counter_step(wheel + 0x26u, &last[i], &seen[i], 1);
}

/* Shots move by their velocity once per update and live a number of updates:
   a new one moves a third as far per update and lives 3 times as many. */
void original_func_8010D6DC(CPUContext* ctx);
void func_8010D6DC(CPUContext* ctx) {
    int32_t before[SHOT_COUNT];
    for (int i = 0; i < SHOT_COUNT; ++i) before[i] = (int32_t)mem_read32(SHOTS + SHOT_SIZE * (uint32_t)i + 40u);
    original_func_8010D6DC(ctx);
    if (!at_60()) return;
    for (int i = 0; i < SHOT_COUNT; ++i) {
        const uint32_t s = SHOTS + SHOT_SIZE * (uint32_t)i;
        const int32_t life = (int32_t)mem_read32(s + 40u);
        if (before[i] > 0 || life <= 0) continue;
        mem_write32(s + 40u, (uint32_t)(life * 3));
        for (uint32_t k = 0; k < 3; ++k)
            mem_write32(s + 24u + 4u * k, (uint32_t)((int32_t)mem_read32(s + 24u + 4u * k) / 3));
    }
}

/* The game-wide update counter: its readers (the computer cars' driving among
   them) see the count the original pace would have reached. */
void original_func_8010A7DC(CPUContext* ctx);
void func_8010A7DC(CPUContext* ctx) {
    original_func_8010A7DC(ctx);
    if (at_60()) ctx->r[2] = (uint32_t)((int32_t)ctx->r[2] / 3);
}

/* Each computer car's update, called once per update with its record: its
   own "updates since a reset" counter (checked against 3), a weapon reload
   and a repeating count to 80 that paces its driving move on once per 3-tick
   step, as at the original pace. */
void original_func_8011A3A8(CPUContext* ctx);
void func_8011A3A8(CPUContext* ctx) {
    if (at_60()) {
        static uint32_t keys[CARS];
        static int16_t last[CARS][3];
        static int seen[CARS][3];
        const uint32_t car = ctx->r[4];
        const int i = car_slot(keys, car);
        counter_step(car + 0x15Eu, &last[i][0], &seen[i][0], 1);
        counter_step(car + 0x516u, &last[i][1], &seen[i][1], -1);
        counter_step(car + 0x54Eu, &last[i][2], &seen[i][2], 1);
    }
    original_func_8011A3A8(ctx);
}

/* Two cars touching: the contact handler takes armour from both every update
   they stay in contact, at about the same amount each time, so contact cost
   3 times as much a second at 60. Its armour damage is kept to the ticks the
   original pace updates on; the rest of the contact still runs every update. */
static int in_contact;

void original_func_80115D14(CPUContext* ctx);
void func_80115D14(CPUContext* ctx) {
    in_contact = 1;
    original_func_80115D14(ctx);
    in_contact = 0;
}

void original_func_80118988(CPUContext* ctx);
void func_80118988(CPUContext* ctx) {
    if (in_contact && at_60() && mem_read32(CLOCK) % 3u != 0) {
        ctx->r[2] = 0;
        return;
    }
    original_func_80118988(ctx);
}

/* The heavier weapons (7 and 16 armour a hit) live a number of updates and
   move a fixed step each update, so at 60 they flew 3 times as fast and lasted
   a third as long. Their update runs on the original pace's ticks only, so
   they move, last and hit exactly as before. */
void original_func_801111B8(CPUContext* ctx);
void func_801111B8(CPUContext* ctx) {
    if (at_60() && mem_read32(CLOCK) % 3u != 0) return;
    original_func_801111B8(ctx);
}

/* Animated pictures step through their frames in 0x800FE7E8: a count at
   +14 up to the delay at +6, then the next frame. At 60 it runs only on
   updates that fall on an original tick, so they animate at the original
   speed. It only counts; the drawing happens elsewhere. */
void original_func_800FE7E8(CPUContext* ctx);
void func_800FE7E8(CPUContext* ctx) {
    if (at_60() && mem_read32(CLOCK) % 3u != 0) return;
    original_func_800FE7E8(ctx);
}
