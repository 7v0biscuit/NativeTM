/* Twisted Metal 4: corrections that keep the game logic right at 60
   updates a second (--game-logic 60). Built in under any player mods; does
   nothing at the original pace.

   The game runs 30 updates a second: its refresh callback counts screen
   refreshes and the main loop waits for two. At 60 each refresh counts as
   two, so the game updates on every refresh. The player's car then keeps
   half of each update's change to its movement, and its wheel turns only
   on the original updates. Computer cars drive and move only on the
   original updates, with whole steps, exactly as on the console, and their
   drivers read the game clock at half speed. Objects other than cars
   (pickups, weapons, bullets, effects, level machinery) update on every
   other tick.

   Still being tuned: special weapons, turbo, jumps and the other levels
   haven't been checked at 60.

   Every number here is an address or a record offset in the USA program
   (the [game] program hash in config.toml); another release drops this file. */
#include "recomp.h"

#define REFRESHES 0x80049598u /* screen refreshes since the last update */
#define CLOCK 0x80056E30u     /* the game clock: counts updates */
#define PLAYER_CAR 0x8005A710u

static int at_60(void) { return rt_logic_rate() == 60u; }
static int odd_tick(void) { return (mem_read32(CLOCK) & 1u) != 0; }

/* One slot per car record, so carried remainders stay with their car. */
#define SLOTS 8
static uint32_t slot_keys[SLOTS];
static int slot_of(uint32_t car) {
    int s = 0;
    while (s < SLOTS - 1 && slot_keys[s] && slot_keys[s] != car) ++s;
    slot_keys[s] = car;
    return s;
}

/* Half of d, keeping the remainder for next time so nothing is lost. */
static int32_t half(int32_t d, int32_t* left) {
    const int32_t t = d + *left;
    const int32_t q = t >= 0 ? t / 2 : -((-t + 1) / 2);
    *left = t - q * 2;
    return q;
}

/* Each screen refresh counts twice, so the main loop's wait for two
   refreshes ends after one. */
void func_8001A7FC(CPUContext* ctx) {
    const uint32_t before = mem_read32(REFRESHES);
    original_func_8001A7FC(ctx);
    const uint32_t now = mem_read32(REFRESHES);
    if (at_60() && now == before + 1u) mem_write32(REFRESHES, now + 1u);
}

/* Player's car record values the car physics moves by fixed amounts per update:
   32-bit values, then 16-bit ones (ANG marks angles that wrap around).
   Rotation matrices are left alone; the physics rebuilds them. */
static const uint16_t W32[] = {
    0x104, 0x110, 0x150, 0x15c, 0x19c, 0x1a8, 0x1e8, 0x1f4, 0x6f4, 0x6fc,
    0x708, 0x784, 0x800, 0x87c, 0x8f8, 0x908, 0xf14
};
static const uint16_t H16[] = {
    0xf6, 0x102, 0x10e, 0x114, 0x116, 0x142, 0x14e, 0x15a, 0x160, 0x162,
    0x19a, 0x1a6, 0x1ac, 0x1e6, 0x1f2, 0x1f8, 0x6e4, 0x6e8, 0x6ec, 0x6f0,
    0x6f2, 0x6f8, 0x6fa, 0x704, 0x70c, 0x710, 0x716, 0x71e, 0x720, 0x722,
    0x72a, 0x76e, 0x780, 0x788, 0x78c, 0x792, 0x79a, 0x79c, 0x79e, 0x7a6,
    0x7ea, 0x7fc, 0x804, 0x808, 0x80e, 0x816, 0x81a, 0x822, 0x866, 0x878,
    0x880, 0x884, 0x88a, 0x892, 0x894, 0x896, 0x89e, 0x8e2, 0x8f4, 0x8f6,
    0x8fc, 0x8fe, 0x900, 0x906, 0x90e, 0x910, 0x912, 0x916, 0x91a, 0x982,
    0x99a, 0x9b2, 0x9ca, 0xb78
};
static const uint8_t ANG[] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0
};
#define NW (sizeof W32 / sizeof W32[0])
#define NH (sizeof H16 / sizeof H16[0])
static int32_t left_w[SLOTS][NW];
static int32_t left_h[SLOTS][NH];

void original_unit_o_car_func_9000BE18(CPUContext* ctx);
void unit_o_car_func_9000BE18(CPUContext* ctx) { /* car physics */
    const uint32_t car = ctx->r[4];
    if (!at_60() || car < 0x80010000u || car > 0x801F0000u) {
        original_unit_o_car_func_9000BE18(ctx);
        return;
    }
    if (car != mem_read32(PLAYER_CAR)) { /* computer cars: original updates, whole steps */
        if (!odd_tick()) original_unit_o_car_func_9000BE18(ctx);
        return;
    }
    const int s = slot_of(car);
    int32_t ow[NW];
    int16_t oh[NH];
    for (unsigned i = 0; i < NW; ++i) ow[i] = (int32_t)mem_read32(car + W32[i]);
    for (unsigned i = 0; i < NH; ++i) oh[i] = (int16_t)mem_read16(car + H16[i]);
    original_unit_o_car_func_9000BE18(ctx);
    for (unsigned i = 0; i < NW; ++i) {
        const int32_t d = (int32_t)mem_read32(car + W32[i]) - ow[i];
        if (d > 4000000 || d < -4000000) continue; /* a reset, not movement */
        mem_write32(car + W32[i], (uint32_t)(ow[i] + half(d, &left_w[s][i])));
    }
    for (unsigned i = 0; i < NH; ++i) {
        int32_t d = (int16_t)mem_read16(car + H16[i]) - oh[i];
        if (ANG[i]) d = (int16_t)(uint16_t)d;
        else if (d > 3000 || d < -3000) continue;
        mem_write16(car + H16[i], (uint16_t)(oh[i] + half(d, &left_h[s][i])));
    }
}

/* Computer drivers: on even ticks only, reading the clock at half speed. */
static int s_half_clock;
#define WHEEL 0xF14u /* the player's wheel, turned by the driver */
void func_80010158(CPUContext* ctx) { /* reads the game clock */
    original_func_80010158(ctx);
    if (s_half_clock) ctx->r[2] >>= 1;
}
void original_unit_o_car_func_900032C8(CPUContext* ctx);
void unit_o_car_func_900032C8(CPUContext* ctx) { /* a car's driver */
    if (at_60() && ctx->r[4] != mem_read32(PLAYER_CAR)) {
        if (odd_tick()) return;
        s_half_clock = 1;
        original_unit_o_car_func_900032C8(ctx);
        s_half_clock = 0;
        return;
    }
    if (!at_60()) {
        original_unit_o_car_func_900032C8(ctx);
        return;
    }
    /* The player's driver turns the wheel (+0xF14) outside the car physics,
       a step at a time towards the stick and quickly back to the centre: it
       moves only on the original updates. It also keeps your last presses
       with the clock time of each (from +0xF5C) to read button codes, so it
       reads the clock at half speed too: codes get as long as on the
       console instead of half as long. */
    const uint32_t car = ctx->r[4];
    const uint32_t before = mem_read32(car + WHEEL);
    s_half_clock = 1;
    original_unit_o_car_func_900032C8(ctx);
    s_half_clock = 0;
    if (odd_tick()) mem_write32(car + WHEEL, before);
}

/* Objects other than cars update on every other tick. */
static int skip_object(void) { return at_60() && odd_tick(); }
void original_unit_o_power_func_90001028(CPUContext* ctx);
void unit_o_power_func_90001028(CPUContext* ctx) { if (!skip_object()) original_unit_o_power_func_90001028(ctx); }
void original_unit_o_weap_func_9000495C(CPUContext* ctx);
void unit_o_weap_func_9000495C(CPUContext* ctx) { if (!skip_object()) original_unit_o_weap_func_9000495C(ctx); }
void original_unit_o_weap_func_90001394(CPUContext* ctx);
void unit_o_weap_func_90001394(CPUContext* ctx) { if (!skip_object()) original_unit_o_weap_func_90001394(ctx); }
void original_unit_o_weap_func_90004FD4(CPUContext* ctx);
void unit_o_weap_func_90004FD4(CPUContext* ctx) { if (!skip_object()) original_unit_o_weap_func_90004FD4(ctx); }
void original_unit_o_destry_func_90000598(CPUContext* ctx);
void unit_o_destry_func_90000598(CPUContext* ctx) { if (!skip_object()) original_unit_o_destry_func_90000598(ctx); }
void original_unit_o_sound_func_900008B0(CPUContext* ctx);
void unit_o_sound_func_900008B0(CPUContext* ctx) { if (!skip_object()) original_unit_o_sound_func_900008B0(ctx); }
void original_unit_o_tele_func_900003E4(CPUContext* ctx);
void unit_o_tele_func_900003E4(CPUContext* ctx) { if (!skip_object()) original_unit_o_tele_func_900003E4(ctx); }
void original_unit_o_ray_func_90000D94(CPUContext* ctx);
void unit_o_ray_func_90000D94(CPUContext* ctx) { if (!skip_object()) original_unit_o_ray_func_90000D94(ctx); }
void original_unit_w_yard_func_90002098(CPUContext* ctx);
void unit_w_yard_func_90002098(CPUContext* ctx) { if (!skip_object()) original_unit_w_yard_func_90002098(ctx); }
void original_unit_w_yard_func_90000AD0(CPUContext* ctx);
void unit_w_yard_func_90000AD0(CPUContext* ctx) { if (!skip_object()) original_unit_w_yard_func_90000AD0(ctx); }
void original_unit_o_bullet_func_900009FC(CPUContext* ctx);
void unit_o_bullet_func_900009FC(CPUContext* ctx) { if (!skip_object()) original_unit_o_bullet_func_900009FC(ctx); }
void original_unit_o_bullet_func_90000584(CPUContext* ctx);
void unit_o_bullet_func_90000584(CPUContext* ctx) { if (!skip_object()) original_unit_o_bullet_func_90000584(ctx); }
void original_unit_o_lightn_func_90000B60(CPUContext* ctx);
void unit_o_lightn_func_90000B60(CPUContext* ctx) { if (!skip_object()) original_unit_o_lightn_func_90000B60(ctx); }
void original_unit_o_lightn_func_90001034(CPUContext* ctx);
void unit_o_lightn_func_90001034(CPUContext* ctx) { if (!skip_object()) original_unit_o_lightn_func_90001034(ctx); }
void original_unit_o_anim_func_9000176C(CPUContext* ctx);
void unit_o_anim_func_9000176C(CPUContext* ctx) { if (!skip_object()) original_unit_o_anim_func_9000176C(ctx); }
void original_unit_o_expl_func_90000C80(CPUContext* ctx);
void unit_o_expl_func_90000C80(CPUContext* ctx) { if (!skip_object()) original_unit_o_expl_func_90000C80(ctx); }
void original_unit_w_carni_func_900019A0(CPUContext* ctx);
void unit_w_carni_func_900019A0(CPUContext* ctx) { if (!skip_object()) original_unit_w_carni_func_900019A0(ctx); }
void original_unit_w_neon_func_900019A8(CPUContext* ctx);
void unit_w_neon_func_900019A8(CPUContext* ctx) { if (!skip_object()) original_unit_w_neon_func_900019A8(ctx); }
void original_unit_w_oil_func_9000094C(CPUContext* ctx);
void unit_w_oil_func_9000094C(CPUContext* ctx) { if (!skip_object()) original_unit_w_oil_func_9000094C(ctx); }
void original_unit_w_oil_func_90001348(CPUContext* ctx);
void unit_w_oil_func_90001348(CPUContext* ctx) { if (!skip_object()) original_unit_w_oil_func_90001348(ctx); }

/* A car's animation timer: 0x9000839C counts updates at +0xF0C up to the
   delay at +0xF0E, then moves the frame number it points to at +0xF10 on by
   one. At 60, a step taken on an odd update is put back, so the frames
   change as often as at the original pace. */
void original_unit_o_car_func_9000839C(CPUContext* ctx);
void unit_o_car_func_9000839C(CPUContext* ctx) {
    const uint32_t car = ctx->r[4];
    if (!at_60() || !odd_tick() || car < 0x80010000u || car > 0x801F0000u) {
        original_unit_o_car_func_9000839C(ctx);
        return;
    }
    const uint16_t count = mem_read16(car + 0xF0Cu);
    const uint32_t frame_at = mem_read32(car + 0xF10u);
    const int frame_ok = frame_at >= 0x80010000u && frame_at < 0x80200000u;
    const uint16_t frame = frame_ok ? mem_read16(frame_at) : 0;
    original_unit_o_car_func_9000839C(ctx);
    if (mem_read32(car + 0xF10u) != frame_at) return;
    const uint16_t c2 = mem_read16(car + 0xF0Cu);
    if (c2 == (uint16_t)(count + 1u)) mem_write16(car + 0xF0Cu, count);
    else if (c2 == 0u && frame_ok && mem_read16(frame_at) == (uint16_t)(frame + 1u)) {
        mem_write16(car + 0xF0Cu, count);
        mem_write16(frame_at, frame);
    }
}

/* Two angles that turn by a fixed amount every update (+68 at 0x800594C0
   and +384 at 0x800594C4, in 0x800301A8), used to turn things on screen
   such as the weapon icon after a special is fired. At 60 they turned twice
   as fast; each keeps half of its step, so they turn at the console's speed. */
void original_func_800301A8(CPUContext* ctx);
void func_800301A8(CPUContext* ctx) {
    static const uint32_t ANGLE[2] = {0x800594C0u, 0x800594C4u};
    static int32_t left[2];
    int32_t was[2];
    if (!at_60()) { original_func_800301A8(ctx); return; }
    for (int i = 0; i < 2; ++i) was[i] = (int32_t)mem_read32(ANGLE[i]);
    original_func_800301A8(ctx);
    for (int i = 0; i < 2; ++i) {
        const int32_t d = (int32_t)mem_read32(ANGLE[i]) - was[i];
        mem_write32(ANGLE[i], (uint32_t)(was[i] + half(d, &left[i])));
    }
}
