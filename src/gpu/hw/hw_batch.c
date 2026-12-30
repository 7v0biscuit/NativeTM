/* See hw_batch.h. */
#include "hw_batch.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

void hw_batch_init(HwBatch* b, HwVertex* storage, uint32_t capacity, HwBatchOps ops) {
    memset(b, 0, sizeof(*b));
    b->ops = ops;
    b->storage = storage;
    b->capacity = capacity;
}

void hw_emit(HwBatch* b) {
    if (b->count == b->start) return;
    b->ops.draw(b->ops.self, b->start, b->count - b->start, &b->clip);
    b->start = b->count;
}

void hw_batch_reset(HwBatch* b) { b->count = b->start = 0; }

int hw_split(int x, int y, int w, int h, HwRect out[4]) {
    int n = 0;
    x &= 1023;
    y &= 511;
    int w0 = w < 1024 - x ? w : 1024 - x, h0 = h < 512 - y ? h : 512 - y;
    int xs[2][2] = {{x, w0}, {0, w - w0}}, ys[2][2] = {{y, h0}, {0, h - h0}};
    for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 2; ++i)
            if (xs[i][1] > 0 && ys[j][1] > 0) {
                HwRect r = {xs[i][0], ys[j][0], xs[i][1], ys[j][1]};
                out[n++] = r;
            }
    return n;
}

static void sort3(int* v, int n) {
    for (int i = 1; i < n; ++i)
        for (int j = i; j > 0 && v[j] < v[j - 1]; --j) {
            int t = v[j];
            v[j] = v[j - 1];
            v[j - 1] = t;
        }
}

int hw_copy_pieces(int sx, int sy, int dx, int dy, int w, int h, HwCopy out[9]) {
    int cx[4] = {0, w, 0, 0}, nx = 2, cy[4] = {0, h, 0, 0}, ny = 2;
    /* Break points where the source or destination crosses an edge. */
    int bxs[2] = {1024 - (sx & 1023), 1024 - (dx & 1023)}, bys[2] = {512 - (sy & 511), 512 - (dy & 511)};
    for (int k = 0; k < 2; ++k) {
        if (bxs[k] > 0 && bxs[k] < w) cx[nx++] = bxs[k];
        if (bys[k] > 0 && bys[k] < h) cy[ny++] = bys[k];
    }
    sort3(cx, nx);
    sort3(cy, ny);
    int n = 0;
    for (int i = 0; i + 1 < nx; ++i)
        for (int j = 0; j + 1 < ny; ++j) {
            int ox = cx[i], oy = cy[j], pw = cx[i + 1] - ox, ph = cy[j + 1] - oy;
            if (pw <= 0 || ph <= 0) continue;
            HwCopy c = {(sx + ox) & 1023, (sy + oy) & 511, (dx + ox) & 1023, (dy + oy) & 511, pw, ph};
            out[n++] = c;
        }
    return n;
}

/* ---- hazards: texture pages drawn to and then sampled ------------------ */

static uint32_t pages_in(int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) return 0;
    if (w > 1024) w = 1024;
    if (h > 512) h = 512;
    HwRect p[4];
    int n = hw_split(x, y, w, h, p);
    uint32_t bits = 0;
    for (int i = 0; i < n; ++i)
        for (int row = p[i].y / 256; row <= (p[i].y + p[i].h - 1) / 256; ++row)
            for (int col = p[i].x / 64; col <= (p[i].x + p[i].w - 1) / 64; ++col) bits |= 1u << (row * 16 + col);
    return bits;
}

void hw_mark_dirty(HwBatch* b, int x, int y, int w, int h) { b->dirty_pages |= pages_in(x, y, w, h); }

/* Pages a primitive reads: its texture page and its CLUT. */
static uint32_t pages_read(const GpuDrawState* st) {
    if (!(st->flags & GPU_TEXTURED)) return 0;
    int bx = (st->texpage & 15) * 64, by = ((st->texpage >> 4) & 1) * 256, depth = (st->texpage >> 7) & 3;
    uint32_t bits = pages_in(bx, by, depth == 0 ? 64 : depth == 1 ? 128 : 256, 256);
    if (depth < 2) bits |= pages_in((st->clut & 63) * 16, (st->clut >> 6) & 511, depth == 0 ? 16 : 256, 1);
    return bits;
}

static void copy_to_sample(HwBatch* b, const HwRect* rects, uint32_t n) {
    hw_emit(b);
    b->ops.copy_to_sample(b->ops.self, rects, n);
}

/* Copies the given pages from VRAM into the sample texture. */
static void refresh_pages(HwBatch* b, uint32_t bits) {
    HwRect rects[32];
    uint32_t n = 0;
    for (int i = 0; i < 32; ++i)
        if (bits & (1u << i)) {
            HwRect r = {(i % 16) * 64, (i / 16) * 256, 64, 256};
            rects[n++] = r;
        }
    copy_to_sample(b, rects, n);
    b->dirty_pages &= ~bits;
}

/* Appends one pass of a primitive. A batch breaks when the scissor changes.
   A pass that reads the pixels under it (mask check, or the blended pass of
   semi-transparency) is drawn alone, after the area it covers is copied to
   the sample texture, where the shader reads them. */
static void put(HwBatch* b, const GpuDrawState* st, int reads_dest, uint32_t extra, const HwVertex* v, uint32_t n,
                const HwRect* box) {
    HwRect clip = {st->clip_x0, st->clip_y0, st->clip_x1 - st->clip_x0 + 1, st->clip_y1 - st->clip_y0 + 1};
    if (memcmp(&clip, &b->clip, sizeof(clip)) != 0 || reads_dest || b->alone) {
        hw_emit(b);
        b->clip = clip;
        b->alone = reads_dest;
    }
    if (reads_dest) copy_to_sample(b, box, 1);
    if (b->count + n > b->capacity) b->ops.flush(b->ops.self);
    HwVertex* o = b->storage + b->count;
    for (uint32_t i = 0; i < n; ++i) {
        o[i] = v[i];
        o[i].flags |= extra;
    }
    b->count += n;
}

/* Queues a primitive of n vertices bounded by (x0, y0)-(x1, y1) in native
   pixels: refreshes the texture pages it reads, marks the pages it writes,
   and splits semi-transparent textured primitives into an opaque pass for
   texels without bit 15 and a blended pass for texels with it. */
static void draw_prim(HwBatch* b, const GpuDrawState* st, const HwVertex* v, uint32_t n, float x0, float y0, float x1,
                      float y1) {
    if (st->clip_x1 < st->clip_x0 || st->clip_y1 < st->clip_y0) return;
    int ax = (int)floorf(x0), ay = (int)floorf(y0), bx = (int)floorf(x1) + 1, by = (int)floorf(y1) + 1;
    if (ax < st->clip_x0) ax = st->clip_x0;
    if (ay < st->clip_y0) ay = st->clip_y0;
    if (bx > st->clip_x1 + 1) bx = st->clip_x1 + 1;
    if (by > st->clip_y1 + 1) by = st->clip_y1 + 1;
    if (bx <= ax || by <= ay) return;
    HwRect box = {ax, ay, bx - ax, by - ay};
    uint32_t stale = pages_read(st) & b->dirty_pages;
    if (stale) refresh_pages(b, stale);
    hw_mark_dirty(b, box.x, box.y, box.w, box.h);
    int check = (st->flags & GPU_CHECK_MASK) != 0;
    if (!(st->flags & GPU_SEMI)) {
        put(b, st, check, 0, v, n, &box);
        return;
    }
    int textured = (st->flags & GPU_TEXTURED) != 0;
    if (textured) put(b, st, check, HW_OPAQUE_PART, v, n, &box);
    put(b, st, 1, textured ? HW_SEMI_PART : 0, v, n, &box);
}

static HwVertex make(const GpuDrawState* st, float x, float y, int cr, int cg, int cb, float u, float vv) {
    HwVertex v;
    v.x = x;
    v.y = y;
    v.r = (uint8_t)cr;
    v.g = (uint8_t)cg;
    v.b = (uint8_t)cb;
    v.a = 0;
    v.u = u;
    v.v = vv;
    v.near_by = 1.0f;
    v.tex = (uint32_t)st->texpage | ((uint32_t)st->clut << 16);
    v.window = st->texwindow;
    v.flags = (uint32_t)st->flags | ((uint32_t)st->semi_mode << 8);
    v.layer = 0;
    return v;
}

/* Two triangles covering [x, x+w) x [y, y+h) with flat colour. */
static void quad(HwBatch* b, const GpuDrawState* st, float x, float y, float w, float h, int cr, int cg, int cb,
                 float u, float v, uint32_t layer) {
    HwVertex o[6];
    o[0] = make(st, x, y, cr, cg, cb, u, v);
    o[1] = make(st, x + w, y, cr, cg, cb, u + w, v);
    o[2] = make(st, x, y + h, cr, cg, cb, u, v + h);
    o[3] = o[1];
    o[4] = make(st, x + w, y + h, cr, cg, cb, u + w, v + h);
    o[5] = o[2];
    for (int i = 0; i < 6; ++i) o[i].layer = layer;
    draw_prim(b, st, o, 6, x, y, x + w - 1, y + h - 1);
}

void hw_triangle(HwBatch* b, const GpuDrawState* st, const GpuVertex v[3]) {
    float x0 = (float)v[0].x, x1 = x0, y0 = (float)v[0].y, y1 = y0;
    for (int i = 1; i < 3; ++i) {
        if (v[i].x < x0) x0 = (float)v[i].x;
        if (v[i].x > x1) x1 = (float)v[i].x;
        if (v[i].y < y0) y0 = (float)v[i].y;
        if (v[i].y > y1) y1 = (float)v[i].y;
    }
    const uint32_t layer = hw_layer_for(b, st);
    HwVertex o[3];
    for (int i = 0; i < 3; ++i)
        o[i] = make(st, (float)v[i].x / 16.0f, (float)v[i].y / 16.0f, v[i].r, v[i].g, v[i].b, v[i].u, v[i].v);
    if (st->flags & GPU_PERSPECTIVE) {
        float nearest = v[0].depth;
        for (int i = 1; i < 3; ++i)
            if (v[i].depth < nearest) nearest = v[i].depth;
        for (int i = 0; i < 3; ++i) o[i].near_by = nearest / v[i].depth;
    }
    for (int i = 0; i < 3; ++i) o[i].layer = layer;
    draw_prim(b, st, o, 3, x0 / 16.0f, y0 / 16.0f, x1 / 16.0f, y1 / 16.0f);
}

void hw_rect(HwBatch* b, const GpuDrawState* st, int x, int y, int w, int h, const GpuVertex* tl) {
    if (w <= 0 || h <= 0) return;
    quad(b, st, (float)x, (float)y, (float)w, (float)h, tl->r, tl->g, tl->b, tl->u, tl->v, hw_layer_for(b, st));
}

/* Lines are stepped exactly like the software renderer and drawn as 1x1
   squares, so every pixel matches. */
void hw_line(HwBatch* b, const GpuDrawState* st, const GpuVertex v[2]) {
    int ax = v[0].x >> 4, ay = v[0].y >> 4, bx = v[1].x >> 4, by = v[1].y >> 4;
    int dx = bx - ax, dy = by - ay;
    if (abs(dx) > 1023 || abs(dy) > 511) return;
    int steps = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
    int gouraud = (st->flags & GPU_GOURAUD) != 0;
    for (int i = 0; i <= steps; ++i) {
        int x = ax, y = ay, cr = v[0].r, cg = v[0].g, cb = v[0].b;
        if (steps) {
            x = ax + (2 * dx * i + (dx >= 0 ? steps : -steps)) / (2 * steps);
            y = ay + (2 * dy * i + (dy >= 0 ? steps : -steps)) / (2 * steps);
            if (gouraud) {
                cr = v[0].r + (v[1].r - v[0].r) * i / steps;
                cg = v[0].g + (v[1].g - v[0].g) * i / steps;
                cb = v[0].b + (v[1].b - v[0].b) * i / steps;
            }
        }
        quad(b, st, (float)x, (float)y, 1.0f, 1.0f, cr, cg, cb, 0.0f, 0.0f, 0);
    }
}
