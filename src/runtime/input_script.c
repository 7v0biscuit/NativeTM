#include "input_script.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "psx_runtime.h"

static const struct {
    const char* name;
    uint16_t bit;
} k_buttons[] = {
    {"select", RT_PAD_SELECT}, {"l3", RT_PAD_L3},       {"r3", RT_PAD_R3},
    {"start", RT_PAD_START},   {"up", RT_PAD_UP},       {"right", RT_PAD_RIGHT},
    {"down", RT_PAD_DOWN},     {"left", RT_PAD_LEFT},   {"l2", RT_PAD_L2},
    {"r2", RT_PAD_R2},         {"l1", RT_PAD_L1},       {"r1", RT_PAD_R1},
    {"triangle", RT_PAD_TRIANGLE}, {"circle", RT_PAD_CIRCLE},
    {"cross", RT_PAD_CROSS},   {"square", RT_PAD_SQUARE},
};

uint16_t input_script_button(const char* name) {
    for (size_t i = 0; i < sizeof k_buttons / sizeof k_buttons[0]; ++i)
        if (strcmp(name, k_buttons[i].name) == 0) return k_buttons[i].bit;
    return 0;
}

static int fail(char* err, size_t n, FILE* f, InputScript* s, const char* msg, int line, const char* word) {
    snprintf(err, n, "input script line %d: %s%s%s", line, msg, word ? " " : "", word ? word : "");
    if (f) fclose(f);
    input_script_free(s);
    return 0;
}

int input_script_load(const char* path, InputScript* s, char* err, size_t n) {
    s->steps = NULL;
    s->count = 0;
    FILE* f = fopen(path, "r");
    if (!f) {
        snprintf(err, n, "can't open input script %s", path);
        return 0;
    }
    size_t cap = 0;
    uint32_t last = 0;
    char buf[512];
    for (int line = 1; fgets(buf, sizeof buf, f); ++line) {
        char* tok = strtok(buf, " \t\r\n");
        if (!tok || tok[0] == '#') continue;
        char* end;
        unsigned long frame = strtoul(tok, &end, 10);
        if (*end) return fail(err, n, f, s, "expected a frame number, got", line, tok);
        if (s->count && frame < last) return fail(err, n, f, s, "frame goes backwards", line, NULL);
        InputStep st = {(uint32_t)frame, 0, 0};
        while ((tok = strtok(NULL, " \t\r\n")) != NULL) {
            if (strcmp(tok, "p1") == 0) { st.port = 0; continue; }
            if (strcmp(tok, "p2") == 0) { st.port = 1; continue; }
            if (strcmp(tok, "none") == 0) continue;
            const uint16_t b = input_script_button(tok);
            if (!b) return fail(err, n, f, s, "unknown button", line, tok);
            st.buttons |= b;
        }
        if (s->count == cap) {
            cap = cap ? cap * 2 : 16;
            InputStep* grown = (InputStep*)realloc(s->steps, cap * sizeof *grown);
            if (!grown) return fail(err, n, f, s, "out of memory", line, NULL);
            s->steps = grown;
        }
        s->steps[s->count++] = st;
        last = (uint32_t)frame;
    }
    fclose(f);
    return 1;
}

uint16_t input_script_buttons(const InputScript* s, int port, uint32_t frame) {
    uint16_t held = 0;
    for (size_t i = 0; i < s->count && s->steps[i].frame <= frame; ++i)
        if (s->steps[i].port == port) held = s->steps[i].buttons;
    return held;
}

void input_script_free(InputScript* s) {
    free(s->steps);
    s->steps = NULL;
    s->count = 0;
}
