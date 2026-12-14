/* The BIOS's C library functions (vector 0xA0): strings, memory, rand and
   the heap the game sets up with InitHeap. All work on guest memory. */
#include "psx_io.h"
#include "psx_runtime.h"

#define V0 2

static uint32_t s_rand = 1;
static uint32_t s_heap_start, s_heap_end;

void bios_libc_reset(void) {
    s_rand = 1;
    s_heap_start = s_heap_end = 0;
}

/* ---- heap: blocks of [header: size | used][size bytes] ------------------ */

static uint32_t blk_size(uint32_t h) { return mem_read32(h) & ~3u; }
static int blk_used(uint32_t h) { return (int)(mem_read32(h) & 1u); }
static uint32_t blk_next(uint32_t h) { return h + 4 + blk_size(h); }

static void heap_init(uint32_t addr, uint32_t size) {
    s_heap_start = (addr + 3) & ~3u;
    s_heap_end = (addr + size) & ~3u;
    if (s_heap_end <= s_heap_start + 8) {
        s_heap_start = s_heap_end = 0;
        return;
    }
    mem_write32(s_heap_start, s_heap_end - s_heap_start - 4);
}

static uint32_t heap_alloc(uint32_t n) {
    n = n ? (n + 3) & ~3u : 4;
    for (uint32_t h = s_heap_start; h && h < s_heap_end; h = blk_next(h)) {
        uint32_t size = blk_size(h);
        if (blk_used(h) || size < n) continue;
        if (size >= n + 4 + 8) {
            mem_write32(h + 4 + n, size - n - 4);
            size = n;
        }
        mem_write32(h, size | 1u);
        return h + 4;
    }
    return 0;
}

static int heap_owns(uint32_t p) { return s_heap_start && p >= s_heap_start + 4 && p < s_heap_end; }

static void heap_free(uint32_t p) {
    if (!heap_owns(p)) return;
    mem_write32(p - 4, blk_size(p - 4));
    /* Merge neighbouring free blocks. */
    for (uint32_t h = s_heap_start; h < s_heap_end;) {
        uint32_t n = blk_next(h);
        if (!blk_used(h) && n < s_heap_end && !blk_used(n)) {
            mem_write32(h, blk_size(h) + 4 + blk_size(n));
            continue;
        }
        h = n;
    }
}

/* ---- the A0 table --------------------------------------------------------- */

static int32_t cmp_bytes(uint32_t a, uint32_t b, uint32_t n, int stop_at_nul) {
    for (uint32_t i = 0; i < n; ++i) {
        uint8_t x = mem_read8(a + i), y = mem_read8(b + i);
        if (x != y) return (int32_t)x - (int32_t)y;
        if (stop_at_nul && !x) break;
    }
    return 0;
}

static void move_bytes(uint32_t dst, uint32_t src, uint32_t n) {
    if (dst > src && dst < src + n) {
        for (uint32_t i = n; i-- > 0;) mem_write8(dst + i, mem_read8(src + i));
    } else {
        for (uint32_t i = 0; i < n; ++i) mem_write8(dst + i, mem_read8(src + i));
    }
}

int bios_libc_a0(CPUContext* ctx, uint32_t fn) {
    uint32_t a0 = ctx->r[4], a1 = ctx->r[5], a2 = ctx->r[6], i, r = 0;
    switch (fn) {
        case 0x0E: /* abs */
        case 0x0F: /* labs */
            r = (int32_t)a0 < 0 ? (uint32_t)(-(int32_t)a0) : a0;
            break;
        case 0x15: { /* strcat */
            uint32_t end = a0;
            while (mem_read8(end)) ++end;
            for (i = 0;; ++i) {
                uint8_t c = mem_read8(a1 + i);
                mem_write8(end + i, c);
                if (!c) break;
            }
            r = a0;
            break;
        }
        case 0x18: /* strncmp */
            r = (uint32_t)cmp_bytes(a0, a1, a2, 1);
            break;
        case 0x1A: /* strncpy: pads with zeros up to n */
            for (i = 0; i < a2; ++i) {
                uint8_t c = mem_read8(a1 + i);
                mem_write8(a0 + i, c);
                if (!c) {
                    while (++i < a2) mem_write8(a0 + i, 0);
                    break;
                }
            }
            r = a0;
            break;
        case 0x1E: /* strchr */
            for (i = 0;; ++i) {
                uint8_t c = mem_read8(a0 + i);
                if (c == (uint8_t)a1) {
                    r = a0 + i;
                    break;
                }
                if (!c) break;
            }
            break;
        case 0x1F: /* strrchr */
            for (i = 0;; ++i) {
                uint8_t c = mem_read8(a0 + i);
                if (c == (uint8_t)a1) r = a0 + i;
                if (!c) break;
            }
            break;
        case 0x25: /* toupper */
            r = (a0 & 0xFF) >= 'a' && (a0 & 0xFF) <= 'z' ? a0 - 32 : a0;
            break;
        case 0x26: /* tolower */
            r = (a0 & 0xFF) >= 'A' && (a0 & 0xFF) <= 'Z' ? a0 + 32 : a0;
            break;
        case 0x29: /* bcopy(src, dst, n) */
            move_bytes(a1, a0, a2);
            r = a1;
            break;
        case 0x2C: /* memmove */
            move_bytes(a0, a1, a2);
            r = a0;
            break;
        case 0x2D: /* memcmp */
            r = (uint32_t)cmp_bytes(a0, a1, a2, 0);
            break;
        case 0x2E: /* memchr */
            for (i = 0; i < a2; ++i)
                if (mem_read8(a0 + i) == (uint8_t)a1) {
                    r = a0 + i;
                    break;
                }
            break;
        case 0x2F: /* rand */
            s_rand = s_rand * 0x41C64E6Du + 0x3039u;
            r = (s_rand >> 16) & 0x7FFFu;
            break;
        case 0x30: /* srand */
            s_rand = a0;
            break;
        case 0x33: /* malloc */
            r = heap_alloc(a0);
            break;
        case 0x34: /* free */
            heap_free(a0);
            break;
        case 0x37: { /* calloc(count, size) */
            uint32_t n = a0 * a1;
            r = heap_alloc(n);
            for (i = 0; r && i < n; ++i) mem_write8(r + i, 0);
            break;
        }
        case 0x38: { /* realloc */
            if (!a0) {
                r = heap_alloc(a1);
                break;
            }
            if (!a1) {
                heap_free(a0);
                break;
            }
            r = heap_alloc(a1);
            if (r && heap_owns(a0)) {
                uint32_t old = blk_size(a0 - 4);
                move_bytes(r, a0, old < a1 ? old : a1);
                heap_free(a0);
            }
            break;
        }
        case 0x39: /* InitHeap(addr, size) */
            heap_init(a0, a1);
            break;
        case 0x44: /* FlushCache: the recompiled code has no instruction cache */
            break;
        default:
            return 0;
    }
    ctx->r[V0] = r;
    return 1;
}
