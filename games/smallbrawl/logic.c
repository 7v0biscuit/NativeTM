/* Twisted Metal: Small Brawl: corrections that keep the game logic right at
   60 updates a second (--game-logic 60). Built in under any code mods; does
   nothing at the original pace.

   The game measures time in 60ths of a second and normally runs 20 updates a
   second, so each update is a step of 3 ticks. Raising its update cap to 60
   makes each step 1 tick. Car movement already scales by the step; what
   follows corrects the parts that count updates instead of time. Speed
   changes keep a third of their size, and objects (pickups, bullets,
   hazards, effects), car-to-car collisions, lasting effects on a car and the
   gun's fire cycle run on every third update, the original pace. A
   computer car decides which way to steer on those updates too, and keeps
   steering that way until the next one, as it did for a whole update at the
   original pace.

   A step of 1 every refresh needs the game code to run at 8 times the
   console's CPU speed, so at 60 the CPU speed is set to 8.

   Still being tuned: computer cars drive a little further and fight a
   little less than at the original pace.

   Every number here is an address or a record offset in the USA program and
   its code blocks (the [game] program hash in config.toml); another release
   drops this file. */
#include "recomp.h"

#define CAP 0x8018D958u     /* updates a second the game allows (20 on the disc) */
#define UPDATES 0x801ED898u /* counts updates */
#define CARS 0x80150250u    /* car records, 0x2000 apart */
#define CAR_SIZE 0x2000u
#define MAX_CARS 8

static int at_60(void) { return rt_logic_rate() == 60u; }

/* At 60, true on the two updates in three that the original pace skips. */
static int between_ticks(void) { return at_60() && mem_read32(UPDATES) % 3u != 0; }

/* x / 3, rounded down, with what is left kept for next time, so that a small
   amount added each update still adds up the same per second. */
static int32_t third(int32_t x, int32_t* left) {
    const int64_t total = (int64_t)x + *left;
    int64_t q = total / 3;
    if (total < 0 && q * 3 != total) --q;
    *left = (int32_t)(total - q * 3);
    return (int32_t)q;
}

/* Once per update: works out the step from the cap. */
void func_801AC5F4(CPUContext* ctx) {
    if (at_60()) {
        if (rt_cpu_speed != 8u) {
            rt_cpu_speed = 8u;
            rt_loop_step = 2000u * 8u; /* CYCLES_PER_STEP x CPU speed */
        }
        mem_write32(CAP, 60u);
    }
    original_func_801AC5F4(ctx);
}

/* A car's speed for this update (a0 = the car). It speeds up, brakes and
   coasts by fixed amounts per update: keep a third of each. Sudden changes,
   such as the knock-back after a crash, are left alone. */
void original_ovl_9B5A94DA_func_80181158(CPUContext* ctx);
void ovl_9B5A94DA_func_80181158(CPUContext* ctx) {
    static int32_t left[MAX_CARS];
    const uint32_t car = ctx->r[4];
    const int32_t before = (int32_t)mem_read32(car + 372u);
    original_ovl_9B5A94DA_func_80181158(ctx);
    if (!at_60() || car < CARS || car >= CARS + CAR_SIZE * MAX_CARS) return;
    const int k = (int)((car - CARS) / CAR_SIZE);
    const int32_t d = (int32_t)mem_read32(car + 372u) - before;
    if (d > -600 && d < 600) mem_write32(car + 372u, (uint32_t)(before + third(d, &left[k])));
}

/* Updates every object other than the cars. */
void original_ovl_9B5A94DA_func_801858BC(CPUContext* ctx);
void ovl_9B5A94DA_func_801858BC(CPUContext* ctx) {
    if (!between_ticks()) original_ovl_9B5A94DA_func_801858BC(ctx);
}

/* Checks the cars against each other. */
void original_ovl_9B5A94DA_func_80173CF0(CPUContext* ctx);
void ovl_9B5A94DA_func_80173CF0(CPUContext* ctx) {
    if (!between_ticks()) original_ovl_9B5A94DA_func_80173CF0(ctx);
}

/* One update of a lasting effect on a car. Its caller counts the effect's
   length down by one right after (at s2 + 328), so a skipped update puts
   that one back. */
void original_ovl_9B5A94DA_func_8016E85C(CPUContext* ctx);
void ovl_9B5A94DA_func_8016E85C(CPUContext* ctx) {
    if (between_ticks()) {
        const uint32_t effect = ctx->r[18];
        mem_write32(effect + 328u, mem_read32(effect + 328u) + 1u);
        return;
    }
    original_ovl_9B5A94DA_func_8016E85C(ctx);
}

/* The gun's fire cycle: one shot every 4 updates while the button is held. */
void original_ovl_9B5A94DA_func_8017B040(CPUContext* ctx);
void ovl_9B5A94DA_func_8017B040(CPUContext* ctx) {
    if (!between_ticks()) original_ovl_9B5A94DA_func_8017B040(ctx);
}

/* A computer car's steering decision (a0 + 60 = the car): it compares where
   it is heading with where it wants to go and sets its steer left (+874) or
   steer right (+876) control. Between original updates it keeps steering the
   way it decided last time. */
static uint8_t s_steer[MAX_CARS];
void original_ovl_9B5A94DA_func_80179060(CPUContext* ctx);
void ovl_9B5A94DA_func_80179060(CPUContext* ctx) {
    const uint32_t car = mem_read32(ctx->a0 + 60);
    const uint32_t k = (car - CARS) / CAR_SIZE;
    if (!at_60() || car < CARS || k >= MAX_CARS) {
        original_ovl_9B5A94DA_func_80179060(ctx);
        return;
    }
    if (!between_ticks()) {
        original_ovl_9B5A94DA_func_80179060(ctx);
        s_steer[k] = (uint8_t)((mem_read16(car + 874) != 0) | (mem_read16(car + 876) != 0) << 1);
        return;
    }
    if (s_steer[k] & 1) mem_write16(car + 874, 1);
    if (s_steer[k] & 2) mem_write16(car + 876, 1);
}
