#include "menu_script.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "input_script.h"
#include "psx_runtime.h"

enum { WAIT, PRESS, UNTIL, PLAYERS };

static int fail(char* err, size_t size, const char* what, const char* step) {
    snprintf(err, size, "menu script: %s in \"%s\"", what, step);
    return 0;
}

/* The next word of *p, or 0 at the end. */
static int word(const char** p, char* out, size_t size) {
    while (**p == ' ') ++*p;
    size_t n = 0;
    while (**p && **p != ' ') {
        if (n + 1 < size) out[n++] = **p;
        ++*p;
    }
    out[n] = 0;
    return n > 0;
}

static int number(const char* s, long long* out) {
    char* end;
    *out = strtoll(s, &end, 0);
    return *s && !*end;
}

static int parse_cond(const char** p, MenuStep* s) {
    static const char* const types[] = {"u8", "u16", "u32", "s8", "s16", "s32"};
    static const char* const ops[] = {"==", "!=", "<", "<=", ">", ">="};
    char type[8], addr[24], op[8], value[24], extra[8];
    if (!word(p, type, sizeof type) || !word(p, addr, sizeof addr) || !word(p, op, sizeof op) ||
        !word(p, value, sizeof value) || word(p, extra, sizeof extra))
        return 0;
    int t = 0, o = 0;
    while (t < 6 && strcmp(types[t], type) != 0) ++t;
    while (o < 6 && strcmp(ops[o], op) != 0) ++o;
    long long a, v;
    if (t == 6 || o == 6 || !number(addr, &a) || !number(value, &v)) return 0;
    if (a < 0x80000000ll || a > 0x801FFFFFll) return 0;
    s->bytes = (uint8_t)(1 << t % 3);
    s->is_signed = t >= 3;
    s->op = (uint8_t)o;
    s->addr = (uint32_t)a;
    s->value = (int32_t)v;
    return 1;
}

static int holds(const MenuStep* s) {
    int64_t v = s->bytes == 1 ? mem_read8(s->addr) : s->bytes == 2 ? mem_read16(s->addr) : mem_read32(s->addr);
    if (s->is_signed) v = s->bytes == 1 ? (int8_t)v : s->bytes == 2 ? (int16_t)v : (int32_t)v;
    const int64_t w = s->is_signed ? s->value : (int64_t)(uint32_t)s->value;
    switch (s->op) {
        case 0: return v == w;
        case 1: return v != w;
        case 2: return v < w;
        case 3: return v <= w;
        case 4: return v > w;
        default: return v >= w;
    }
}

int menu_script_parse(const char* text, uint32_t level, MenuScript* m, char* err, size_t err_size) {
    memset(m, 0, sizeof *m);
    m->pick_frames = MENU_PICK_FRAMES;
    while (*text) {
        char step[200], w[32];
        size_t n = strcspn(text, ",");
        if (n >= sizeof step) return fail(err, err_size, "too long a step", "...");
        memcpy(step, text, n);
        step[n] = 0;
        text += n + (text[n] == ',');
        const char* p = step;
        if (!word(&p, w, sizeof w)) continue;
        if (m->steps == MENU_STEPS) return fail(err, err_size, "too many steps", step);
        MenuStep s;
        memset(&s, 0, sizeof s);
        long long v;
        if (strcmp(w, "wait") == 0) {
            if (!word(&p, w, sizeof w) || !number(w, &v) || v < 1 || v > 100000) return fail(err, err_size, "bad wait", step);
            s.kind = WAIT;
            s.count = (uint32_t)v;
        } else if (strcmp(w, "until") == 0) {
            s.kind = UNTIL;
            if (!parse_cond(&p, &s)) return fail(err, err_size, "bad condition", step);
        } else if (strcmp(w, "players") == 0) {
            s.kind = PLAYERS;
            for (;;) {
                if (!word(&p, w, sizeof w)) return fail(err, err_size, "players needs until", step);
                if (strcmp(w, "until") == 0) break;
                const uint16_t b = input_script_button(w);
                if (!b) return fail(err, err_size, "unknown button", step);
                s.buttons |= b;
            }
            if (!parse_cond(&p, &s)) return fail(err, err_size, "bad condition", step);
        } else {
            s.kind = PRESS;
            s.count = 1;
            if (strcmp(w, "p2") == 0) {
                s.port = 1;
                if (!word(&p, w, sizeof w)) return fail(err, err_size, "no button", step);
            }
            s.buttons = input_script_button(w);
            if (!s.buttons) return fail(err, err_size, "unknown button", step);
            if (word(&p, w, sizeof w)) {
                if (strcmp(w, "xlevel") == 0) s.count = level;
                else if (w[0] == 'x' && number(w + 1, &v) && v >= 0 && v <= 100) s.count = (uint32_t)v;
                else return fail(err, err_size, "bad count", step);
            }
        }
        while (*p == ' ') ++p;
        if (*p) return fail(err, err_size, "something extra", step);
        m->step[m->steps++] = s;
    }
    return 1;
}

static int over(const MenuScript* m, const MenuStep* s) {
    switch (s->kind) {
        case WAIT: return m->frame >= s->count;
        case PRESS: return m->frame >= s->count * (MENU_PRESS + MENU_GAP);
        default: return holds(s);
    }
}

int menu_script_frame(MenuScript* m, uint16_t buttons[2]) {
    while (m->at < m->steps && over(m, &m->step[m->at])) {
        ++m->at;
        m->frame = 0;
        m->picked = 0;
    }
    if (m->at >= m->steps) {
        buttons[0] &= (uint16_t)~RT_PAD_START;
        buttons[1] &= (uint16_t)~RT_PAD_START;
        return 0;
    }
    const MenuStep* s = &m->step[m->at];
    const uint32_t f = m->frame++;
    if (s->kind == PLAYERS) {
        buttons[0] &= s->buttons;
        buttons[1] &= s->buttons;
        if (!m->picked && f < m->pick_frames && ((buttons[0] | buttons[1]) & RT_PAD_CROSS)) {
            m->picked = 1;
            m->frame = 0;
        }
        if (f >= m->pick_frames) {
            /* Time is up: take what is shown, or the next one if that one
               can't be taken (a car that is still locked). */
            const uint32_t t = (f - m->pick_frames) % 240;
            const uint16_t b = t < MENU_PRESS ? RT_PAD_CROSS : t >= 180 && t < 180 + MENU_PRESS ? RT_PAD_RIGHT : 0;
            buttons[0] = buttons[1] = b & s->buttons;
        }
    } else {
        buttons[0] = buttons[1] = 0;
        if (s->kind == PRESS && f % (MENU_PRESS + MENU_GAP) < MENU_PRESS) buttons[s->port] = s->buttons;
    }
    const uint32_t limit = s->kind == PLAYERS ? 2 * MENU_STUCK_FRAMES : MENU_STUCK_FRAMES;
    return s->kind >= UNTIL && f >= limit ? -1 : 0;
}

int menu_script_busy(const MenuScript* m) { return m->at < m->steps && m->step[m->at].kind != PLAYERS; }
