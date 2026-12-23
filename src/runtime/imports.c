#include "imports.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gpu.h"
#include "show.h"
#include "spu_internal.h"

/* Half a megabyte of the imports' memory for each driver, names before it. */
#define MODELS_AT  0x80840000u
#define MODEL_ROOM 0x80000u
/* The game reads textures into the space it is about to load models into. */
#define TEXTURE_ROOM 0x40000u

/* Each driver's folder; empty: the game's own vehicle. */
static char s_folder[IMPORT_PLAYERS + IMPORT_COMPUTERS][900];

/* Their own numbers, by the stat's name after the dot. */
#define NUMBERS 32
typedef struct {
    char name[32];
    int32_t value;
} Number;
static Number s_number[IMPORT_PLAYERS + IMPORT_COMPUTERS][NUMBERS];
static int s_setting_up = -1; /* whose car is getting its numbers */
static int s_firing = -1;     /* who fired the last special */
/* Which driver is at which address, noted as their cars are set up. */
#define CARS 32
static struct {
    uint32_t at;
    int who;
} s_car[CARS];

static void note_car(uint32_t at, int who) {
    int k = 0;
    while (k < CARS - 1 && s_car[k].at && s_car[k].at != at) ++k;
    s_car[k].at = at;
    s_car[k].who = who;
}

/* What the driver's car is called ("name = CRIMSON FURY"). */
static char s_name[IMPORT_PLAYERS + IMPORT_COMPUTERS][24];
/* The name a game that finds cars by name knows it by ("driver = ..."). */
static char s_driver[IMPORT_PLAYERS + IMPORT_COMPUTERS][32];
static char s_files[900];
#define DRIVERS (IMPORT_PLAYERS + IMPORT_COMPUTERS)
/* Its car file on the disc, and the one for small levels if there is one. */
static uint32_t s_lba[2 * DRIVERS], s_size[2 * DRIVERS];
/* Whose vehicle each car of the match is, in the order they are loaded; -1:
   the game's own. */
static int s_order[DRIVERS];
static uint32_t s_ordered, s_order_players;

/* The bosses: which of the computer's cars they are, and files for theirs. */
static uint32_t s_boss_kinds;  /* a bit for each of the game's numbers */
static char s_boss_names[400]; /* "|Minion|Crusher|" */
#define BOSS_FILES 2
static struct {
    char folder[900];
    char file[BOSS_FILES][16];
    uint32_t lba[BOSS_FILES], size[BOSS_FILES];
} s_boss[IMPORT_BOSSES];
static int s_boss_loaded = -1; /* whose car is in the bosses' memory, this match */
/* A player drives one of the bosses' own cars, so its file stays as it is. */
static int s_boss_taken;

/* Their engine sounds: the drivers', then the bosses'. */
static int16_t* s_engine[DRIVERS + IMPORT_BOSSES];

static uint32_t word_in(const uint8_t* b) { return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24; }

static void read_engine(int which, const char* folder) {
    char path[1024];
    uint8_t head[28];
    snprintf(path, sizeof(path), "%.900s/engine.bin", folder);
    free(s_engine[which]);
    s_engine[which] = NULL;
    spu_own_sound(which, NULL, 4, 0, 0, NULL);
    FILE* f = fopen(path, "rb");
    if (!f) return;
    if (fread(head, 1, sizeof(head), f) == sizeof(head) && word_in(head) == 0x454D544Eu) {
        const uint32_t count = word_in(head + 8), loop = word_in(head + 12);
        uint8_t* bytes = count >= 4 && count < 0x400000u && loop < count ? (uint8_t*)malloc(count * 2u) : NULL;
        int16_t* samples = bytes && fread(bytes, 2, count, f) == count ? (int16_t*)malloc(count * sizeof(int16_t)) : NULL;
        if (samples) {
            for (uint32_t i = 0; i < count; ++i) samples[i] = (int16_t)(bytes[i * 2] | bytes[i * 2 + 1] << 8);
            s_engine[which] = samples;
            spu_own_sound(which, samples, count, loop, word_in(head + 4), head[16] ? head + 16 : NULL);
        }
        free(bytes);
    }
    fclose(f);
}

void rt_import_engine(uint32_t car) {
    int who = -1;
    for (int k = 0; car && k < CARS && s_car[k].at; ++k)
        if (s_car[k].at == car) who = s_car[k].who;
    spu_play_own(who);
}

static int is_boss(uint32_t kind) { return kind < 32 && (s_boss_kinds >> kind & 1); }

/* The boss whose file this is, or -1; *file says which of theirs. */
static int boss_with(const char* name, int* file) {
    for (int b = 0; b < IMPORT_BOSSES; ++b)
        for (int k = 0; k < BOSS_FILES; ++k)
            if (s_boss[b].folder[0] && s_boss[b].file[k][0] && strcmp(s_boss[b].file[k], name) == 0) {
                *file = k;
                return b;
            }
    return -1;
}

static const int32_t* number_of(int who, const char* name);
static void read_engine(int which, const char* folder);
static uint32_t load_file(const char* path, uint32_t to, uint32_t room);
static const RecompStat* s_stats;
static uint32_t s_stat_count;

static void read_numbers(int who) {
    char path[1024], line[128];
    memset(s_number[who], 0, sizeof(s_number[who]));
    snprintf(path, sizeof(path), "%s/numbers.txt", s_folder[who]);
    FILE* f = fopen(path, "r");
    if (!f) return;
    int n = 0;
    long value = 0;
    s_name[who][0] = s_driver[who][0] = 0;
    while (n < NUMBERS && fgets(line, sizeof(line), f)) {
        Number* own = &s_number[who][n];
        if (sscanf(line, " name = %23[A-Z0-9 .]", s_name[who]) == 1) continue;
        if (sscanf(line, " driver = %31[^\r\n]", s_driver[who]) == 1) continue;
        if (sscanf(line, " %31[a-z0-9_] = %ld", own->name, &value) == 2) {
            own->value = (int32_t)value;
            ++n;
        } else {
            own->name[0] = 0;
        }
    }
    fclose(f);
}

void imports_use_stats(const RecompStat* stats, uint32_t count) {
    s_stats = stats;
    s_stat_count = count;
}

int imports_number(uint32_t index, uint32_t* value) {
    if (index >= s_stat_count) return 0;
    const char* dot = strchr(s_stats[index].name, '.');
    if (!dot) return 0;
    const int32_t* n = number_of(strncmp(dot, ".special", 8) == 0 ? s_firing : s_setting_up, dot + 1);
    if (n) *value = (uint32_t)*n;
    return n != NULL;
}

static const int32_t* number_of(int who, const char* name) {
    if (who < 0) return NULL;
    for (int i = 0; i < NUMBERS && s_number[who][i].name[0]; ++i)
        if (strcmp(s_number[who][i].name, name) == 0) return &s_number[who][i].value;
    return NULL;
}

uint32_t rt_import_special(uint32_t driver, uint32_t car) {
    s_firing = -1;
    for (int k = 0; k < CARS && s_car[k].at; ++k)
        if (s_car[k].at == driver) s_firing = s_car[k].who;
    const int32_t* n = number_of(s_firing, "special");
    return n ? (uint32_t)*n : car;
}

void rt_import_setup(CPUContext* ctx, uint32_t player, uint32_t computer, uint32_t drivers) {
    s_setting_up = -1;
    if (ctx->ra == player) {
        const uint32_t n = mem_read16(ctx->s1); /* the record starts with whose it is */
        if (n < IMPORT_PLAYERS && s_folder[n][0]) s_setting_up = (int)n;
        note_car(ctx->s1, s_setting_up);
    } else if (ctx->ra == computer) {
        /* The list counts cars from 0, the call from 2 and in sixteens. Sweet
           Tooth, 12, comes first in the call. */
        const uint32_t kinds = mem_read8(drivers + 5);
        for (uint32_t k = 0; k < kinds && k < IMPORT_COMPUTERS; ++k) {
            const uint32_t kind = mem_read8(drivers + 10 + k);
            if ((kind < 12 ? kind + 2 : kind == 12 ? 1 : kind + 1) << 4 == ctx->a1) {
                if (s_folder[IMPORT_PLAYERS + k][0] && !is_boss(kind)) s_setting_up = (int)(IMPORT_PLAYERS + k);
                break;
            }
        }
        note_car(ctx->s0, s_setting_up);
    }
}

/* ---- A game with its cars in the level's own file ---- */

#define PICTURE 128u /* a body's picture is this wide and tall */
#define BODY_HEAD (16u + 512u + PICTURE * PICTURE)

static int in_game(uint32_t at) { return at >= 0x80010000u && at < 0x80200000u - 64u && at % 4 == 0; }
static int corners_of(uint32_t face) { return mem_read8(face + 19) & 8 ? 4 : 3; }

/* The shapes under a record of the level. */
#define SHAPES 64
#define FAR    1 /* for when it is far away */
#define MOVING 2 /* turns, or takes turns with another */
typedef struct {
    uint32_t at[SHAPES];
    int how[SHAPES];
    int count;
} Shapes;

static void find_shapes(uint32_t at, Shapes* out, int depth, int how) {
    if (!in_game(at) || depth > 16) return;
    uint32_t list = 0, n = 0;
    switch (mem_read8(at)) {
        case 0:
            if (out->count < SHAPES) out->at[out->count] = at, out->how[out->count++] = how;
            return;
        case 1: list = at + 24, n = mem_read32(at + 20) & 0xFF; break;
        case 2:
            for (uint32_t i = 0; i < (mem_read32(at + 16) & 0xFF); ++i) {
                const uint32_t level = mem_read32(at + 20 + i * 4);
                if (in_game(level)) find_shapes(mem_read32(level + 8), out, depth + 1, how | (mem_read32(level + 4) ? FAR : 0));
            }
            return;
        case 4: list = at + 20, n = mem_read32(at + 16) >> 16 & 0xFF; break;
        case 5: list = at + 40, n = mem_read32(at + 36) >> 16 & 0xFF, how |= MOVING; break;
        case 9: list = at + 8, n = mem_read8(at + 6), how |= MOVING; break;
        default: return;
    }
    for (uint32_t i = 0; i < n; ++i) find_shapes(mem_read32(list + i * 4), out, depth + 1, how);
}

/* The first face of a shape with a car's paint, which has 256 colours, or 0. */
static uint32_t painted(uint32_t shape) {
    uint32_t f = mem_read32(shape + 12);
    for (uint32_t i = 0; i < mem_read32(shape + 16) && in_game(f) && mem_read8(f + 2) >= 5; ++i, f += mem_read8(f + 2) * 4u)
        if ((mem_read8(f + 19) & 4) && (mem_read16(f + 22 + mem_read8(f + 1) * 4u) >> 7 & 3) == 1) return f;
    return 0;
}

/* The car's record with a shape for each state it can be in, or 0. */
static uint32_t car_of(uint32_t level, uint32_t id) {
    const uint32_t count = mem_read32(level + 0x14);
    for (uint32_t i = 0; i < count && i < 256; ++i) {
        uint32_t at = mem_read32(level + 0x18 + i * 4);
        if (!in_game(at) || mem_read8(at) != 1 || mem_read16(at + 2) != id) continue;
        for (int depth = 0; depth < 6 && in_game(at); ++depth) {
            if (mem_read8(at) == 9) return at;
            if (mem_read8(at) != 1 || (mem_read32(at + 20) & 0xFF) == 0) break;
            at = mem_read32(at + 24);
        }
    }
    return 0;
}

/* The lowest corner of a shape, and the first corner of its picture. */
static int32_t lowest(uint32_t shape, uint16_t clut, uint32_t* low_u, uint32_t* low_v) {
    int32_t ground = 32767;
    uint32_t f = mem_read32(shape + 12);
    for (uint32_t i = 0; i < mem_read32(shape + 16) && mem_read8(f + 2) >= 5; ++i, f += mem_read8(f + 2) * 4u) {
        const uint32_t uv = f + 16 + mem_read8(f + 1) * 4u;
        const int own = (mem_read8(f + 19) & 4) && mem_read16(uv + 2) == clut;
        for (uint32_t k = 0; k < (uint32_t)corners_of(f); ++k) {
            const int32_t z = (int16_t)mem_read16(mem_read32(shape + 4) + mem_read16(f + 4 + k * 2) * 8u + 4);
            const uint32_t u = mem_read8(uv + k * 4), v = mem_read8(uv + k * 4 + 1);
            if (z < ground) ground = z;
            if (own && u < *low_u) *low_u = u;
            if (own && v < *low_v) *low_v = v;
        }
    }
    return ground;
}

/* Puts the body and paint in a folder over a car of the level; slot: whose
   memory they go in. */
static void dress(uint32_t level, uint32_t id, const char* folder, uint32_t slot) {
    const uint32_t car = car_of(level, id);
    if (!car) return;
    const uint32_t states = mem_read8(car + 6);
    uint32_t body[8][2] = {{0}}, first = 0, low_u = 255, low_v = 255; /* near and far */
    Shapes shapes[8];
    for (uint32_t s = 0; s < states && s < 8; ++s) {
        memset(&shapes[s], 0, sizeof(shapes[s]));
        find_shapes(mem_read32(car + 8 + s * 4), &shapes[s], 0, 0);
        for (int i = 0; i < shapes[s].count; ++i) {
            const uint32_t m = shapes[s].at[i];
            if (mem_read32(m + 4) >= MODELS_AT) return; /* it has one already */
            uint32_t* best = &body[s][shapes[s].how[i] & FAR];
            if (!(shapes[s].how[i] & MOVING) && painted(m) && (!*best || mem_read32(m + 16) > mem_read32(*best + 16))) *best = m;
        }
        if (body[s][0] && !first) first = body[s][0];
    }
    if (!first) return;

    char path[1024];
    snprintf(path, sizeof(path), "%.900s/body.bin", folder);
    const uint32_t file = MODELS_AT + slot * MODEL_ROOM, size = load_file(path, file, MODEL_ROOM - 64);
    if (size < BODY_HEAD || mem_read32(file) != 0x314D544Eu) return;
    const uint32_t corners = mem_read32(file + 4), faces = mem_read32(file + 8), bytes = mem_read32(file + 12);
    if (corners > 0x8000 || bytes > MODEL_ROOM || faces > bytes / 20 || size != BODY_HEAD + corners * 16 + bytes * 2) return;

    /* The paint goes where the car's own is in this level. */
    const uint32_t sample = painted(first);
    const uint16_t clut = mem_read16(sample + 18 + mem_read8(sample + 1) * 4u), page = mem_read16(sample + 22 + mem_read8(sample + 1) * 4u);
    int32_t ground = lowest(first, clut, &low_u, &low_v);
    for (int i = 0; i < shapes[0].count; ++i) {
        uint32_t u = 255, v = 255; /* wheels and treads reach lower than the body */
        const int32_t z = painted(shapes[0].at[i]) ? lowest(shapes[0].at[i], 0, &u, &v) : ground;
        if (z < ground) ground = z;
    }
    low_u = low_u > 256 - PICTURE ? 256 - PICTURE : low_u & ~1u;
    if (low_v > 256 - PICTURE) low_v = 256 - PICTURE;
    static uint16_t picture[PICTURE * PICTURE / 2];
    for (uint32_t i = 0; i < 256; ++i) picture[i] = mem_read16(file + 16 + i * 2);
    gpu_put((clut & 63) * 16, clut >> 6 & 511, 256, 1, picture);
    for (uint32_t i = 0; i < PICTURE * PICTURE / 2; ++i) picture[i] = mem_read16(file + 16 + 512 + i * 2);
    gpu_put((page & 15) * 64 + (int)low_u / 2, (page & 16 ? 256 : 0) + (int)low_v, PICTURE / 2, PICTURE, picture);

    const uint32_t places = file + BODY_HEAD, shapes_at = places + corners * 16;
    for (uint32_t i = 0; i < corners * 2; ++i)
        mem_write16(places + i * 8 + 4, (uint16_t)((int16_t)mem_read16(places + i * 8 + 4) + ground));
    for (uint32_t f = shapes_at; f + 20 <= shapes_at + bytes * 2 && mem_read8(f + 2) >= 5; f += mem_read8(f + 2) * 4u) {
        const uint32_t uv = f + 16 + mem_read8(f + 1) * 4u;
        for (uint32_t k = 0; k < (uint32_t)corners_of(f); ++k) {
            mem_write8(uv + k * 4, (uint8_t)(mem_read8(uv + k * 4) + low_u));
            mem_write8(uv + k * 4 + 1, (uint8_t)(mem_read8(uv + k * 4 + 1) + low_v));
        }
        mem_write16(uv + 2, clut);
        mem_write16(uv + 6, page);
    }
    /* What is left of the car's own paint becomes a face with no size. */
    const uint32_t nothing = (shapes_at + bytes * 2 + 3) & ~3u;
    for (uint32_t i = 0; i < 32; i += 4) mem_write32(nothing + i, 0);
    mem_write8(nothing + 1, 4), mem_write8(nothing + 2, 8), mem_write8(nothing + 3, 8);
    mem_write32(nothing + 12, 0x44840000u), mem_write8(nothing + 19, 0x38);
    for (uint32_t s = 0; s < states && s < 8; ++s)
        for (int i = 0; i < shapes[s].count; ++i) {
            const uint32_t m = shapes[s].at[i];
            if (m == body[s][0] || m == body[s][1]) {
                mem_write32(m + 4, places + (s ? corners * 8 : 0));
                mem_write32(m + 12, shapes_at + (s ? bytes : 0));
                mem_write32(m + 16, faces);
            } else if (painted(m)) {
                mem_write32(m + 12, nothing);
                mem_write32(m + 16, 1);
            }
        }
}

void rt_import_body(CPUContext* ctx, uint32_t player, uint32_t computer, uint32_t level, uint32_t first_computer, uint32_t size) {
    s_setting_up = -1;
    int who = -1;
    if (ctx->ra == player) {
        const uint32_t n = mem_read16(ctx->s1 + 2);
        if (n < IMPORT_PLAYERS) who = (int)n;
    } else if (ctx->ra == computer) {
        const uint32_t from = ctx->s1 - first_computer;
        if (size && from % size == 0 && from / size < IMPORT_COMPUTERS) who = (int)(IMPORT_PLAYERS + from / size);
    } else {
        return;
    }
    if (who >= 0 && !s_folder[who][0]) who = -1;
    note_car(ctx->s1, who);  /* a special is told by the driver's record */
    s_setting_up = who;
    int file = 0;
    const int boss = ctx->ra == computer && ctx->a1 == 0xFFFFFFFFu && ctx->s1 >= first_computer + IMPORT_COMPUTERS * size ? boss_with("MINION", &file) : -1;
    if (who >= 0) dress(level, ctx->a1, s_folder[who], (uint32_t)who);
    if (boss >= 0) dress(level, 130, s_boss[boss].folder, DRIVERS);
}

/* ---- Games with a file for each kind of car ---- */

/* A kind of its own for each imported vehicle: the car whose special it has,
   and above it who drives it. */
#define KIND_OF(who) (((uint32_t)(who) + 1) << 8)
/* Where the drivers' names go, below the models. */
#define NAMES_AT (MODELS_AT - 0x1000u)
#define NAME_ROOM 32u

static struct {
    int on; /* a match, with a list made */
    uint32_t roster, kinds;
    uint32_t players;
} s_list;
static int s_making = -1; /* whose car is being made */

/* Whose vehicle a driver of the match has, by its place in the roster, or -1. */
static int who_is(uint32_t driver) {
    if (!s_list.on || driver >= 16) return -1;
    const uint32_t kind = mem_read32(s_list.roster + driver * 4);
    if (kind >= s_list.kinds || (driver >= s_list.players && is_boss(kind))) return -1;
    const uint32_t who = driver < s_list.players ? driver : IMPORT_PLAYERS + (driver - s_list.players) % IMPORT_COMPUTERS;
    return who < IMPORT_PLAYERS + IMPORT_COMPUTERS && (driver >= s_list.players || driver < IMPORT_PLAYERS) && s_folder[who][0] ? (int)who : -1;
}

/* The game's own car it counts as. */
static uint32_t kind_for(int who, uint32_t kind) {
    const int32_t* n = number_of(who, "special");
    return n && *n >= 0 && (uint32_t)*n < s_list.kinds ? (uint32_t)*n : kind;
}

static uint32_t driver_at(uint32_t addr) { return addr >= s_list.roster ? (addr - s_list.roster) / 4 : 16; }

void rt_import_list(uint32_t roster, uint32_t players, uint32_t kinds, uint32_t in_menu, uint32_t menu_value) {
    s_making = -1;
    s_list.roster = roster;
    s_list.kinds = kinds;
    s_list.players = mem_read32(players);
    s_list.on = mem_read32(in_menu) != menu_value;
    s_boss_loaded = -1;
    s_boss_taken = 0;
    for (uint32_t k = 0; k < s_list.players && k < IMPORT_PLAYERS; ++k) s_boss_taken |= is_boss(mem_read32(roster + k * 4));
}

uint32_t rt_import_listed(uint32_t addr) {
    const uint32_t kind = mem_read32(addr);
    const int who = who_is(driver_at(addr));
    return who < 0 ? kind : kind_for(who, kind) | KIND_OF(who);
}

uint32_t rt_import_file(uint32_t addr) {
    const uint32_t kind = mem_read32(addr);
    const int who = who_is(driver_at(addr));
    return who < 0 ? kind : kind_for(who, kind);
}

static uint32_t load_file(const char* path, uint32_t to, uint32_t room);

void rt_import_loaded(CPUContext* ctx, uint32_t table, uint32_t count) {
    if (!s_list.on) return;
    const uint32_t kind = mem_read32(table + mem_read32(count) * 8);
    uint32_t who = (kind >> 8) - 1;
    char path[1024];
    if (kind >> 8 == 0) {
        char name[16];
        int file = 0;
        snprintf(name, sizeof(name), "%u.CAR", (unsigned)kind);
        const int boss = boss_with(name, &file);
        if (boss < 0 || s_boss_taken || (s_boss_loaded >= 0 && s_boss_loaded != boss)) return;
        s_boss_loaded = boss;
        snprintf(path, sizeof(path), "%s/%s", s_boss[boss].folder, name);
        who = DRIVERS;
    } else {
        if (who >= DRIVERS || !s_folder[who][0]) return;
        snprintf(path, sizeof(path), "%s/car.bin", s_folder[who]);
    }
    const uint32_t to = MODELS_AT + who * MODEL_ROOM;
    if (load_file(path, to, MODEL_ROOM) < 24) return; /* the car it counts as, then */
    /* The sounds are those of the file the game loaded. */
    mem_write32(to + 20, ctx->a0 + mem_read32(ctx->a0 + 20) - to);
    ctx->a0 = to;
}

void rt_import_driver(CPUContext* ctx) {
    s_making = who_is(mem_read32(ctx->a1 + 8));
    note_car(ctx->a0, s_making);
    if (s_making >= 0) mem_write32(ctx->a1, kind_for(s_making, mem_read32(ctx->a1)));
}

void rt_import_lookup(CPUContext* ctx) {
    if (s_making >= 0 && ctx->a0 < s_list.kinds) ctx->a0 |= KIND_OF(s_making);
}

uint32_t rt_import_record(uint32_t addr) {
    const uint32_t kind = mem_read32(addr);
    const int who = who_is(mem_read32(addr - 4));
    return who < 0 || kind >= s_list.kinds ? kind : kind | KIND_OF(who);
}

uint32_t rt_import_name(uint32_t addr, uint32_t names) {
    const uint32_t kind = mem_read32(addr);
    const int who = who_is(mem_read32(addr - 4));
    if (who < 0 || !s_name[who][0]) return kind;
    /* The game reads the pointer at names + kind * 4: one of ours. */
    const uint32_t slot = NAMES_AT + (uint32_t)who * NAME_ROOM;
    uint32_t n = 0;
    do mem_write8(slot + 4 + n, (uint8_t)s_name[who][n]);
    while (s_name[who][n++]);
    mem_write32(slot, slot + 4);
    return (slot - names) / 4;
}

uint32_t rt_import_shown_name(uint32_t name) {
    const int who = show_who();
    if (who < 0 || !s_name[who][0]) return name;
    const uint32_t to = NAMES_AT + (uint32_t)who * NAME_ROOM + 4;
    uint32_t n = 0;
    do mem_write8(to + n, (uint8_t)s_name[who][n]);
    while (s_name[who][n++]);
    return to;
}

void rt_import_cars(uint32_t names, uint32_t players, uint32_t count) {
    const uint32_t people = mem_read32(players);
    uint32_t cars = mem_read32(count);
    if (cars > 16) cars = 16;
    s_boss_taken = 0;
    for (uint32_t k = 0; k < cars; ++k) {
        const uint32_t who = k < people ? k : IMPORT_PLAYERS + (k - people) % IMPORT_COMPUTERS;
        if (s_boss_names[0]) {
            char name[40];
            uint32_t n = 0;
            const uint32_t at = mem_read32(names + k * 4);
            name[n++] = '|';
            for (uint8_t c; n < 37 && (c = mem_read8(at + n - 1)) != 0;) name[n++] = (char)c;
            name[n++] = '|';
            name[n] = 0;
            if (strstr(s_boss_names, name)) {
                if (k >= people) continue;
                s_boss_taken = 1;
            }
        }
        if ((k < people && k >= IMPORT_PLAYERS) || !s_folder[who][0] || !s_driver[who][0] || !s_size[who]) continue;
        const uint32_t to = NAMES_AT + who * NAME_ROOM;
        uint32_t n = 0;
        do mem_write8(to + n, (uint8_t)s_driver[who][n]);
        while (s_driver[who][n++]);
        mem_write32(names + k * 4, to);
    }
}

static uint8_t bcd(uint32_t v) { return (uint8_t)(v / 10 << 4 | v % 10); }

static int found(CPUContext* ctx, uint32_t to, uint32_t lba, uint32_t size) {
    const uint32_t sector = lba + 150; /* positions count from two seconds before the data */
    mem_write8(to, bcd(sector / 75 / 60));
    mem_write8(to + 1, bcd(sector / 75 % 60));
    mem_write8(to + 2, bcd(sector % 75));
    mem_write8(to + 3, 0);
    mem_write32(to + 4, size);
    ctx->v0 = 1;
    return 1;
}

int rt_import_find(CPUContext* ctx, uint32_t name, uint32_t to) {
    /* Its name is NTM and the number of the vehicle: \DATA\NTM3.MR;1. Or N,
       who drives it, and G for the small one: \CRG\N3G.PSX;1. */
    uint32_t at = name;
    for (uint32_t i = 0; i < 64; ++i) {
        const uint8_t c = mem_read8(name + i);
        if (!c) break;
        if (c == '\\' || c == '/' || c == ':') at = name + i + 1;
    }
    char file_name[16];
    size_t length = 0;
    for (uint8_t c; length + 1 < sizeof(file_name) && (c = mem_read8(at + (uint32_t)length)) != 0 && c != ';';) file_name[length++] = (char)c;
    file_name[length] = 0;
    int part = 0;
    const int boss = boss_with(file_name, &part);
    if (boss >= 0 && !s_boss_taken && s_boss[boss].size[part]) return found(ctx, to, s_boss[boss].lba[part], s_boss[boss].size[part]);
    /* The whole name: a game can have files of its own that start the same. */
    const uint32_t driver = (uint32_t)file_name[1] - '0';
    const int small = strcmp(file_name + (length < 2 ? length : 2), "G.PSX") == 0;
    if (file_name[0] == 'N' && driver < DRIVERS && (small || strcmp(file_name + 2, ".PSX") == 0)) {
        const uint32_t file = driver + (small ? DRIVERS : 0);
        return s_size[file] ? found(ctx, to, s_lba[file], s_size[file]) : 0;
    }
    if (strncmp(file_name, "NTM", 3) != 0) return 0;
    int32_t number = 0;
    for (at += 3; mem_read8(at) >= '0' && mem_read8(at) <= '9' && number < 10000; ++at) number = number * 10 + mem_read8(at) - '0';
    for (int who = 0; who < IMPORT_PLAYERS + IMPORT_COMPUTERS; ++who) {
        const int32_t* own = number_of(who, "file");
        if (!s_size[who] || !own || *own != number) continue;
        return found(ctx, to, s_lba[who], s_size[who]);
    }
    return 0;
}

void rt_import_match(CPUContext* ctx, uint32_t players, uint32_t computers, uint32_t count, uint32_t bosses) {
    const uint32_t others = mem_read32(count), pair = mem_read32(players + 4) != 0xFFFFFFFFu;
    s_ordered = 0;
    s_order_players = 1 + pair;
    /* The list is words, the cars' being CAR\AX or CRG\AXG. */
    for (uint32_t at = ctx->a0, end = at + 160; at < end && mem_read8(at); ++at) {
        const int small = mem_read8(at + 1) == 'R';
        if (mem_read8(at) != 'C' || mem_read8(at + 1) != (small ? 'R' : 'A') || mem_read8(at + 2) != (small ? 'G' : 'R') || mem_read8(at + 3) != '\\') continue;
        const uint32_t place = s_ordered, first = 1 + pair;
        if (place >= DRIVERS || place >= first + others) break;
        const int who = place < first ? (int)place : (int)(IMPORT_PLAYERS + (place - first) % IMPORT_COMPUTERS);
        const uint32_t kind = place < first ? players + place * 4 : computers + (place - first) * 4;
        const int32_t* as = number_of(who, "special");
        const int ours = mem_read32(kind) < bosses && s_folder[who][0] && as && s_size[who + (small ? DRIVERS : 0)];
        s_order[s_ordered++] = ours ? who : -1;
        if (ours) {
            mem_write32(kind, (uint32_t)*as);
            mem_write8(at + 4, 'N');
            mem_write8(at + 5, (uint8_t)('0' + who));
        }
        at += 4;
    }
}

void rt_import_take(CPUContext* ctx, uint32_t first, uint32_t size, uint32_t copy, int computer) {
    const uint32_t place = ctx->a1 + (computer ? s_order_players : 0);
    if (ctx->a1 < DRIVERS && place < s_ordered) ctx->a3 = mem_read8(first + place * size + copy);
}

void rt_import_numbers(CPUContext* ctx, uint32_t first, uint32_t size) {
    const uint32_t n = ctx->a0 >= first ? (ctx->a0 - first) / size : s_ordered;
    s_setting_up = n < s_ordered ? s_order[n] : -1;
    note_car(ctx->a0, s_setting_up);
}

void imports_use_disc(PsxDisc* disc) {
    if (s_files[0]) psx_disc_replace_files(disc, s_files, NULL);
    memset(s_size, 0, sizeof(s_size));
    for (int file = 0; file < 2 * DRIVERS; ++file) {
        const int small = file >= DRIVERS, who = file % DRIVERS;
        if (!s_folder[who][0] || !number_of(who, small ? "small" : "file")) continue;
        char path[1024];
        snprintf(path, sizeof(path), small ? "%s/small.bin" : "%s/car.bin", s_folder[who]);
        for (int k = small ? DRIVERS : 0; k < file; ++k)
            if (s_size[k] && strcmp(s_folder[k % DRIVERS], s_folder[who]) == 0) s_lba[file] = s_lba[k], s_size[file] = s_size[k];
        if (!s_size[file] && !psx_disc_add_file(disc, path, &s_lba[file], &s_size[file])) {
            printf("[nativetm] imported vehicle: no %s, using the game's own\n", path);
            s_size[file] = 0;
        }
    }
    for (int b = 0; b < IMPORT_BOSSES; ++b)
        for (int k = 0; k < BOSS_FILES; ++k) {
            char path[1024];
            s_boss[b].size[k] = 0;
            if (!s_boss[b].folder[0] || !s_boss[b].file[k][0]) continue;
            snprintf(path, sizeof(path), "%s/%s", s_boss[b].folder, s_boss[b].file[k]);
            if (!psx_disc_add_file(disc, path, &s_boss[b].lba[k], &s_boss[b].size[k])) s_boss[b].size[k] = 0;
        }
}

static void add_bosses(const char* which) {
    s_boss_kinds = 0;
    s_boss_names[0] = 0;
    if (which[0] >= '0' && which[0] <= '9') {
        for (const char* p = which; *p;) {
            char* end = NULL;
            const long n = strtol(p, &end, 10);
            if (end == p) break;
            if (n >= 0 && n < 32) s_boss_kinds |= 1u << n;
            p = *end ? end + 1 : end;
        }
    } else {
        snprintf(s_boss_names, sizeof(s_boss_names), "|%s|", which);
    }
}

static void add_boss(int b, const char* folder) {
    memset(&s_boss[b], 0, sizeof(s_boss[b]));
    snprintf(s_boss[b].folder, sizeof(s_boss[b].folder), "%s", folder);
    read_engine(DRIVERS + b, folder);
    char path[1024], line[128];
    snprintf(path, sizeof(path), "%s/numbers.txt", folder);
    FILE* f = fopen(path, "r");
    if (!f) return;
    for (int k = 0; k < BOSS_FILES && fgets(line, sizeof(line), f);)
        if (sscanf(line, " replaces = %15[A-Z0-9._]", s_boss[b].file[k]) == 1) ++k;
    fclose(f);
}

int imports_add(const char* text, char* err, int err_len) {
    const char* eq = strchr(text, '=');
    if (strncmp(text, "files=", 6) == 0 && text[6] && strlen(text + 6) < sizeof(s_files)) {
        snprintf(s_files, sizeof(s_files), "%s", text + 6);
        return 0;
    }
    if (strncmp(text, "bosses=", 7) == 0) {
        add_bosses(text + 7);
        return 0;
    }
    if (text[0] == 'b' && text[1] >= '1' && text[1] < '1' + IMPORT_BOSSES && text[2] == '=' && text[3] && strlen(text + 3) < sizeof(s_boss[0].folder)) {
        add_boss(text[1] - '1', text + 3);
        mem_use_imports(1);
        return 0;
    }
    const int computer = text[0] == 'c' || text[0] == 'C';
    char* end = NULL;
    const long n = strtol(text + computer, &end, 10);
    if (!eq || end != eq || !eq[1] || n < 1 || n > (computer ? IMPORT_COMPUTERS : IMPORT_PLAYERS) ||
        strlen(eq + 1) >= sizeof(s_folder[0])) {
        snprintf(err, (size_t)err_len, "--vehicle takes 1, 2, c1 to c8 or b1 to b8, then = and the vehicle's folder");
        return -1;
    }
    const int who = (int)n - 1 + (computer ? IMPORT_PLAYERS : 0);
    snprintf(s_folder[who], sizeof(s_folder[0]), "%s", eq + 1);
    read_numbers(who);
    read_engine(who, s_folder[who]);
    if (who < IMPORT_PLAYERS) {
        char shown[1100];
        snprintf(shown, sizeof(shown), "%.1000s/shown.bin", s_folder[who]);
        show_read(who, shown);
        show_called(who, s_name[who]);
    }
    mem_use_imports(1);
    return 0;
}

void imports_clear(void) {
    show_clear();
    spu_forget_own();
    for (int k = 0; k < DRIVERS + IMPORT_BOSSES; ++k) free(s_engine[k]), s_engine[k] = NULL;
    memset(s_folder, 0, sizeof(s_folder));
    memset(s_number, 0, sizeof(s_number));
    s_setting_up = s_firing = -1;
    memset(s_car, 0, sizeof(s_car));
    memset(s_name, 0, sizeof(s_name));
    memset(s_driver, 0, sizeof(s_driver));
    memset(s_size, 0, sizeof(s_size));
    s_files[0] = 0;
    memset(s_boss, 0, sizeof(s_boss));
    s_boss_kinds = 0;
    s_boss_names[0] = 0;
    s_boss_loaded = -1;
    s_boss_taken = 0;
    memset(&s_list, 0, sizeof(s_list));
    s_making = -1;
    s_ordered = 0;
}

/* Copies folder/name into memory, or a boss's file of that name; name is what follows the last slash of the
   name the game asked for, without a version number. Returns its size, or 0. */
static uint32_t load(const char* folder, int computer, uint32_t name_at, uint32_t to, uint32_t room) {
    char path[1024], name[16];
    size_t n = 0;
    for (uint32_t i = 0; i < 128; ++i) {
        const char c = (char)mem_read8(name_at + i);
        if (c == 0 || c == ';') break;
        if (c == '\\' || c == '/' || c == ':') n = 0;
        else if (n + 1 < sizeof(name)) name[n++] = c;
    }
    name[n] = 0;
    if (n == 0 || name[0] == '.') return 0;
    int file = 0;
    const int boss = computer ? boss_with(name, &file) : -1;
    if (boss >= 0) folder = s_boss[boss].folder;
    if (!folder[0]) return 0;
    snprintf(path, sizeof(path), "%s/%s", folder, name);
    return load_file(path, to, room);
}

/* Copies a file into memory. Returns its size, or 0. */
static uint32_t load_file(const char* path, uint32_t to, uint32_t room) {
    FILE* f = fopen(path, "rb");
    if (!f) return 0; /* the game's own, then */
    uint8_t block[4096];
    uint32_t size = 0;
    for (size_t got; size < room && (got = fread(block, 1, sizeof(block), f)) > 0;)
        for (size_t i = 0; i < got && size < room; ++i) mem_write8(to + size++, block[i]);
    fclose(f);
    return size;
}

int rt_import(CPUContext* ctx, uint32_t textures, uint32_t computer_textures, uint32_t models,
              uint32_t computer_models) {
    const uint32_t from = ctx->ra;
    const int model = from == models || from == computer_models;
    if (!model && from != textures && from != computer_textures) return 0;
    const int computer = from == computer_textures || from == computer_models;
    if (ctx->s1 >= (uint32_t)(computer ? IMPORT_COMPUTERS : IMPORT_PLAYERS)) return 0;
    const uint32_t who = ctx->s1 + (computer ? IMPORT_PLAYERS : 0);
    const uint32_t to = model ? MODELS_AT + who * MODEL_ROOM : ctx->a0;
    const uint32_t size = load(s_folder[who], computer, ctx->a1, to, model ? MODEL_ROOM : TEXTURE_ROOM);
    if (size == 0) return 0;
    if (model) ctx->s0 = to;
    ctx->v0 = model ? 0 : size;
    return 1;
}
