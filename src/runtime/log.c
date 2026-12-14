#include <stdio.h>
#include <string.h>

#include "psx_runtime.h"

#define LOG_SLOTS 4096

typedef struct {
    const char* fmt;
    uint32_t value;
} LogKey;

static LogKey g_seen[LOG_SLOTS];
static int g_seen_count;

void rt_log_once(const char* fmt, uint32_t value) {
    int i;
    for (i = 0; i < g_seen_count; ++i)
        if (g_seen[i].fmt == fmt && g_seen[i].value == value) return;
    if (g_seen_count < LOG_SLOTS) {
        g_seen[g_seen_count].fmt = fmt;
        g_seen[g_seen_count].value = value;
        ++g_seen_count;
    }
    fputs("[nativetm] ", stderr);
    fprintf(stderr, fmt, value);
    fputc('\n', stderr);
}
