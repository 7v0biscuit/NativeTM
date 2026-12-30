/* GP0: drawing and transfer commands.
 *
 * Words are assembled into packets here. Drawing packets become GpuVertex
 * lists handed to the backend; fills, copies and CPU transfers are applied to
 * the 1x VRAM copy and then reported to the backend so it can mirror them. */
#include <stdlib.h>
#include <string.h>

#include "backend.h"
#include "texdump.h"
#include "texkey.h"
#include "gpu_internal.h"

#define VRAM_AT(x, y) g_vram[((y) & (GPU_VRAM_HEIGHT - 1)) * GPU_VRAM_WIDTH + ((x) & (GPU_VRAM_WIDTH - 1))]

/* Polyline state: the last complete vertex and a colour waiting for its
   position (shaded polylines send colour, then position). */
static GpuVertex s_line_prev;
static int s_line_have_prev;
static uint32_t s_line_colour;
static int s_line_want_colour;

void gpu_gp0_reset(void) {
    g_gpu.cmd_len = 0;
    g_gpu.cmd_need = 0;
    g_gpu.polyline = 0;
    g_gpu.upload_active = 0;
    g_gpu.download_active = 0;
    s_line_have_prev = 0;
    s_line_want_colour = 0;
}

/* ---- helpers ---------------------------------------------------------- */

static int sign11(uint32_t v) { return (int)((v & 0x7FF) ^ 0x400) - 0x400; }

static uint16_t rgb24_to_15(uint32_t c) {
    uint32_t r = (c >> 3) & 0x1F, g = (c >> 11) & 0x1F, b = (c >> 19) & 0x1F;
    return (uint16_t)(r | (g << 5) | (b << 10));
}

static GpuPreciseLookup s_precise;

void gpu_set_precise_lookup(GpuPreciseLookup fn) { s_precise = fn; }

static GpuPointLookup s_point;

void gpu_set_point_lookup(GpuPointLookup fn) { s_point = fn; }

/* Widescreen: what the game draws flat (not projected by the GTE) is narrowed
   by 3/4 around the middle of the display, so it keeps its proportions in a
   16:9 picture. */
static GpuFrom3dLookup s_wide2d;

void gpu_set_widescreen_2d(GpuFrom3dLookup fn) { s_wide2d = fn; }

static int s_split_mode;
static GpuFrom3dLookup s_from_gte;
static GpuCopiedLookup s_copied;
static GpuMiddleLookup s_middle;

void gpu_set_copied_lookup(GpuFrom3dLookup from_gte, GpuCopiedLookup copied, GpuMiddleLookup middle) {
    s_from_gte = from_gte;
    s_copied = from_gte ? copied : NULL;
    s_middle = middle;
}

/* Which of a shape's n corners are copies of projected positions. */
static void find_copies(const uint32_t* w, const int* at, int n, GpuProjected* copy, int* is_copy) {
    int known = 0, found = 0;
    for (int i = 0; i < n; ++i) is_copy[i] = 0;
    if (!s_copied || !(s_precise || s_wide2d || s_split_mode || s_point)) return;
    for (int i = 0; i < n; ++i) {
        const uint32_t addr = g_gpu.cmd_addr[at[i]];
        if (addr == GPU_NO_ADDR) continue;
        if (s_from_gte(addr, w[at[i]])) ++known;
        else found += is_copy[i] = s_copied(w[at[i]], &copy[i]) != 0;
    }
    if (!known && found < n)
        for (int i = 0; i < n; ++i) is_copy[i] = 0;
}

static GpuFrom3dLookup s_split_fn;

void gpu_set_split_2d(int mode, GpuFrom3dLookup fn) {
    s_split_mode = fn && (mode == 1 || mode == 2) ? mode : 0;
    s_split_fn = s_split_mode ? fn : NULL;
}

/* Which axis the current drawing area splits (1 y, 2 x), or 0. */
static int split_axis(void) {
    if (!s_split_mode) return 0;
    GpuDisplay d = gpu_display();
    if (s_split_mode == 1) return g_gpu.area_y1 - g_gpu.area_y0 + 1 <= d.height / 2 + 1 ? 1 : 0;
    return g_gpu.area_x1 - g_gpu.area_x0 + 1 <= d.width / 2 + 1 ? 2 : 0;
}

/* Halves a flat shape's height (axis 1) or width (axis 2) around its own
   centre: sprites placed at a projected point and HUD pieces stay where they
   are, at the size they should have once the half is stretched. Only the
   vertices marked flat move; the centre is theirs. */
static void split_shape(GpuVertex* v, const int* flat, int n, int axis) {
    int32_t lo = 0, hi = 0;
    int any = 0;
    for (int i = 0; i < n; ++i) {
        if (!flat[i]) continue;
        int32_t c = axis == 1 ? v[i].y : v[i].x;
        if (!any || c < lo) lo = c;
        if (!any || c > hi) hi = c;
        any = 1;
    }
    if (!any) return;
    const int32_t mid = (lo + hi) / 2;
    for (int i = 0; i < n; ++i) {
        if (!flat[i]) continue;
        if (axis == 1) v[i].y = mid + (v[i].y - mid) / 2;
        else v[i].x = mid + (v[i].x - mid) / 2;
        v[i].exact_x = v[i].x;
        v[i].exact_y = v[i].y;
    }
}

/* Whether a vertex word is one the game made itself (not GTE-projected). */
static int is_flat(uint32_t xy, uint32_t addr) { return addr == GPU_NO_ADDR || !s_split_fn(addr, xy); }

static int display_width(void) {
    if (g_gpu.display_mode & 0x40) return 368;
    static const int k_widths[4] = {256, 320, 512, 640};
    return k_widths[g_gpu.display_mode & 3];
}

/* x in 1/16 pixels including the drawing offset. */
static int32_t narrow_x16(int32_t x16) {
    int32_t mid16 = (g_gpu.offset_x + display_width() / 2) * 16;
    return mid16 + (x16 - mid16) * 3 / 4;
}

/* Widescreen: a piece the game projected around a place of its own, such as the
   symbol in a gauge, moves with the display drawn around it. Returns by how
   much, in sixteenths. */
static int32_t moves_with_display(const uint32_t* w, const int* at, int n, const GpuProjected* copy, const int* is_copy) {
    if (!s_wide2d || !s_middle) return 0;
    for (int k = 0; k < 2 * n; ++k) { /* first those known for sure, then the copies */
        const int i = k % n;
        const uint32_t addr = g_gpu.cmd_addr[at[i]];
        int32_t middle16;
        if (k < n ? is_copy[i] || addr == GPU_NO_ADDR || !s_middle(addr, w[at[i]], &middle16) : !is_copy[i]) continue;
        if (k >= n) middle16 = copy[i].middle16;
        middle16 += g_gpu.offset_x * 16;
        if (abs(middle16 - (g_gpu.area_x0 + g_gpu.area_x1 + 1) * 8) <= 8 * 16) return 0; /* the view's own middle */
        return narrow_x16(middle16) - middle16;
    }
    return 0;
}

/* copy: of what xy is a copy, or NULL. */
static GpuVertex make_vertex(uint32_t xy, uint32_t colour, uint32_t addr, const GpuProjected* copy) {
    GpuVertex v;
    int32_t px, py;
    if (s_precise && addr != GPU_NO_ADDR && s_precise(addr, xy, &px, &py)) {
        v.x = px + g_gpu.offset_x * 16;
        v.y = py + g_gpu.offset_y * 16;
    } else if (s_precise && copy && copy->precise) {
        v.x = copy->x16 + g_gpu.offset_x * 16;
        v.y = copy->y16 + g_gpu.offset_y * 16;
    } else {
        v.x = (sign11(xy) + g_gpu.offset_x) * 16;
        v.y = (sign11(xy >> 16) + g_gpu.offset_y) * 16;
    }
    if (s_wide2d && !copy && (addr == GPU_NO_ADDR || !s_wide2d(addr, xy))) v.x = narrow_x16(v.x);
    v.r = (uint8_t)colour;
    v.g = (uint8_t)(colour >> 8);
    v.b = (uint8_t)(colour >> 16);
    v.u = 0;
    v.v = 0;
    v.depth = 0.0f;
    v.exact_x = v.x;
    v.exact_y = v.y;
    v.point = s_point && addr != GPU_NO_ADDR ? s_point(addr, xy, &v.depth, &px, &py) : 0;
    if (!v.point && s_point && copy) {
        v.point = copy->point;
        v.depth = copy->depth;
        px = copy->x16;
        py = copy->y16;
    }
    if (v.point) {
        v.exact_x = px + g_gpu.offset_x * 16;
        v.exact_y = py + g_gpu.offset_y * 16;
    }
    return v;
}

static GpuDrawState make_state(uint32_t cmd, uint16_t clut, int dither_allowed) {
    GpuDrawState s;
    memset(&s, 0, sizeof(s));
    s.texpage = g_gpu.texpage;
    s.clut = clut;
    s.texwindow = g_gpu.texwindow;
    s.clip_x0 = (int16_t)g_gpu.area_x0;
    s.clip_y0 = (int16_t)g_gpu.area_y0;
    s.clip_x1 = (int16_t)g_gpu.area_x1;
    s.clip_y1 = (int16_t)g_gpu.area_y1;
    s.semi_mode = (uint8_t)((g_gpu.texpage >> 5) & 3);
    if (cmd & 0x02000000u) s.flags |= GPU_SEMI;
    if (g_gpu.set_mask) s.flags |= GPU_SET_MASK;
    if (g_gpu.check_mask) s.flags |= GPU_CHECK_MASK;
    if (dither_allowed && (g_gpu.texpage & 0x200)) s.flags |= GPU_DITHER;
    return s;
}

/* Writes one pixel from a transfer or copy, honouring the E6 mask settings. */
static void put_masked(int x, int y, uint16_t p) {
    uint16_t* d = &VRAM_AT(x, y);
    if (g_gpu.check_mask && (*d & 0x8000)) return;
    *d = (uint16_t)(p | (g_gpu.set_mask ? 0x8000 : 0));
}

static int xfer_w(uint32_t w) { return (int)(((w & 0xFFFF) - 1) & 0x3FF) + 1; }
static int xfer_h(uint32_t w) { return (int)(((w >> 16) - 1) & 0x1FF) + 1; }

/* ---- packet length ---------------------------------------------------- */

static int packet_length(uint32_t word) {
    uint32_t c = word >> 24;
    switch (c >> 5) {
        case 1: { /* polygon */
            int n = (c & 0x08) ? 4 : 3;
            int tex = (c & 0x04) ? 1 : 0;
            int shaded = (c & 0x10) ? 1 : 0;
            return 1 + n * (1 + tex) + (shaded ? n - 1 : 0);
        }
        case 2: /* line; polylines run until the terminator */
            return (c & 0x10) ? 4 : 3;
        case 3: { /* rectangle */
            int len = 2;
            if (c & 0x04) len++;
            if (((c >> 3) & 3) == 0) len++;
            return len;
        }
        case 4: return 4;  /* VRAM copy */
        case 5: return 3;  /* CPU -> VRAM, then data */
        case 6: return 3;  /* VRAM -> CPU */
        default: break;
    }
    if (c == 0x02) return 3;
    return 1;
}

/* ---- command execution ------------------------------------------------ */

void gpu_fill_1x(int x, int y, int width, int height, uint16_t colour) {
    for (int j = 0; j < height; ++j)
        for (int i = 0; i < width; ++i) VRAM_AT(x + i, y + j) = colour;
}

static void do_fill(const uint32_t* w) {
    uint16_t colour = rgb24_to_15(w[0]);
    int x = (int)(w[1] & 0x3F0), y = (int)((w[1] >> 16) & 0x1FF);
    int width = (int)(((w[2] & 0x3FF) + 15) & ~15u), height = (int)((w[2] >> 16) & 0x1FF);
    gpu_fill_1x(x, y, width, height, colour);
    texkey_written(x, y, width, height);
    if (g_gpu.backend && g_gpu.backend->fill) g_gpu.backend->fill(g_gpu.backend->self, x, y, width, height, colour);
}

static void do_copy(const uint32_t* w) {
    int sx = (int)(w[1] & 0x3FF), sy = (int)((w[1] >> 16) & 0x1FF);
    int dx = (int)(w[2] & 0x3FF), dy = (int)((w[2] >> 16) & 0x1FF);
    int width = xfer_w(w[3]), height = xfer_h(w[3]);
    /* The whole source is read before anything is written, so overlapping
       copies move the rectangle intact (GPU backends copy the same way). */
    static uint16_t buf[GPU_VRAM_WIDTH * GPU_VRAM_HEIGHT];
    for (int j = 0; j < height; ++j)
        for (int i = 0; i < width; ++i) buf[j * width + i] = VRAM_AT(sx + i, sy + j);
    for (int j = 0; j < height; ++j)
        for (int i = 0; i < width; ++i) put_masked(dx + i, dy + j, buf[j * width + i]);
    texkey_written(dx, dy, width, height);
    if (g_gpu.backend && g_gpu.backend->copy)
        g_gpu.backend->copy(g_gpu.backend->self, sx, sy, dx, dy, width, height);
}

static void upload_pixel(uint16_t p) {
    int i = g_gpu.upload_i++;
    put_masked(g_gpu.upload_x + i % g_gpu.upload_w, g_gpu.upload_y + i / g_gpu.upload_w, p);
}

static void upload_word(uint32_t word) {
    int total = g_gpu.upload_w * g_gpu.upload_h;
    if (g_gpu.upload_i < total) upload_pixel((uint16_t)word);
    if (g_gpu.upload_i < total) upload_pixel((uint16_t)(word >> 16));
    if (g_gpu.upload_i >= total) {
        g_gpu.upload_active = 0;
        texkey_written(g_gpu.upload_x, g_gpu.upload_y, g_gpu.upload_w, g_gpu.upload_h);
        if (g_gpu.backend && g_gpu.backend->write)
            g_gpu.backend->write(g_gpu.backend->self, g_gpu.upload_x, g_gpu.upload_y, g_gpu.upload_w,
                                 g_gpu.upload_h);
    }
}

void gpu_put(int x, int y, int w, int h, const uint16_t* pixels) {
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) VRAM_AT(x + i, y + j) = pixels[j * w + i];
    texkey_written(x, y, w, h);
    if (g_gpu.backend && g_gpu.backend->write) g_gpu.backend->write(g_gpu.backend->self, x, y, w, h);
}

/* The GPU skips triangles more than 1023 pixels wide or 511 tall. */
static int oversized(const GpuVertex* v) {
    int minx = v[0].x, maxx = v[0].x, miny = v[0].y, maxy = v[0].y;
    for (int i = 1; i < 3; ++i) {
        if (v[i].x < minx) minx = v[i].x;
        if (v[i].x > maxx) maxx = v[i].x;
        if (v[i].y < miny) miny = v[i].y;
        if (v[i].y > maxy) maxy = v[i].y;
    }
    return maxx - minx > 1023 * 16 || maxy - miny > 511 * 16;
}

static int s_true_textures;

void gpu_set_true_textures(int on) { s_true_textures = on; }
static int s_smooth_textures;
void gpu_set_smooth_textures(int on) { s_smooth_textures = on != 0; }
int gpu_smooth_textures(void) { return s_smooth_textures; }

/* Some corners aren't drawn where they are, which bends what they belong to:
   one further out than the GTE can say is cut off at the limit, and a game that
   splits a piece in two may put the new corner in the wrong place (rt_halved).
   They go where they are. */
static void put_right(GpuVertex* v) {
    if (abs(v->exact_x - v->x) > 32) v->x = v->exact_x;
    if (abs(v->exact_y - v->y) > 32) v->y = v->exact_y;
}

static void do_polygon(const uint32_t* w) {
    uint32_t c = w[0] >> 24;
    int n = (c & 0x08) ? 4 : 3;
    int tex = (c & 0x04) != 0, shaded = (c & 0x10) != 0;
    GpuVertex v[4];
    int flat[4] = {0, 0, 0, 0};
    const int axis = split_axis();
    uint16_t clut = 0;
    int k = 1;
    uint32_t colour = w[0];
    int at[4], is_copy[4];
    GpuProjected copy[4];
    for (int i = 0; i < n; ++i) at[i] = 1 + i * (1 + tex + shaded);
    find_copies(w, at, n, copy, is_copy);
    const int32_t aside = moves_with_display(w, at, n, copy, is_copy);
    for (int i = 0; i < n; ++i) {
        if (shaded && i > 0) colour = w[k++];
        v[i] = make_vertex(w[k], colour, g_gpu.cmd_addr[k], is_copy[i] ? &copy[i] : NULL);
        if (aside && (is_copy[i] || s_wide2d(g_gpu.cmd_addr[k], w[k]))) {
            v[i].x += aside;
            v[i].exact_x += aside;
        }
        if (axis) flat[i] = !is_copy[i] && is_flat(w[k], g_gpu.cmd_addr[k]);
        k++;
        if (tex) {
            uint32_t uv = w[k++];
            v[i].u = (uint8_t)uv;
            v[i].v = (uint8_t)(uv >> 8);
            if (i == 0) clut = (uint16_t)(uv >> 16);
            if (i == 1) /* texpage attribute: bits 0-8 and texture disable */
                g_gpu.texpage = (uint16_t)((g_gpu.texpage & ~0x9FFu) | ((uv >> 16) & 0x9FF));
        }
    }
    if (axis) split_shape(v, flat, n, axis);
    int raw = tex && (c & 0x01);
    GpuDrawState s = make_state(w[0], clut, shaded || (tex && !raw));
    if (tex) s.flags |= GPU_TEXTURED;
    if (tex && texdump_on()) texdump_draw(s.texpage, s.clut);
    if (raw) s.flags |= GPU_RAW;
    if (shaded) s.flags |= GPU_GOURAUD;
    if (!g_gpu.backend || !g_gpu.backend->triangle) return;
    /* What the console skips goes by where it would draw it. */
    const int skip[2] = {oversized(v), n == 4 && oversized(v + 1)};
    for (int i = 0; i < n; ++i) put_right(&v[i]);
    const uint8_t flags = s.flags;
    for (int t = 0; t + 3 <= n; ++t) {
        if (skip[t]) continue;
        const int known = v[t].depth > 0.0f && v[t + 1].depth > 0.0f && v[t + 2].depth > 0.0f;
        s.flags = (uint8_t)(flags | (tex && known && s_true_textures ? GPU_PERSPECTIVE : 0));
        g_gpu.backend->triangle(g_gpu.backend->self, &s, v + t);
    }
}

static void emit_line(uint32_t cmd, const GpuVertex* a, const GpuVertex* b) {
    if (!g_gpu.backend || !g_gpu.backend->line) return;
    int shaded = (cmd & 0x10000000u) != 0;
    GpuDrawState s = make_state(cmd, 0, shaded);
    if (shaded) s.flags |= GPU_GOURAUD;
    GpuVertex v[2] = {*a, *b};
    g_gpu.backend->line(g_gpu.backend->self, &s, v);
}

static void do_line(const uint32_t* w) {
    int shaded = (w[0] & 0x10000000u) != 0;
    const int at[2] = {1, shaded ? 3 : 2};
    int is_copy[2];
    GpuProjected copy[2];
    find_copies(w, at, 2, copy, is_copy);
    GpuVertex a = make_vertex(w[1], w[0], g_gpu.cmd_addr[1], is_copy[0] ? &copy[0] : NULL);
    GpuVertex b = make_vertex(w[at[1]], shaded ? w[2] : w[0], g_gpu.cmd_addr[at[1]], is_copy[1] ? &copy[1] : NULL);
    const int axis = split_axis();
    if (axis) {
        GpuVertex v[2] = {a, b};
        const int flat[2] = {!is_copy[0] && is_flat(w[1], g_gpu.cmd_addr[1]), !is_copy[1] && is_flat(w[at[1]], g_gpu.cmd_addr[at[1]])};
        split_shape(v, flat, 2, axis);
        a = v[0];
        b = v[1];
    }
    emit_line(w[0], &a, &b);
}

static void do_rect(const uint32_t* w) {
    uint32_t c = w[0] >> 24;
    int tex = (c & 0x04) != 0;
    int k = 1;
    GpuVertex tl = make_vertex(w[k++], w[0], GPU_NO_ADDR, NULL); /* sprites stay on whole pixels */
    uint16_t clut = 0;
    if (tex) {
        uint32_t uv = w[k++];
        tl.u = (uint8_t)uv;
        tl.v = (uint8_t)(uv >> 8);
        clut = (uint16_t)(uv >> 16);
    }
    int width, height;
    switch ((c >> 3) & 3) {
        case 0: width = (int)(w[k] & 0x3FF); height = (int)((w[k] >> 16) & 0x1FF); break;
        case 1: width = height = 1; break;
        case 2: width = height = 8; break;
        default: width = height = 16; break;
    }
    int raw = tex && (c & 0x01);
    GpuDrawState s = make_state(w[0], clut, 0);
    if (tex) s.flags |= GPU_TEXTURED;
    if (tex && texdump_on()) texdump_draw(s.texpage, s.clut);
    if (raw) s.flags |= GPU_RAW;
    int axis = split_axis();
    if (s_wide2d || axis) {
        /* Narrowed or split sprites are drawn as two textured triangles from
           the unchanged corners. */
        if (!g_gpu.backend || !g_gpu.backend->triangle || width <= 0 || height <= 0) return;
        int32_t rx = (sign11(w[1]) + g_gpu.offset_x) * 16, ry = (sign11(w[1] >> 16) + g_gpu.offset_y) * 16;
        int32_t x0 = rx, x1 = rx + (int32_t)width * 16, y0 = ry, y1 = ry + (int32_t)height * 16;
        if (s_wide2d) {
            x0 = narrow_x16(x0);
            x1 = x0 + (int32_t)width * 16 * 3 / 4;
        }
        if (axis) {
            GpuVertex c[2] = {tl, tl};
            const int both[2] = {1, 1};
            c[0].x = x0; c[0].y = y0;
            c[1].x = x1; c[1].y = y1;
            split_shape(c, both, 2, axis);
            x0 = c[0].x; y0 = c[0].y;
            x1 = c[1].x; y1 = c[1].y;
        }
        GpuVertex q[4];
        for (int i = 0; i < 4; ++i) {
            q[i] = tl;
            q[i].x = (i & 1) ? x1 : x0;
            q[i].y = (i & 2) ? y1 : y0;
            q[i].exact_x = q[i].x;
            q[i].exact_y = q[i].y;
            int u = tl.u + ((i & 1) ? width : 0), vv = tl.v + ((i & 2) ? height : 0);
            q[i].u = (uint8_t)(u > 255 ? 255 : u);
            q[i].v = (uint8_t)(vv > 255 ? 255 : vv);
        }
        g_gpu.backend->triangle(g_gpu.backend->self, &s, q);
        g_gpu.backend->triangle(g_gpu.backend->self, &s, q + 1);
        return;
    }
    if (g_gpu.backend && g_gpu.backend->rect)
        g_gpu.backend->rect(g_gpu.backend->self, &s, tl.x / 16, tl.y / 16, width, height, &tl);
}

static void do_environment(uint32_t word) {
    uint32_t v = word & 0x00FFFFFFu;
    switch (word >> 24) {
        case 0xE1: g_gpu.texpage = (uint16_t)(v & 0x3FFF); break;
        case 0xE2: g_gpu.texwindow = v & 0xFFFFF; break;
        case 0xE3: g_gpu.area_x0 = (int)(v & 0x3FF); g_gpu.area_y0 = (int)((v >> 10) & 0x1FF); break;
        case 0xE4: g_gpu.area_x1 = (int)(v & 0x3FF); g_gpu.area_y1 = (int)((v >> 10) & 0x1FF); break;
        case 0xE5: g_gpu.offset_x = sign11(v); g_gpu.offset_y = sign11(v >> 11); break;
        case 0xE6: g_gpu.set_mask = (int)(v & 1); g_gpu.check_mask = (int)((v >> 1) & 1); break;
        default: break;
    }
}

static void execute(const uint32_t* w) {
    uint32_t c = w[0] >> 24;
    switch (c >> 5) {
        case 1: do_polygon(w); return;
        case 2: do_line(w); return;
        case 3: do_rect(w); return;
        case 4: do_copy(w); return;
        case 5:
            g_gpu.upload_x = (int)(w[1] & 0x3FF);
            g_gpu.upload_y = (int)((w[1] >> 16) & 0x1FF);
            g_gpu.upload_w = xfer_w(w[2]);
            g_gpu.upload_h = xfer_h(w[2]);
            g_gpu.upload_i = 0;
            g_gpu.upload_active = 1;
            return;
        case 6:
            g_gpu.download_x = (int)(w[1] & 0x3FF);
            g_gpu.download_y = (int)((w[1] >> 16) & 0x1FF);
            g_gpu.download_w = xfer_w(w[2]);
            g_gpu.download_h = xfer_h(w[2]);
            g_gpu.download_i = 0;
            g_gpu.download_active = 1;
            if (g_gpu.backend && g_gpu.backend->sync_read)
                g_gpu.backend->sync_read(g_gpu.backend->self, g_gpu.download_x, g_gpu.download_y,
                                         g_gpu.download_w, g_gpu.download_h);
            return;
        default: break;
    }
    if (c == 0x02) do_fill(w);
    else if (c == 0x1F) g_gpu.irq = 1;
    else if (c >= 0xE1 && c <= 0xE6) do_environment(w[0]);
}

/* ---- polylines -------------------------------------------------------- */

static int is_terminator(uint32_t w) { return (w & 0xF000F000u) == 0x50005000u; }

static void polyline_word(uint32_t word, uint32_t addr) {
    uint32_t cmd = g_gpu.cmd[0];
    int shaded = (cmd & 0x10000000u) != 0;
    /* The terminator is recognised once two vertices have been seen. */
    if (s_line_have_prev && g_gpu.cmd_len >= 3 && is_terminator(word)) {
        g_gpu.polyline = 0;
        g_gpu.cmd_len = 0;
        s_line_have_prev = 0;
        s_line_want_colour = 0;
        return;
    }
    g_gpu.cmd_len++;
    if (shaded && s_line_want_colour) {
        s_line_colour = word;
        s_line_want_colour = 0;
        return;
    }
    GpuVertex v = make_vertex(word, shaded ? s_line_colour : cmd, addr, NULL);
    if (s_line_have_prev) emit_line(cmd, &s_line_prev, &v);
    s_line_prev = v;
    s_line_have_prev = 1;
    s_line_want_colour = shaded;
}

/* ---- entry points ----------------------------------------------------- */

void gpu_gp0_word(uint32_t word, uint32_t addr) {
    if (g_gpu.upload_active) {
        upload_word(word);
        return;
    }
    if (g_gpu.polyline) {
        polyline_word(word, addr);
        return;
    }
    if (g_gpu.cmd_len == 0) {
        uint32_t c = word >> 24;
        if ((c >> 5) == 2 && (c & 0x08)) { /* polyline */
            g_gpu.cmd[0] = word;
            g_gpu.cmd_len = 1;
            g_gpu.polyline = 1;
            s_line_have_prev = 0;
            s_line_colour = word;
            s_line_want_colour = 0;
            return;
        }
        g_gpu.cmd_need = packet_length(word);
    }
    g_gpu.cmd_addr[g_gpu.cmd_len] = addr;
    g_gpu.cmd[g_gpu.cmd_len++] = word;
    if (g_gpu.cmd_len < g_gpu.cmd_need) return;
    g_gpu.cmd_len = 0;
    execute(g_gpu.cmd);
}

uint32_t gpu_gp0_read(void) {
    if (!g_gpu.download_active) return 0;
    uint32_t out = 0;
    int total = g_gpu.download_w * g_gpu.download_h;
    for (int half = 0; half < 2; ++half) {
        int i = g_gpu.download_i++;
        uint16_t p = VRAM_AT(g_gpu.download_x + i % g_gpu.download_w, g_gpu.download_y + i / g_gpu.download_w);
        out |= (uint32_t)p << (16 * half);
    }
    if (g_gpu.download_i >= total) g_gpu.download_active = 0;
    return out;
}
