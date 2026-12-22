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
    char* folder = s_folder[(int)n - 1 + (computer ? IMPORT_PLAYERS : 0)];
    snprintf(folder, sizeof(s_folder[0]), "%s", eq + 1);
    mem_use_extra(1);
    return 0;
}

void imports_clear(void) { memset(s_folder, 0, sizeof(s_folder)); }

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
