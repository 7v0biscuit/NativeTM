/* Car select shows an imported vehicle in place of the car it counts as.

   The game draws its car as ever, into the list of shapes for the next
   picture. While it does, this notes where the shapes go and which turn and
   place most of them get. When the list is drawn, those shapes are left out
   and the vehicle is drawn there instead, turned and placed the same way. A
   game that shows a flat picture has that one shape replaced. */
#include "show.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gpu.h"
#include "gpu_internal.h"
#include "imports.h"
#include "psx_runtime.h"

#define PLAYERS 2
#define NOTES 4   /* lists the game may have under way */
#define POSES 12  /* turns and places within one car */
#define OLD 12    /* pictures after which a note is out of date */

typedef struct {
    uint16_t v[4];
    uint8_t uv[4][2];
    uint16_t clut, page;
    uint32_t one_sided;
} Face;

typedef struct {
    int x, y, w, h;
    uint32_t points, faces;
    int16_t (*point)[4]; /* right, up, forward; the ground is 0 */
    Face* face;
    uint16_t* picture;
    char name[24];
} Shown;

typedef struct {
    float r[9], t[3], ofx, ofy, h;
    int uses;
} Pose;

typedef struct {
    int on, who;
    uint32_t from, to;
    Pose pose;
    uint32_t at; /* the picture it was made in */
} Note;

static Shown s_shown[PLAYERS];
static RecompShow s_place;
static Note s_note[NOTES];
static int s_next_note;
static Pose s_pose[POSES];
static int s_poses;
static uint32_t s_packets, s_list; /* where the game keeps the end of its shapes, or what the newest is linked to */
static int s_inside, s_who;
static uint32_t s_picture_number;
static int s_uploaded = -1;
static uint32_t s_uploaded_at;
int g_show_watch;

/* Exact places of the points of the shape being drawn, for the renderer. */
static int32_t s_exact[4][2];

static uint32_t word_in(const uint8_t* b) { return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24; }
static uint16_t half_in(const uint8_t* b) { return (uint16_t)(b[0] | b[1] << 8); }

static void forget(Shown* s) {
    free(s->point), free(s->face), free(s->picture);
    memset(s, 0, sizeof(*s));
}

void show_clear(void) {
    for (int k = 0; k < PLAYERS; ++k) forget(&s_shown[k]);
    memset(&s_place, 0, sizeof(s_place));
    memset(s_note, 0, sizeof(s_note));
    s_uploaded = -1;
    g_show_watch = s_inside = s_who = 0;
}

void show_place(const RecompShow* place) { s_place = *place; }

int show_read(int who, const char* path) {
    if (who < 0 || who >= PLAYERS) return 0;
    Shown* s = &s_shown[who];
    forget(s);
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    uint8_t head[20];
    uint8_t* rest = NULL;
    if (fread(head, 1, sizeof(head), f) == sizeof(head) && word_in(head) == 0x534D544Eu) {
        s->x = half_in(head + 4), s->y = half_in(head + 6), s->w = half_in(head + 8), s->h = half_in(head + 10);
        s->points = word_in(head + 12), s->faces = word_in(head + 16);
        if (s->points && s->points < 0xFFFFu && s->faces && s->faces < 20000u && s->w && s->h && s->x + s->w <= 1024 && s->y + s->h <= 512) {
            const size_t points = s->points * 8u, faces = s->faces * 24u, picture = (size_t)s->w * (size_t)s->h * 2u;
            rest = (uint8_t*)malloc(points + faces + picture);
            s->point = (int16_t(*)[4])malloc(points);
            s->face = (Face*)malloc(s->faces * sizeof(Face));
            s->picture = (uint16_t*)malloc(picture);
            if (rest && s->point && s->face && s->picture && fread(rest, 1, points + faces + picture, f) == points + faces + picture) {
                for (uint32_t i = 0; i < s->points * 4u; ++i) s->point[i / 4][i % 4] = (int16_t)half_in(rest + i * 2);
                for (uint32_t i = 0; i < s->faces; ++i) {
                    const uint8_t* b = rest + points + i * 24u;
                    Face* to = &s->face[i];
                    for (int c = 0; c < 4; ++c) to->v[c] = half_in(b + c * 2), to->uv[c][0] = b[8 + c * 2], to->uv[c][1] = b[9 + c * 2];
                    to->clut = half_in(b + 16), to->page = half_in(b + 18), to->one_sided = word_in(b + 20);
                    for (int c = 0; c < 4; ++c)
                        if (to->v[c] >= s->points && !(c == 3 && to->v[c] == 0xFFFFu)) to->v[c] = 0;
                }
                for (size_t i = 0; i < picture / 2; ++i) s->picture[i] = half_in(rest + points + faces + i * 2);
                fclose(f);
                free(rest);
                return 1;
            }
        }
    }
    fclose(f);
    free(rest);
    forget(s);
    return 0;
}

void show_vblank(void) { ++s_picture_number; }

/* Who is picking. The place may be on the game's stack, where other things are
   kept in between: then it is still who it was. */
static int picker(void) {
    if (!s_place.player) return 0;
    const uint32_t now = mem_read32(s_place.player);
    if (now < 256) s_who = now == s_place.second;
    return s_who;
}

void show_called(int who, const char* name) { snprintf(s_shown[who].name, sizeof(s_shown[who].name), "%s", name); }

int show_who(void) {
    const int who = picker();
    return s_shown[who].faces ? who : -1;
}

/* ---- while the game draws its car ---------------------------------------- */

int rt_import_show(uint32_t packets, uint32_t list) {
    if (s_inside || !s_place.size) return 0;
    const int who = picker();
    if (!s_shown[who].faces) return 0;
    s_inside = 1;
    s_packets = packets;
    s_list = list;
    s_poses = 0;
    Note* n = &s_note[s_next_note];
    n->on = 0;
    n->who = who;
    n->from = (list ? packets : mem_read32(packets)) & 0xFFFFFFu;
    g_show_watch = 1;
    return 1;
}

void rt_import_shown(void) {
    g_show_watch = s_inside = 0;
    Note* n = &s_note[s_next_note];
    if (s_list) {
        const uint32_t newest = mem_read32(s_list) & 0xFFFFFFu;
        n->to = newest + 4 + 4 * (mem_read32(0x80000000u + newest) >> 24);
    } else {
        n->to = mem_read32(s_packets) & 0xFFFFFFu;
    }
    int best = -1;
    for (int k = 0; k < s_poses; ++k)
        if (best < 0 || s_pose[k].uses > s_pose[best].uses) best = k;
    if (best < 0 || n->to <= n->from || n->to - n->from > 0x40000u) return;
    n->pose = s_pose[best];
    n->at = s_picture_number;
    n->on = 1;
    s_next_note = (s_next_note + 1) % NOTES;
}

void show_note(const Gte* g, uint32_t raw) {
    const uint32_t op = raw & 0x3F;
    if (op != 0x01 && op != 0x30) return; /* one point, or three */
    Pose p;
    memset(&p, 0, sizeof(p));
    for (int i = 0; i < 9; ++i) {
        const uint32_t two = gte_read_ctrl(g, i / 2);
        p.r[i] = (float)(int16_t)(i & 1 ? two >> 16 : two) / 4096.f;
    }
    for (int i = 0; i < 3; ++i) p.t[i] = (float)(int32_t)gte_read_ctrl(g, 5 + i);
    p.ofx = (float)(int32_t)gte_read_ctrl(g, 24) / 65536.f;
    p.ofy = (float)(int32_t)gte_read_ctrl(g, 25) / 65536.f;
    p.h = (float)(uint16_t)gte_read_ctrl(g, 26);
    for (int k = 0; k < s_poses; ++k)
        if (memcmp(p.r, s_pose[k].r, sizeof(p.r)) == 0 && memcmp(p.t, s_pose[k].t, sizeof(p.t)) == 0) {
            ++s_pose[k].uses;
            return;
        }
    if (s_poses == POSES) return;
    p.uses = 1;
    s_pose[s_poses++] = p;
}

/* ---- when the list is drawn ---------------------------------------------- */

static void word(uint32_t w) { gpu_gp0_write_from(w, GPU_NO_ADDR); }

int show_exact(uint32_t addr, int32_t* x16, int32_t* y16) {
    if (addr < SHOW_ADDR || addr >= SHOW_ADDR + 4) return 0;
    *x16 = s_exact[addr - SHOW_ADDR][0];
    *y16 = s_exact[addr - SHOW_ADDR][1];
    return 1;
}

/* The game's own drawing settings are put aside while something is drawn in
   the middle of its list: marked pixels and its texture window would spoil the
   picture, and textured boxes after it still need the page the game set. */
typedef struct {
    uint32_t page, window, mask;
} Settings;

static Settings put_aside(void) {
    const Settings was = {g_gpu.texpage, g_gpu.texwindow, (uint32_t)g_gpu.set_mask | (uint32_t)g_gpu.check_mask << 1};
    word(0xE2000000u);
    word(0xE6000000u);
    return was;
}

static void put_back(Settings was) {
    word(0xE1000000u | was.page);
    word(0xE2000000u | was.window);
    word(0xE6000000u | was.mask);
}

static void upload(int who) {
    const Shown* s = &s_shown[who];
    if (s_uploaded == who && s_picture_number - s_uploaded_at < 60) return;
    s_uploaded = who;
    s_uploaded_at = s_picture_number;
    word(0xA0000000u);
    word((uint32_t)s->y << 16 | (uint32_t)s->x);
    word((uint32_t)s->h << 16 | (uint32_t)s->w);
    const int n = s->w * s->h;
    for (int i = 0; i < n; i += 2) word(s->picture[i] | (uint32_t)(i + 1 < n ? s->picture[i + 1] : 0) << 16);
}

typedef struct {
    float far;
    uint32_t face;
} Sorted;

static int farther(const void* a, const void* b) {
    const float x = ((const Sorted*)a)->far, y = ((const Sorted*)b)->far;
    return x < y ? 1 : x > y ? -1 : 0;
}

static void draw(int who, const Pose* p, float size, float up, int z_up) {
    const Shown* s = &s_shown[who];
    upload(who);
    float(*seen)[4] = (float(*)[4])malloc(s->points * sizeof(*seen)); /* across, down, away, light */
    Sorted* order = (Sorted*)malloc(s->faces * sizeof(*order));
    if (!seen || !order) {
        free(seen), free(order);
        return;
    }
    const float scale = size / 4096.f;
    for (uint32_t i = 0; i < s->points; ++i) {
        const float a = s->point[i][0] * scale, u = s->point[i][1] * scale + up, f = s->point[i][2] * scale;
        const float x = a, y = z_up ? f : -u, z = z_up ? u : f;
        for (int k = 0; k < 3; ++k) seen[i][k] = p->r[k * 3] * x + p->r[k * 3 + 1] * y + p->r[k * 3 + 2] * z + p->t[k];
    }
    uint32_t n = 0;
    for (uint32_t i = 0; i < s->faces; ++i) {
        const Face* f = &s->face[i];
        const int corners = f->v[3] == 0xFFFFu ? 3 : 4;
        float away = 0;
        int near = 0;
        for (int c = 0; c < corners; ++c) away += seen[f->v[c]][2], near |= seen[f->v[c]][2] < 8.f;
        if (near) continue;
        order[n].far = away / (float)corners;
        order[n++].face = i;
    }
    qsort(order, n, sizeof(*order), farther);
    for (uint32_t i = 0; i < n; ++i) {
        const Face* f = &s->face[order[i].face];
        const int corners = f->v[3] == 0xFFFFu ? 3 : 4;
        float at[4][2];
        int32_t xy[4][2];
        for (int c = 0; c < corners; ++c) {
            const float* q = seen[f->v[c]];
            at[c][0] = p->ofx + p->h * q[0] / q[2];
            at[c][1] = p->ofy + p->h * q[1] / q[2];
            for (int k = 0; k < 2; ++k) {
                const float v = at[c][k] < -1000.f ? -1000.f : at[c][k] > 1000.f ? 1000.f : at[c][k];
                s_exact[c][k] = (int32_t)lrintf(v * 16.f);
                xy[c][k] = (int32_t)lrintf(v);
            }
        }
        const float turn = (at[1][0] - at[0][0]) * (at[2][1] - at[0][1]) - (at[1][1] - at[0][1]) * (at[2][0] - at[0][0]);
        if (f->one_sided && turn <= 0) continue;
        /* A little light from above and the left, so its shape shows. */
        const float* a = seen[f->v[0]];
        const float* b = seen[f->v[1]];
        const float* c = seen[f->v[2]];
        const float e[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, g[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        float m[3] = {e[1] * g[2] - e[2] * g[1], e[2] * g[0] - e[0] * g[2], e[0] * g[1] - e[1] * g[0]};
        const float len = sqrtf(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]) + 1e-6f;
        float lit = (m[0] * -0.35f + m[1] * -0.75f + m[2] * -0.55f) / len;
        if (m[2] > 0) lit = -lit; /* the side that is seen */
        const uint32_t grey = (uint32_t)(96.f + 44.f * (lit > 0 ? lit : 0));
        word((corners == 4 ? 0x2C000000u : 0x24000000u) | grey << 16 | grey << 8 | grey);
        for (int k = 0; k < corners; ++k) {
            gpu_gp0_write_from(((uint32_t)xy[k][1] & 0xFFFFu) << 16 | ((uint32_t)xy[k][0] & 0xFFFFu), SHOW_ADDR + (uint32_t)k);
            word((uint32_t)(k == 0 ? f->clut : k == 1 ? f->page : 0) << 16 | (uint32_t)f->uv[k][1] << 8 | f->uv[k][0]);
        }
    }
    free(seen), free(order);
}

/* The flat picture turns by itself, seen from a little above. */
static void draw_flat(int who, uint32_t corner, uint32_t opposite) {
    const float turn = (float)(s_picture_number % 480u) / 480.f * 6.2831853f, down = 0.38f;
    const float x0 = (int16_t)corner, y0 = (int16_t)(corner >> 16), x1 = (int16_t)opposite, y1 = (int16_t)(opposite >> 16);
    const float c = cosf(turn), s = sinf(turn), cd = cosf(down), sd = sinf(down), away = 4.5f * 4096.f;
    Pose p;
    memset(&p, 0, sizeof(p));
    /* right, down, forward to across, down, away */
    p.r[0] = c, p.r[2] = s;
    p.r[3] = sd * s, p.r[4] = cd, p.r[5] = -sd * c;
    p.r[6] = -cd * s, p.r[7] = sd, p.r[8] = cd * c;
    p.t[2] = away;
    p.t[1] = 500.f;
    p.ofx = (x0 + x1) / 2, p.ofy = (y0 + y1) / 2;
    p.h = (x1 - x0) * 0.74f * away / 4096.f;
    draw(who, &p, 4096.f, 0, 0);
}

static const Note* note_at(uint32_t addr) {
    for (int k = 0; k < NOTES; ++k)
        if (s_note[k].on && s_picture_number - s_note[k].at < OLD && addr >= s_note[k].from && addr < s_note[k].to) return &s_note[k];
    return NULL;
}

int show_waiting(void) {
    if (s_place.flat_page && (s_shown[0].faces || s_shown[1].faces)) return 1;
    for (int k = 0; k < NOTES; ++k)
        if (s_note[k].on && s_picture_number - s_note[k].at < OLD) return 1;
    return 0;
}

/* Capitals, figures, full stop and dash, five wide and seven high. */
static const uint8_t k_letters[38][7] = {
    {14, 17, 17, 31, 17, 17, 17}, {30, 17, 17, 30, 17, 17, 30}, {14, 17, 16, 16, 16, 17, 14}, {30, 17, 17, 17, 17, 17, 30},
    {31, 16, 16, 30, 16, 16, 31}, {31, 16, 16, 30, 16, 16, 16}, {14, 17, 16, 23, 17, 17, 14}, {17, 17, 17, 31, 17, 17, 17},
    {14, 4, 4, 4, 4, 4, 14},      {7, 2, 2, 2, 2, 18, 12},      {17, 18, 20, 24, 20, 18, 17}, {16, 16, 16, 16, 16, 16, 31},
    {17, 27, 21, 21, 17, 17, 17}, {17, 25, 21, 19, 17, 17, 17}, {14, 17, 17, 17, 17, 17, 14}, {30, 17, 17, 30, 16, 16, 16},
    {14, 17, 17, 17, 21, 18, 13}, {30, 17, 17, 30, 20, 18, 17}, {15, 16, 16, 14, 1, 1, 30},   {31, 4, 4, 4, 4, 4, 4},
    {17, 17, 17, 17, 17, 17, 14}, {17, 17, 17, 17, 17, 10, 4},  {17, 17, 17, 21, 21, 27, 17}, {17, 17, 10, 4, 10, 17, 17},
    {17, 17, 10, 4, 4, 4, 4},     {31, 1, 2, 4, 8, 16, 31},     {14, 17, 19, 21, 25, 17, 14}, {4, 12, 4, 4, 4, 4, 14},
    {14, 17, 1, 6, 8, 16, 31},    {30, 1, 1, 14, 1, 1, 30},     {2, 6, 10, 18, 31, 2, 2},     {31, 16, 30, 1, 1, 17, 14},
    {14, 16, 16, 30, 17, 17, 14}, {31, 1, 2, 4, 8, 8, 8},       {14, 17, 17, 14, 17, 17, 14}, {14, 17, 17, 15, 1, 1, 14},
    {0, 0, 0, 0, 0, 12, 12},      {0, 0, 0, 31, 0, 0, 0}};

static int letter(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a';
    if (c >= '0' && c <= '9') return c - '0' + 26;
    return c == '.' ? 36 : c == '-' ? 37 : -1;
}

/* A name in the middle of the picture it replaces. */
static void draw_name(int who, uint32_t corner, uint32_t opposite) {
    const char* name = s_shown[who].name;
    const int x0 = (int16_t)corner, y0 = (int16_t)(corner >> 16), x1 = (int16_t)opposite, y1 = (int16_t)(opposite >> 16);
    const int n = (int)strlen(name), wide = n * 12 - 2 <= x1 - x0 ? 2 : 1, across = 6 * wide;
    const int left = (x0 + x1 - n * across + wide) / 2, top = (y0 + y1 - 14) / 2;
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < n; ++i) {
            const int k = letter(name[i]);
            for (int r = 0; k >= 0 && r < 7; ++r)
                for (int c = 0; c < 5; ++c) {
                    if (!(k_letters[k][r] >> (4 - c) & 1)) continue;
                    const int edge = pass ? 0 : 1; /* a dark edge behind the letters */
                    const int x = left + i * across + c * wide - edge, y = top + r * 2 - edge;
                    word(pass ? 0x6020B8F0u : 0x60582000u);
                    word((uint32_t)(y & 0xFFFF) << 16 | (uint32_t)(x & 0xFFFF));
                    word((uint32_t)(2 + 2 * edge) << 16 | (uint32_t)(wide + 2 * edge));
                }
        }
}

/* A flat picture: a textured shape from that page with that corner. */
static int is_flat(uint32_t at, uint32_t count, uint32_t page, uint32_t corner) {
    return page && count == 9 && (mem_read32(0x80000000u + at + 4) >> 26) == 0x2C000000u >> 26 &&
           mem_read32(0x80000000u + at + 8) == corner &&
           (mem_read32(0x80000000u + at + 20) >> 16 & 0x1Fu) == (page & 0x1Fu);
}

int show_list(uint32_t head, uint32_t mask, int most) {
    /* Drawn where the last of the car's shapes would be, over all behind it. */
    const Note* last[NOTES] = {0};
    uint32_t last_at[NOTES] = {0};
    uint32_t at = head & mask;
    for (int guard = 0; guard < most; ++guard) {
        const uint32_t header = mem_read32(0x80000000u + at);
        const Note* n = note_at(at);
        if (n && header >> 24) last[n - s_note] = n, last_at[n - s_note] = at;
        if (header & 0x800000u) break;
        at = header & mask;
    }
    at = head & mask;
    for (int guard = 0; guard < most; ++guard) {
        const uint32_t header = mem_read32(0x80000000u + at), count = header >> 24;
        const Note* n = note_at(at);
        const int second = picker();
        if (n && count) {
            const int k = (int)(n - s_note);
            if (last[k] && last_at[k] == at) {
                const Settings was = put_aside();
                draw(n->who, &n->pose, (float)s_place.size, (float)s_place.up, (int)s_place.z_up);
                put_back(was);
            }
        } else if (count && s_shown[second].faces && is_flat(at, count, s_place.flat_page, s_place.flat_corner)) {
            const Settings was = put_aside();
            draw_flat(second, mem_read32(0x80000000u + at + 8), mem_read32(0x80000000u + at + 32));
            put_back(was);
        } else if (count && s_shown[second].faces && is_flat(at, count, s_place.flat_name_page, s_place.flat_name_corner)) {
            const Settings was = put_aside();
            draw_name(second, mem_read32(0x80000000u + at + 8), mem_read32(0x80000000u + at + 32));
            put_back(was);
        } else {
            for (uint32_t i = 0; i < count; ++i) gpu_gp0_write_from(mem_read32(0x80000000u + at + 4 + 4 * i), at + 4 + 4 * i);
        }
        if (header & 0x800000u) break;
        at = header & mask;
    }
    for (int k = 0; k < NOTES; ++k)
        if (last[k]) s_note[k].on = 0;
    return 1;
}
