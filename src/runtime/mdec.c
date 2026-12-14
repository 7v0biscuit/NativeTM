/* The movie decoder (MDEC, 0x1F801820-0x1F801827, DMA channels 0 and 1).
   A decode command runs as soon as all its input words have arrived; the
   pixels wait in an output queue for the game to read. */
#include <stdlib.h>
#include <string.h>

#include "psx_io.h"
#include "psx_runtime.h"

static const uint8_t k_zigzag[64] = {
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
    41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
    30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

static uint8_t s_qt_y[64], s_qt_c[64];
static int16_t s_scale[64];
static uint32_t s_cmd;          /* the command being fed */
static uint32_t s_remaining;    /* its input words still to come */
static uint32_t s_out_flags;    /* output format of the last decode (status bits 26-23) */
static int s_enable_in, s_enable_out;
static uint32_t* s_in;          /* input words of the current command */
static uint32_t s_in_n, s_in_cap;
static uint32_t* s_out;         /* decoded words waiting to be read */
static uint32_t s_out_n, s_out_pos, s_out_cap;
static uint32_t s_byte_acc, s_byte_n; /* bytes being packed into a word */

static void out_word(uint32_t w) {
    if (s_out_n == s_out_cap) {
        uint32_t cap = s_out_cap ? s_out_cap * 2 : 4096;
        uint32_t* p = (uint32_t*)realloc(s_out, cap * sizeof(*p));
        if (!p) return;
        s_out = p;
        s_out_cap = cap;
    }
    s_out[s_out_n++] = w;
}

static void out_byte(uint8_t b) {
    s_byte_acc |= (uint32_t)b << (8 * s_byte_n);
    if (++s_byte_n == 4) {
        out_word(s_byte_acc);
        s_byte_acc = s_byte_n = 0;
    }
}

void mdec_reset(void) {
    s_cmd = s_remaining = s_out_flags = 0;
    s_enable_in = s_enable_out = 0;
    s_in_n = s_out_n = s_out_pos = 0;
    s_byte_acc = s_byte_n = 0;
}

/* ---- decoding ------------------------------------------------------------ */

typedef struct {
    const uint32_t* words;
    uint32_t n, pos; /* in halfwords */
} Halfwords;

static int hw_more(const Halfwords* h) { return h->pos < h->n; }
static uint16_t hw_next(Halfwords* h) {
    uint32_t w = h->words[h->pos / 2];
    uint16_t v = (uint16_t)(h->pos & 1 ? w >> 16 : w);
    ++h->pos;
    return v;
}
static int32_t s10(uint16_t v) { return (int32_t)((uint32_t)(v & 0x3FF) << 22) >> 22; }
static int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }

static void idct(int32_t blk[64]) {
    int32_t tmp[64];
    int32_t* src = blk;
    int32_t* dst = tmp;
    for (int pass = 0; pass < 2; ++pass) {
        for (int x = 0; x < 8; ++x)
            for (int y = 0; y < 8; ++y) {
                int64_t sum = 0;
                for (int z = 0; z < 8; ++z) sum += (int64_t)src[y + z * 8] * (s_scale[x + z * 8] / 8);
                dst[x + y * 8] = (int32_t)((sum + 0xFFF) >> 13);
            }
        int32_t* t = src;
        src = dst;
        dst = t;
    }
    /* After two passes the result is back in blk. */
}

/* One 8x8 block of run-length codes; 0 when the input has run out. */
static int decode_block(Halfwords* h, const uint8_t qt[64], int32_t blk[64]) {
    memset(blk, 0, 64 * sizeof(*blk));
    while (hw_more(h)) { /* skip padding between blocks */
        uint32_t save = h->pos;
        if (hw_next(h) != 0xFE00) {
            h->pos = save;
            break;
        }
    }
    if (!hw_more(h)) return 0;
    uint16_t n = hw_next(h);
    int k = 0;
    int32_t q = (n >> 10) & 63;
    int32_t val = s10(n) * qt[0];
    for (;;) {
        if (q == 0) val = s10(n) * 2;
        val = clampi(val, -0x400, 0x3FF);
        if (q > 0) blk[k_zigzag[k]] = val;
        else blk[k] = val;
        if (!hw_more(h)) break;
        n = hw_next(h);
        k += ((n >> 10) & 63) + 1;
        if (k > 63) break;
        val = (s10(n) * qt[k] * q + 4) >> 3;
    }
    idct(blk);
    return 1;
}

static uint8_t sample_byte(int32_t v, int is_signed) {
    uint8_t b = (uint8_t)clampi(v, -128, 127);
    return is_signed ? b : (uint8_t)(b ^ 0x80);
}

static void out_pixel(uint8_t r, uint8_t g, uint8_t b, int depth, int bit15) {
    if (depth == 2) {
        out_byte(r);
        out_byte(g);
        out_byte(b);
        return;
    }
    uint16_t px = (uint16_t)((r >> 3) | (g >> 3) << 5 | (b >> 3) << 10 | (bit15 ? 0x8000 : 0));
    out_byte((uint8_t)px);
    out_byte((uint8_t)(px >> 8));
}

static void decode(void) {
    int depth = (int)(s_cmd >> 27) & 3, is_signed = (int)(s_cmd >> 26) & 1, bit15 = (int)(s_cmd >> 25) & 1;
    s_out_flags = (s_cmd >> 25) & 0xF;
    Halfwords h = {s_in, s_in_n * 2, 0};
    int32_t blk[6][64];
    if (depth <= 1) {
        while (decode_block(&h, s_qt_y, blk[0])) {
            if (depth == 1) {
                for (int i = 0; i < 64; ++i) out_byte(sample_byte(blk[0][i], is_signed));
            } else {
                for (int i = 0; i < 64; i += 2) {
                    uint8_t a = sample_byte(blk[0][i], is_signed), b = sample_byte(blk[0][i + 1], is_signed);
                    out_byte((uint8_t)((a >> 4) | (b & 0xF0)));
                }
            }
        }
        return;
    }
    for (;;) {
        int ok = decode_block(&h, s_qt_c, blk[0]) && decode_block(&h, s_qt_c, blk[1]);
        for (int i = 2; ok && i < 6; ++i) ok = decode_block(&h, s_qt_y, blk[i]);
        if (!ok) return;
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 16; ++x) {
                int32_t cr = blk[0][x / 2 + (y / 2) * 8], cb = blk[1][x / 2 + (y / 2) * 8];
                int32_t yv = blk[2 + (x >= 8) + 2 * (y >= 8)][(x & 7) + (y & 7) * 8];
                int32_t r = (359 * cr) >> 8, g = (-88 * cb - 183 * cr) >> 8, b = (454 * cb) >> 8;
                out_pixel(sample_byte(yv + r, is_signed), sample_byte(yv + g, is_signed),
                          sample_byte(yv + b, is_signed), depth, bit15);
            }
    }
}

static void execute(void) {
    switch (s_cmd >> 29) {
        case 1: decode(); break;
        case 2: {
            const uint8_t* b = (const uint8_t*)s_in;
            memcpy(s_qt_y, b, 64);
            if (s_cmd & 1) memcpy(s_qt_c, b + 64, 64);
            break;
        }
        case 3:
            for (int i = 0; i < 64; ++i) s_scale[i] = (int16_t)(s_in[i / 2] >> ((i & 1) * 16));
            break;
        default: rt_log_once("MDEC command %u ignored", (unsigned)(s_cmd >> 29)); break;
    }
}

/* ---- registers ----------------------------------------------------------- */

static void data_in(uint32_t v) {
    if (s_remaining == 0) {
        s_cmd = v;
        uint32_t c = v >> 29;
        s_remaining = c == 2 ? (v & 1 ? 32u : 16u) : c == 3 ? 32u : (v & 0xFFFF);
        s_in_n = 0;
        if (c == 1) {
            /* A new decode replaces whatever the game left unread. */
            s_out_n = s_out_pos = 0;
            s_byte_acc = s_byte_n = 0;
        }
        if (s_remaining == 0) execute();
        return;
    }
    if (s_in_n == s_in_cap) {
        uint32_t cap = s_in_cap ? s_in_cap * 2 : 1024;
        uint32_t* p = (uint32_t*)realloc(s_in, cap * sizeof(*p));
        if (!p) return;
        s_in = p;
        s_in_cap = cap;
    }
    s_in[s_in_n++] = v;
    if (--s_remaining == 0) execute();
}

static uint32_t data_out(void) {
    if (s_out_pos < s_out_n) return s_out[s_out_pos++];
    return 0;
}

uint32_t mdec_read(uint32_t reg) {
    if (reg == 0x1F801820u) return data_out();
    uint32_t st = 0;
    if (s_out_pos >= s_out_n) st |= 1u << 31;
    if (s_remaining) st |= 1u << 29;
    if (s_enable_in) st |= 1u << 28;
    if (s_enable_out && s_out_pos < s_out_n) st |= 1u << 27;
    st |= s_out_flags << 23;
    st |= 4u << 16; /* current block: none */
    st |= s_remaining ? (s_remaining - 1) & 0xFFFF : 0;
    return st;
}

void mdec_write(uint32_t reg, uint32_t v) {
    if (reg == 0x1F801820u) {
        data_in(v);
        return;
    }
    if (v & 0x80000000u) mdec_reset();
    s_enable_in = (v >> 30) & 1;
    s_enable_out = (v >> 29) & 1;
}

void mdec_dma_write(uint32_t word) { data_in(word); }
uint32_t mdec_dma_read(void) { return data_out(); }
