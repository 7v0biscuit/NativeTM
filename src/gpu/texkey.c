#include "texkey.h"

#include <stdio.h>
#include <string.h>

#include "gpu.h"

#define FNV_OFFSET 0xcbf29ce484222325ull
#define FNV_PRIME 0x100000001b3ull

uint64_t texkey_hash(const uint16_t* values, size_t n) {
    uint64_t h = FNV_OFFSET;
    for (size_t i = 0; i < n; ++i) {
        h = (h ^ (values[i] & 0xFF)) * FNV_PRIME;
        h = (h ^ (values[i] >> 8)) * FNV_PRIME;
    }
    return h;
}

/* A remembered hash of a rectangle of video memory (x may wrap). */
typedef struct {
    int valid;
    uint32_t id; /* palettes: clut | depth << 16 */
    int x, y, w, h;
    uint64_t hash;
} Area;

static Area s_pages[32][3];
#define PALETTES 1024
static Area s_palettes[PALETTES];

void texkey_reset(void) {
    memset(s_pages, 0, sizeof s_pages);
    memset(s_palettes, 0, sizeof s_palettes);
}

static uint64_t hash_area(int x, int y, int w, int h) {
    const uint16_t* vram = gpu_vram();
    uint64_t hv = FNV_OFFSET;
    for (int j = 0; j < h; ++j) {
        const uint16_t* row = vram + (size_t)((y + j) & (GPU_VRAM_HEIGHT - 1)) * GPU_VRAM_WIDTH;
        for (int i = 0; i < w; ++i) {
            uint16_t v = row[(x + i) & (GPU_VRAM_WIDTH - 1)];
            hv = (hv ^ (v & 0xFF)) * FNV_PRIME;
            hv = (hv ^ (v >> 8)) * FNV_PRIME;
        }
    }
    return hv;
}

/* Whether two wrapping ranges [a, a + an) and [b, b + bn) of a circle of size
   m share a place. */
static int ranges_meet(int a, int an, int b, int bn, int m) {
    if (an >= m || bn >= m) return 1;
    int d = ((b - a) % m + m) % m; /* where b starts, seen from a */
    return d < an || (m - d) < bn;
}

static int areas_meet(const Area* r, int x, int y, int w, int h) {
    return ranges_meet(r->x, r->w, x, w, GPU_VRAM_WIDTH) && ranges_meet(r->y, r->h, y, h, GPU_VRAM_HEIGHT);
}

void texkey_written(int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) return;
    for (int p = 0; p < 32; ++p)
        for (int d = 0; d < 3; ++d)
            if (s_pages[p][d].valid && areas_meet(&s_pages[p][d], x, y, w, h)) s_pages[p][d].valid = 0;
    for (int i = 0; i < PALETTES; ++i)
        if (s_palettes[i].valid && areas_meet(&s_palettes[i], x, y, w, h)) s_palettes[i].valid = 0;
}

static uint64_t remembered(Area* a, uint32_t id, int x, int y, int w, int h) {
    if (!a->valid || a->id != id) {
        a->valid = 1;
        a->id = id;
        a->x = x, a->y = y, a->w = w, a->h = h;
        a->hash = hash_area(x, y, w, h);
    }
    return a->hash;
}

int texkey_of(uint16_t texpage, uint16_t clut, TexKey* out) {
    int depth = (texpage >> 7) & 3;
    if (depth == 3) depth = 2;
    int page = texpage & 31;
    int px = (page & 15) * 64, py = ((page >> 4) & 1) * 256;
    out->depth = depth;
    out->page = remembered(&s_pages[page][depth], (uint32_t)page, px, py, 64 << depth, 256);
    out->palette = 0;
    if (depth < 2) {
        uint32_t id = (uint32_t)clut | (uint32_t)depth << 16;
        int cx = (clut & 63) * 16, cy = (clut >> 6) & 511;
        Area* a = &s_palettes[(id * 2654435761u) >> 22];
        out->palette = remembered(a, id, cx, cy, depth ? 256 : 16, 1);
    }
    return 1;
}

void texkey_name(const TexKey* k, char out[40]) {
    if (k->depth < 2)
        snprintf(out, 40, "%016llx-%016llx.png", (unsigned long long)k->page, (unsigned long long)k->palette);
    else
        snprintf(out, 40, "%016llx.png", (unsigned long long)k->page);
}
