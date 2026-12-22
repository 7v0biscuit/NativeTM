#include "imports.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Models go at the top of the extra memory, half a megabyte for each driver. */
#define MODELS_AT  0x80300000u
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

static const int32_t* number_of(int who, const char* name);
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
    while (n < NUMBERS && fgets(line, sizeof(line), f))
        if (sscanf(line, " %31[a-z0-9_] = %ld", s_number[who][n].name, &value) == 2) s_number[who][n++].value = (int32_t)value;
        else s_number[who][n].name[0] = 0;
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
        /* The list counts cars from 0, the call from 2 and in sixteens. */
        const uint32_t kinds = mem_read8(drivers + 5);
        for (uint32_t k = 0; k < kinds && k < IMPORT_COMPUTERS; ++k)
            if (((uint32_t)mem_read8(drivers + 10 + k) + 2) << 4 == ctx->a1) {
                if (s_folder[IMPORT_PLAYERS + k][0]) s_setting_up = (int)(IMPORT_PLAYERS + k);
                break;
            }
        note_car(ctx->s0, s_setting_up);
    }
}

int imports_add(const char* text, char* err, int err_len) {
    const char* eq = strchr(text, '=');
    const int computer = text[0] == 'c' || text[0] == 'C';
    char* end = NULL;
    const long n = strtol(text + computer, &end, 10);
    if (!eq || end != eq || !eq[1] || n < 1 || n > (computer ? IMPORT_COMPUTERS : IMPORT_PLAYERS) ||
        strlen(eq + 1) >= sizeof(s_folder[0])) {
        snprintf(err, (size_t)err_len, "--vehicle takes 1, 2 or c1 to c8, then = and the vehicle's folder");
        return -1;
    }
    const int who = (int)n - 1 + (computer ? IMPORT_PLAYERS : 0);
    snprintf(s_folder[who], sizeof(s_folder[0]), "%s", eq + 1);
    read_numbers(who);
    mem_use_extra(1);
    return 0;
}

void imports_clear(void) {
    memset(s_folder, 0, sizeof(s_folder));
    memset(s_number, 0, sizeof(s_number));
    s_setting_up = s_firing = -1;
    memset(s_car, 0, sizeof(s_car));
}

/* Copies folder/name into memory; name is what follows the last slash of the
   name the game asked for, without a version number. Returns its size, or 0. */
static uint32_t load(const char* folder, uint32_t name_at, uint32_t to, uint32_t room) {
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
    snprintf(path, sizeof(path), "%s/%s", folder, name);
    FILE* f = fopen(path, "rb");
    if (!f) {
        printf("[nativetm] imported vehicle: no %s, using the game's own\n", path);
        return 0;
    }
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
    if (!s_folder[who][0]) return 0;
    const uint32_t to = model ? MODELS_AT + who * MODEL_ROOM : ctx->a0;
    const uint32_t size = load(s_folder[who], ctx->a1, to, model ? MODEL_ROOM : TEXTURE_ROOM);
    if (size == 0) return 0;
    if (model) ctx->s0 = to;
    ctx->v0 = model ? 0 : size;
    return 1;
}
