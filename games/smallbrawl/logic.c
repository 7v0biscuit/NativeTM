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

/* Scrolling and spinning world effects move by a fixed amount each update:
   eight scroll positions (0x801A7D6C to 0x801A7DA0, advanced by 0x801AC46C),
   a spin angle that turns 100 a step (0x801A2058) and a second spinner
   (0x801A63C0). At 60 each moves a third as far
   a step, carrying the rest, so they turn and scroll at the original speed. */
static const uint16_t SCROLL[8] = {0x7D6Cu, 0x7D74u, 0x7D7Cu, 0x7D88u, 0x7D90u, 0x7D98u, 0x7D9Cu, 0x7DA0u};
void original_func_801AC46C(CPUContext* ctx);
void func_801AC46C(CPUContext* ctx) {
    static int32_t left[8];
    int32_t was[8];
    if (!at_60()) { original_func_801AC46C(ctx); return; }
    for (int i = 0; i < 8; ++i) was[i] = (int32_t)mem_read32(0x801A0000u + SCROLL[i]);
    original_func_801AC46C(ctx);
    for (int i = 0; i < 8; ++i) {
        const int32_t d = (int32_t)mem_read32(0x801A0000u + SCROLL[i]) - was[i];
        mem_write32(0x801A0000u + SCROLL[i], (uint32_t)(was[i] + third(d, &left[i])));
    }
}

#define SPIN 0x801A2058u
void original_ovl_E3E1CF4E_func_8019BF60(CPUContext* ctx);
void ovl_E3E1CF4E_func_8019BF60(CPUContext* ctx) {
    static int32_t left;
    if (at_60()) {
        /* the routine adds 100 and then builds the turn from the angle, so
           take the difference off first and the turn is built from the
           third-speed angle */
        const int16_t a = (int16_t)mem_read16(SPIN);
        mem_write16(SPIN, (uint16_t)(a + third(100, &left) - 100));
    }
    original_ovl_E3E1CF4E_func_8019BF60(ctx);
}

void original_ovl_0BD0AFAD_func_801A446C(CPUContext* ctx);
void ovl_0BD0AFAD_func_801A446C(CPUContext* ctx) {
    static int32_t left;
    if (!at_60()) { original_ovl_0BD0AFAD_func_801A446C(ctx); return; }
    const int16_t was = (int16_t)mem_read16(0x801A63C0u);
    original_ovl_0BD0AFAD_func_801A446C(ctx);
    const int32_t d = (int16_t)(uint16_t)((int16_t)mem_read16(0x801A63C0u) - was);
    if (d <= 4000 && d >= -4000) mem_write16(0x801A63C0u, (uint16_t)(was + third(d, &left)));
}

/* Each update 0x8017548C writes the controls into a 35-slot history (the
   slot number at +28 in the record it is given, the slots from +67) and
   reads button codes from it. At 60 that history covered only a third of
   the time, so codes had to be entered three times as fast. Between
   original ticks the slot number is put back one first, so the newest slot
   is rewritten instead and the history keeps 35 original updates. */
void original_ovl_9B5A94DA_func_8017548C(CPUContext* ctx);
void ovl_9B5A94DA_func_8017548C(CPUContext* ctx) {
    const uint32_t rec = ctx->r[4];
    if (between_ticks() && rec >= 0x80010000u && rec < 0x80200000u) {
        const uint32_t i = mem_read32(rec + 28u);
        if (i < 35u) mem_write32(rec + 28u, (i + 34u) % 35u);
    }
    original_ovl_9B5A94DA_func_8017548C(ctx);
}

/* Each arena's own code keeps animation counts that go up by one every
   update (found by scanning every level at both paces). At 60 a step taken
   between the original updates is put back, so the arenas animate at the
   original pace. */
static uint16_t s_held;
static void hold_before(uint32_t addr) { s_held = mem_read16(addr); }
static void hold_after(uint32_t addr) { if (between_ticks()) mem_write16(addr, s_held); }
void original_ovl_4CD41636_func_801A2CAC(CPUContext* ctx); /* level 1 */
void ovl_4CD41636_func_801A2CAC(CPUContext* ctx) { hold_before(0x801A4200u); original_ovl_4CD41636_func_801A2CAC(ctx); hold_after(0x801A4200u); }
void original_ovl_C7F72982_func_801A2CEC(CPUContext* ctx); /* level 2, two counts side by side */
void ovl_C7F72982_func_801A2CEC(CPUContext* ctx) {
    const uint32_t was = mem_read32(0x801A595Cu);
    original_ovl_C7F72982_func_801A2CEC(ctx);
    if (between_ticks()) mem_write32(0x801A595Cu, was);
}
void original_ovl_4701D164_func_801A2D0C(CPUContext* ctx); /* level 4 */
void ovl_4701D164_func_801A2D0C(CPUContext* ctx) { hold_before(0x801A62ACu); original_ovl_4701D164_func_801A2D0C(ctx); hold_after(0x801A62ACu); }
void original_ovl_50D44291_func_801A2CC0(CPUContext* ctx); /* level 7 */
void ovl_50D44291_func_801A2CC0(CPUContext* ctx) { hold_before(0x801A5F50u); original_ovl_50D44291_func_801A2CC0(ctx); hold_after(0x801A5F50u); }
void original_ovl_242420D4_func_801A3FE8(CPUContext* ctx); /* level 9 */
void ovl_242420D4_func_801A3FE8(CPUContext* ctx) { hold_before(0x801A643Au); original_ovl_242420D4_func_801A3FE8(ctx); hold_after(0x801A643Au); }

void original_ovl_1F49FC61_func_801A2FEC(CPUContext* ctx); /* level 3, a byte */
void ovl_1F49FC61_func_801A2FEC(CPUContext* ctx) {
    const uint8_t was = mem_read8(0x801A707Cu);
    original_ovl_1F49FC61_func_801A2FEC(ctx);
    if (between_ticks()) mem_write8(0x801A707Cu, was);
}
void original_ovl_242420D4_func_801A2DC4(CPUContext* ctx); /* level 9, a word */
void ovl_242420D4_func_801A2DC4(CPUContext* ctx) {
    const uint32_t was = mem_read32(0x801A62FCu);
    original_ovl_242420D4_func_801A2DC4(ctx);
    if (between_ticks()) mem_write32(0x801A62FCu, was);
}

/* The second arena's three spinning parts turn by a fixed amount each update
   (0x801A5ABC by 8, 0x801A5AC8 by 15 and 0x801A5F74 by -23). At 60 each turns
   a third as far, carrying the rest. */
static void spin_third(uint32_t addr, int wide, int32_t* was, int32_t* left) {
    const int32_t now = wide ? (int32_t)mem_read32(addr) : (int16_t)mem_read16(addr);
    const int32_t d = wide ? now - *was : (int16_t)(uint16_t)(now - *was);
    if (d > 4000 || d < -4000) return;
    const int32_t v = *was + third(d, left);
    if (wide) mem_write32(addr, (uint32_t)v); else mem_write16(addr, (uint16_t)v);
}
void original_ovl_C7F72982_func_801A3494(CPUContext* ctx);
void ovl_C7F72982_func_801A3494(CPUContext* ctx) {
    static int32_t left;
    if (!at_60()) { original_ovl_C7F72982_func_801A3494(ctx); return; }
    int32_t was = (int16_t)mem_read16(0x801A5ABCu);
    original_ovl_C7F72982_func_801A3494(ctx);
    spin_third(0x801A5ABCu, 0, &was, &left);
}
void original_ovl_C7F72982_func_801A3C58(CPUContext* ctx);
void ovl_C7F72982_func_801A3C58(CPUContext* ctx) {
    static int32_t left;
    if (!at_60()) { original_ovl_C7F72982_func_801A3C58(ctx); return; }
    int32_t was = (int32_t)mem_read32(0x801A5AC8u);
    original_ovl_C7F72982_func_801A3C58(ctx);
    spin_third(0x801A5AC8u, 1, &was, &left);
}
void original_ovl_C7F72982_func_801A3268(CPUContext* ctx);
void ovl_C7F72982_func_801A3268(CPUContext* ctx) {
    static int32_t left;
    if (!at_60()) { original_ovl_C7F72982_func_801A3268(ctx); return; }
    int32_t was = (int32_t)mem_read32(0x801A5F74u);
    original_ovl_C7F72982_func_801A3268(ctx);
    spin_third(0x801A5F74u, 1, &was, &left);
}

/* 0x801AC778 hands out the update count. One routine (0x8019E3C4) uses it
   to let something happen at most once every 20 updates: it checks the
   count at 0x8019E8FC and 0x8019E91C and keeps it at 0x8019E944. At 60
   those three calls get the count in original updates, so the gap stays
   as long as on the console. */
void original_func_801AC778(CPUContext* ctx);
void func_801AC778(CPUContext* ctx) {
    const uint32_t ra = ctx->r[31];
    original_func_801AC778(ctx);
    if (at_60() && (ra == 0x8019E8FCu || ra == 0x8019E91Cu || ra == 0x8019E944u)) ctx->r[2] /= 3u;
}

/* 0x801A5F2C counts updates to 400 at 0x801A63CE, then picks a random moment
   in the next 400 (kept at 0x801A63D0) when a random arena event may happen.
   At 60 that chance came every 400 updates of a third the length, so three
   times as often. Between original ticks the routine is left out, so the
   count and the chance keep the console's 20 seconds. */
void original_ovl_0BD0AFAD_func_801A5F2C(CPUContext* ctx);
void ovl_0BD0AFAD_func_801A5F2C(CPUContext* ctx) {
    if (between_ticks()) return;
    original_ovl_0BD0AFAD_func_801A5F2C(ctx);
}

/* 0x80181CD4 runs once per computer car per update. In one state it moves a
   value at +816 towards an angle by up to 8 a step; otherwise it halves +256
   and checks (0x80181EE0) whether to set +684. At 60 those steps came three
   times as often, and from one moment computer cars turned less and took
   half as much armour off you. Between original ticks it is left out. */
void original_ovl_9B5A94DA_func_80181CD4(CPUContext* ctx);
void ovl_9B5A94DA_func_80181CD4(CPUContext* ctx) {
    if (between_ticks()) return;
    original_ovl_9B5A94DA_func_80181CD4(ctx);
}

/* 0x801913C4 runs once per computer car per update (a0 = the car). It sets
   the car's +870 control, updates the car's weapon objects and picks what to
   go after. At 60 it ran three times as often, and computer cars took about
   twice as much armour off each other as on the console. Between original
   ticks it is left out. Over 32 starts from each of three moments, damage
   between computer cars is now 7.1 to 8.7 a second against 7.1 to 7.6 at the
   original pace (was 10.5 to 14.5). */
void original_ovl_E3E1CF4E_func_801913C4(CPUContext* ctx);
void ovl_E3E1CF4E_func_801913C4(CPUContext* ctx) {
    if (between_ticks()) return;
    original_ovl_E3E1CF4E_func_801913C4(ctx);
}
