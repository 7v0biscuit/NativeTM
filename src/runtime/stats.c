#include "stats.h"
#include "imports.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const RecompStat* s_stats;
static uint32_t s_count;
static uint8_t* s_set; /* s_count of each */
static int32_t* s_value;

#define STAT_MISSING 0xFFu /* bytes: this disc doesn't have it */

uint32_t rt_stat(uint32_t index, uint32_t value) {
    uint32_t own;
    if (imports_number(index, &own)) return own;
    if (index >= s_count || !s_set[index]) return value;
    /* Code from the disc: other code can be loaded at the same address. */
    if (s_stats[index].file && value != (uint32_t)s_stats[index].original) return value;
    return (uint32_t)s_value[index];
}

const RecompStat* stats_read_originals(const RecompStat* stats, uint32_t count, PsxDisc* disc,
                                       void (*log)(const char*)) {
    char msg[512];
    static RecompStat* s_own;
    free(s_own);
    s_own = calloc(count ? count : 1, sizeof *s_own);
    if (!s_own) return stats;
    for (uint32_t i = 0; i < count; ++i) {
        RecompStat* s = &s_own[i];
        *s = stats[i];
        if (!s->file) continue;
        const int code = s->bytes == 0;
        const uint32_t size = code ? 4 : s->bytes & 0xFFu;
        uint8_t b[4] = {0};
        int ok = disc && size <= 4 && psx_disc_file_bytes(disc, s->file, code ? s->offset : s->addr, b, size, 0);
        const uint32_t v = b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
        const int unsigned_load = (v >> 21) == (0x0Du << 5); /* ori rt, zero, number */
        if (code && !unsigned_load && (v >> 21) != (0x09u << 5)) ok = 0; /* addiu rt, zero, number */
        if (!ok) {
            snprintf(msg, sizeof msg, "%s: this disc has no such number in %s", s->name, s->file);
            log(msg);
            s->bytes = STAT_MISSING;
            continue;
        }
        if (code) {
            s->original = unsigned_load ? (int32_t)(v & 0xFFFFu) : (int16_t)v;
            continue;
        }
        const int sign = (s->bytes & RECOMP_COND_SIGNED) != 0;
        s->original = size == 1 && sign ? (int8_t)v : size == 2 && sign ? (int16_t)v : (int32_t)v;
    }
    return s_own;
}

static char* trim(char* s) {
    while (isspace((unsigned char)*s)) ++s;
    char* e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) --e;
    *e = 0;
    return s;
}

int stats_load(const RecompStat* stats, uint32_t count, const char* path, void (*log)(const char*)) {
    char line[256], group[64] = "", msg[512], name[192];
    free(s_set);
    free(s_value);
    s_set = calloc(count ? count : 1, sizeof *s_set);
    s_value = calloc(count ? count : 1, sizeof *s_value);
    s_stats = stats;
    s_count = s_set && s_value ? count : 0;
    FILE* f = fopen(path, "rb");
    if (!f) {
        snprintf(msg, sizeof msg, "cannot read %s", path);
        log(msg);
        return -1;
    }
    for (int n = 1; fgets(line, sizeof line, f); ++n) {
        char* hash = strchr(line, '#');
        if (hash) *hash = 0;
        char* s = trim(line);
        if (!*s) continue;
        const size_t len = strlen(s);
        if (s[0] == '[' && s[len - 1] == ']') {
            s[len - 1] = 0;
            snprintf(group, sizeof group, "%s", trim(s + 1));
            continue;
        }
        char* eq = strchr(s, '=');
        if (!eq) {
            snprintf(msg, sizeof msg, "line %d: expected name = number", n);
            log(msg);
            continue;
        }
        *eq = 0;
        snprintf(name, sizeof name, "%s.%.120s", group, trim(s));
        uint32_t i = 0;
        while (i < s_count && strcmp(stats[i].name, name) != 0) ++i;
        if (i == s_count) {
            snprintf(msg, sizeof msg, "line %d: this game has no %s", n, name);
            log(msg);
            continue;
        }
        const char* text = trim(eq + 1);
        char* end = NULL;
        const long long v = strtoll(text, &end, 10);
        const uint32_t size = stats[i].bytes & 0xFFu;
        if (size == STAT_MISSING) continue; /* already reported */
        const long long low = size == 1 ? -128 : size == 2 ? -32768 : INT32_MIN;
        const long long high = size == 1 ? 255 : size == 2 ? 65535 : INT32_MAX;
        if (end == text || *end || v < low || v > high) {
            snprintf(msg, sizeof msg, "line %d: %s needs a whole number from %lld to %lld", n, name, low, high);
            log(msg);
            continue;
        }
        /* Every place this stat is kept; they are next to each other. */
        for (; i < s_count && strcmp(stats[i].name, name) == 0; ++i) {
            s_set[i] = 1;
            s_value[i] = (int32_t)v;
        }
    }
    fclose(f);
    int changed = 0;
    for (uint32_t i = 0; i < s_count; ++i) {
        if (!s_set[i] || (i > 0 && strcmp(stats[i].name, stats[i - 1].name) == 0)) continue;
        ++changed;
        snprintf(msg, sizeof msg, "%s = %d (was %d)", stats[i].name, (int)s_value[i], (int)stats[i].original);
        log(msg);
    }
    return changed;
}

void stats_apply_memory(void) {
    for (uint32_t i = 0; i < s_count; ++i) {
        if (!s_set[i] || s_stats[i].file) continue;
        switch (s_stats[i].bytes & 0xFFu) {
            case 1: mem_write8(s_stats[i].addr, (uint8_t)s_value[i]); break;
            case 2: mem_write16(s_stats[i].addr, (uint16_t)s_value[i]); break;
            case 4: mem_write32(s_stats[i].addr, (uint32_t)s_value[i]); break;
            default: break; /* set by an instruction: rt_stat() */
        }
    }
}

void stats_apply_disc(PsxDisc* disc) {
    for (uint32_t i = 0; disc && i < s_count; ++i) {
        if (!s_set[i] || !s_stats[i].file) continue;
        const uint32_t v = (uint32_t)s_value[i], size = s_stats[i].bytes & 0xFFu;
        uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
        if (size && size <= 4) psx_disc_file_bytes(disc, s_stats[i].file, s_stats[i].addr, b, size, 1);
    }
}

int stats_write_new(const RecompStat* stats, uint32_t count, const char* path) {
    FILE* f = fopen(path, "rb");
    if (f) {
        fclose(f);
        return 0;
    }
    f = fopen(path, "wb");
    if (!f) return 0;
    fputs("# Vehicle and weapon stats for this game, with their original numbers.\n"
          "# To change one, remove the # in front of it and edit the number, then\n"
          "# start the game again. What each one does: docs/modding.md\n",
          f);
    size_t group = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const char* name = stats[i].name;
        if (i > 0 && strcmp(name, stats[i - 1].name) == 0) continue; /* another place for the same one */
        const char* dot = strchr(name, '.');
        const size_t len = dot ? (size_t)(dot - name) : 0;
        if (i == 0 || len != group || strncmp(name, stats[i - 1].name, len + 1) != 0)
            fprintf(f, "\n[%.*s]\n", (int)len, name);
        group = len;
        fprintf(f, "#%s = %d\n", name + (dot ? len + 1 : 0), (int)stats[i].original);
    }
    return fclose(f) == 0;
}
