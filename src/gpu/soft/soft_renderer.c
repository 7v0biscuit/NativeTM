/* Software renderer: draws straight into the front end's 1x VRAM, following
 * the PlayStation GPU's documented rules. It is the reference the hardware
 * backends are compared against, and the `--renderer software` option. */
#include <stdlib.h>

#include "backend.h"

typedef struct {
    GpuBackend base;
    uint16_t* vram;
} Soft;

#define AT(s, x, y) (s)->vram[((y) & 511) * 1024 + ((x) & 1023)]

static const int kDither[4][4] = {
    {-4, 0, -3, 1},
    {2, -2, 3, -1},
    {-3, 1, -4, 0},
    {3, -1, 2, -2},
};

static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* Texel fetch through the texture window, page and CLUT. Returns 0 for the
   transparent texel. */
static uint16_t fetch_texel(const Soft* s, const GpuDrawState* st, int u, int v) {
    uint32_t tw = st->texwindow;
    int mx = (int)(tw & 0x1F), my = (int)((tw >> 5) & 0x1F);
    int ox = (int)((tw >> 10) & 0x1F), oy = (int)((tw >> 15) & 0x1F);
    u &= 0xFF;
    v &= 0xFF;
    u = (u & ~(mx * 8)) | ((ox & mx) * 8);
    v = (v & ~(my * 8)) | ((oy & my) * 8);
    int bx = (st->texpage & 0xF) * 64, by = ((st->texpage >> 4) & 1) * 256;
    int cx = (st->clut & 0x3F) * 16, cy = (st->clut >> 6) & 0x1FF;
    switch ((st->texpage >> 7) & 3) {
        case 0: {
            uint16_t w = AT(s, bx + u / 4, by + v);
            return AT(s, cx + ((w >> ((u & 3) * 4)) & 0xF), cy);
        }
        case 1: {
            uint16_t w = AT(s, bx + u / 2, by + v);
            return AT(s, cx + ((w >> ((u & 1) * 8)) & 0xFF), cy);
        }
        default:
            return AT(s, bx + u, by + v);
    }
}

static int in_clip(const GpuDrawState* st, int x, int y) {
    return x >= st->clip_x0 && x <= st->clip_x1 && y >= st->clip_y0 && y <= st->clip_y1;
}

/* Colour a pixel and write it. r/g/b are 8-bit vertex colours; u/v the
   texture coordinate when the primitive is textured. */
static void shade(Soft* s, const GpuDrawState* st, int x, int y, int r, int g, int b, int u, int v) {
    uint16_t* d = &AT(s, x, y);
    if ((st->flags & GPU_CHECK_MASK) && (*d & 0x8000)) return;
    int dith = (st->flags & GPU_DITHER) ? kDither[y & 3][x & 3] : 0;
    int fr, fg, fb, mask = 0, blend = (st->flags & GPU_SEMI) != 0;
    if (st->flags & GPU_TEXTURED) {
        uint16_t t = fetch_texel(s, st, u, v);
        if (t == 0) return;
        mask = t & 0x8000;
        if (!mask) blend = 0;
        int tr = t & 31, tg = (t >> 5) & 31, tb = (t >> 10) & 31;
        if (st->flags & GPU_RAW) {
            fr = tr; fg = tg; fb = tb;
        } else {
            fr = clamp(tr * r / 16 + dith, 0, 255) >> 3;
            fg = clamp(tg * g / 16 + dith, 0, 255) >> 3;
            fb = clamp(tb * b / 16 + dith, 0, 255) >> 3;
        }
    } else {
        fr = clamp(r + dith, 0, 255) >> 3;
        fg = clamp(g + dith, 0, 255) >> 3;
        fb = clamp(b + dith, 0, 255) >> 3;
    }
    if (blend) {
        int br = *d & 31, bg = (*d >> 5) & 31, bb = (*d >> 10) & 31;
        switch (st->semi_mode) {
            case 0: fr = (br + fr) / 2; fg = (bg + fg) / 2; fb = (bb + fb) / 2; break;
            case 1: fr = br + fr; fg = bg + fg; fb = bb + fb; break;
            case 2: fr = br - fr; fg = bg - fg; fb = bb - fb; break;
            default: fr = br + fr / 4; fg = bg + fg / 4; fb = bb + fb / 4; break;
        }
        fr = clamp(fr, 0, 31); fg = clamp(fg, 0, 31); fb = clamp(fb, 0, 31);
    }
    if (st->flags & GPU_SET_MASK) mask = 0x8000;
    *d = (uint16_t)(fr | (fg << 5) | (fb << 10) | mask);
}

/* Edge function in 1/16 units; positive inside for the orientation used. */
static int64_t edge(const GpuVertex* a, const GpuVertex* b, int64_t px, int64_t py) {
    return (int64_t)(b->x - a->x) * (py - a->y) - (int64_t)(b->y - a->y) * (px - a->x);
}

/* Top-left rule: pixels exactly on an edge belong to left and top edges. */
static int owns_edge(const GpuVertex* a, const GpuVertex* b) {
    int nx = -(b->y - a->y), ny = b->x - a->x;
    return nx > 0 || (nx == 0 && ny > 0);
}

static void soft_triangle(void* self, const GpuDrawState* st, const GpuVertex vin[3]) {
    Soft* s = (Soft*)self;
    const GpuVertex* v0 = &vin[0];
    const GpuVertex* v1 = &vin[1];
    const GpuVertex* v2 = &vin[2];
    int64_t area = edge(v0, v1, v2->x, v2->y);
    if (area == 0) return;
    if (area < 0) {
        const GpuVertex* t = v1; v1 = v2; v2 = t;
        area = -area;
    }
    int minx = v0->x, maxx = v0->x, miny = v0->y, maxy = v0->y;
    const GpuVertex* vs[3] = {v0, v1, v2};
    for (int i = 1; i < 3; ++i) {
        if (vs[i]->x < minx) minx = vs[i]->x;
        if (vs[i]->x > maxx) maxx = vs[i]->x;
        if (vs[i]->y < miny) miny = vs[i]->y;
        if (vs[i]->y > maxy) maxy = vs[i]->y;
    }
    int x0 = clamp((minx + 15) >> 4, st->clip_x0, st->clip_x1 + 1);
    int x1 = clamp(maxx >> 4, st->clip_x0 - 1, st->clip_x1);
    int y0 = clamp((miny + 15) >> 4, st->clip_y0, st->clip_y1 + 1);
    int y1 = clamp(maxy >> 4, st->clip_y0 - 1, st->clip_y1);
    int own0 = owns_edge(v1, v2), own1 = owns_edge(v2, v0), own2 = owns_edge(v0, v1);
    int gouraud = (st->flags & GPU_GOURAUD) != 0;
    const int in_space = (st->flags & GPU_TEXTURED) && (st->flags & GPU_PERSPECTIVE);
    const double k0 = in_space ? 1.0 / v0->depth : 0.0, k1 = in_space ? 1.0 / v1->depth : 0.0, k2 = in_space ? 1.0 / v2->depth : 0.0;
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            int64_t px = (int64_t)x * 16, py = (int64_t)y * 16;
            int64_t w0 = edge(v1, v2, px, py), w1 = edge(v2, v0, px, py), w2 = edge(v0, v1, px, py);
            if (w0 < 0 || w1 < 0 || w2 < 0) continue;
            if ((w0 == 0 && !own0) || (w1 == 0 && !own1) || (w2 == 0 && !own2)) continue;
#define LERP(f) (int)((w0 * v0->f + w1 * v1->f + w2 * v2->f) / area)
            int r = v0->r, g = v0->g, b = v0->b;
            if (gouraud) { r = LERP(r); g = LERP(g); b = LERP(b); }
            int u = 0, v = 0;
            if (in_space) {
                const double a = (double)w0 * k0, b1 = (double)w1 * k1, c = (double)w2 * k2, all = a + b1 + c;
                u = (int)((a * v0->u + b1 * v1->u + c * v2->u) / all + 0.0001);
                v = (int)((a * v0->v + b1 * v1->v + c * v2->v) / all + 0.0001);
            } else if (st->flags & GPU_TEXTURED) {
                u = LERP(u);
                v = LERP(v);
            }
#undef LERP
            shade(s, st, x, y, r, g, b, u, v);
        }
    }
}

static void soft_rect(void* self, const GpuDrawState* st, int x, int y, int w, int h, const GpuVertex* tl) {
    Soft* s = (Soft*)self;
    GpuDrawState flat = *st;
    flat.flags &= (uint8_t)~GPU_DITHER;
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i)
            if (in_clip(st, x + i, y + j))
                shade(s, &flat, x + i, y + j, tl->r, tl->g, tl->b, tl->u + i, tl->v + j);
}

static void soft_line(void* self, const GpuDrawState* st, const GpuVertex v[2]) {
    Soft* s = (Soft*)self;
    int ax = v[0].x >> 4, ay = v[0].y >> 4, bx = v[1].x >> 4, by = v[1].y >> 4;
    int dx = bx - ax, dy = by - ay;
    if (abs(dx) > 1023 || abs(dy) > 511) return;
    int steps = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
    int gouraud = (st->flags & GPU_GOURAUD) != 0;
    for (int i = 0; i <= steps; ++i) {
        int x = ax, y = ay, r = v[0].r, g = v[0].g, b = v[0].b;
        if (steps) {
            /* Round to nearest along the major axis. */
            x = ax + (2 * dx * i + (dx >= 0 ? steps : -steps)) / (2 * steps);
            y = ay + (2 * dy * i + (dy >= 0 ? steps : -steps)) / (2 * steps);
            if (gouraud) {
                r = v[0].r + (v[1].r - v[0].r) * i / steps;
                g = v[0].g + (v[1].g - v[0].g) * i / steps;
                b = v[0].b + (v[1].b - v[0].b) * i / steps;
            }
        }
        if (in_clip(st, x, y)) shade(s, st, x, y, r, g, b, 0, 0);
    }
}

/* The front end keeps the 1x copy aside itself, which is all this draws. */
static void soft_keep(void* self, int x, int y, int w, int h) {
    (void)self, (void)x, (void)y, (void)w, (void)h;
}

GpuBackend* soft_renderer_create(uint16_t* vram) {
    Soft* s = (Soft*)calloc(1, sizeof(Soft));
    if (!s) return NULL;
    s->vram = vram;
    s->base.self = s;
    s->base.triangle = soft_triangle;
    s->base.rect = soft_rect;
    s->base.line = soft_line;
    s->base.save_region = soft_keep;
    s->base.restore_region = soft_keep;
    return &s->base;
}
