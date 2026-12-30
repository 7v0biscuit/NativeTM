/* Sound chip (SPU, 0x1F801C00-0x1F801FFF), from the public hardware
   documentation: 512 KB sound RAM, 24 ADPCM voices with ADSR envelopes,
   sweep volumes, pitch modulation and noise, the sound RAM interrupt, the
   reverb unit, the capture buffers and the CD audio input. One stereo sample
   is produced every 768 CPU cycles (44 100 Hz) as guest time passes.

   Interpolation uses a 4-point Gaussian-shaped kernel computed here; it is
   close to the console's but not its exact ROM table. XA audio is resampled
   to 44 100 Hz with a windowed-sinc filter (resample.c), so high notes stay
   clean instead of picking up the hiss linear interpolation adds. */
#include <math.h>
#include <string.h>

#include "psx_io.h"
#include "psx_runtime.h"
#include "resample.h"
#include "spu_internal.h"

#define IRQ_SPU 9
#define RAM_SIZE 0x80000u
#define CYCLES_PER_SAMPLE 768u
#define OUT_FRAMES 16384u /* ring of produced output */
#define CD_FRAMES 32768u  /* ring of CD audio waiting to be mixed */

typedef struct {
    int16_t level; /* current volume */
    int wait;
} Sweep;

typedef struct {
    uint16_t vol_l, vol_r, pitch, start, adsr1, adsr2, repeat;
    Sweep sl, sr;
    uint32_t addr;      /* current block address (bytes) */
    uint32_t counter;   /* pitch counter: sample index << 12 | fraction */
    int16_t buf[28 + 3]; /* three previous samples, then the current block */
    int16_t hist[2];
    uint8_t flags;      /* of the current block */
    int first_block;    /* still in the block it started with */
    int repeat_set;     /* the game set the loop address while it played */
    int phase;          /* 0 off, 1 attack, 2 decay, 3 sustain, 4 release */
    int32_t env;
    int env_wait;
    int own;            /* the own sound it starts, + 1; 0: none */
    int playing_own;    /* the one it is playing, + 1 */
    uint32_t own_at, own_frac;
    int16_t out;        /* last output, for the next voice's pitch modulation */
} Voice;

static uint8_t s_ram[RAM_SIZE];
static Voice s_v[24];
static uint16_t s_main_l, s_main_r, s_rev_out_l, s_rev_out_r;
static uint32_t s_pmon, s_non, s_eon, s_endx;
static uint16_t s_mbase, s_irq_addr, s_xfer_addr_reg, s_cnt, s_xfer_ctrl, s_cd_l, s_cd_r, s_ext_l, s_ext_r;
static uint32_t s_xfer_addr;
static uint16_t s_fifo[32];
static int s_fifo_n;
static int s_irq_flag;
static uint16_t s_rev[32];
static uint32_t s_rev_addr;
static int s_rev_phase;
static int32_t s_rev_l, s_rev_r;
/* The reverb runs at 22 050 Hz: its input is filtered down from the last 39
   samples and its output filtered back up the same way. */
#define REV_TAPS 39
static int16_t s_rev_in[2][REV_TAPS], s_rev_hist[2][REV_TAPS];
static int s_rev_pos;
static Sweep s_main_sl, s_main_sr;
static int32_t s_noise_level = 1, s_noise_timer;
static uint32_t s_capture;
static uint64_t s_next_sample;
static int16_t s_out[OUT_FRAMES * 2];
static uint32_t s_out_head, s_out_tail;
static int16_t s_cd[CD_FRAMES * 2];
static uint32_t s_cd_head, s_cd_tail;
/* Sound that starts after silence waits a few samples, so that sectors a
   moment early or late still join up. */
#define CD_LEAD 8
static int s_cd_lead = CD_LEAD;
static int16_t s_xa_hist[2][2];
static Resampler s_xa_rs;
static uint8_t s_cdv[4] = {0x80, 0, 0, 0x80}; /* LL, LR, RL, RR */
static int s_cd_mute, s_xa_mute, s_pushing_xa;
/* The player's volumes, in percent: disc audio (music and film scenes) and
   the chip's voices (everything else). Only what is heard changes. */
static int s_music = 100, s_effects = 100;

void rt_audio_mix(int music, int effects) {
    s_music = music < 0 ? 0 : music > 100 ? 100 : music;
    s_effects = effects < 0 ? 0 : effects > 100 ? 100 : effects;
}
static int16_t s_gauss[256][4];

/* ---- helpers ----------------------------------------------------------- */

static int16_t clamp16(int32_t v) { return (int16_t)(v < -32768 ? -32768 : v > 32767 ? 32767 : v); }

static void build_gauss(void) {
    if (s_gauss[0][1]) return;
    /* Weights for samples at -1.5 .. +1.5 around the fractional position,
       normalised to 0x7F80 (the console's table sums to about this). */
    for (int i = 0; i < 256; ++i) {
        double f = i / 256.0, w[4], sum = 0;
        for (int k = 0; k < 4; ++k) {
            double d = (k - 1.5) - (f - 0.5);
            w[k] = exp(-d * d / (2 * 0.55 * 0.55));
            sum += w[k];
        }
        int total = 0;
        for (int k = 0; k < 4; ++k) {
            s_gauss[i][k] = (int16_t)(w[k] / sum * 0x7F80 + 0.5);
            total += s_gauss[i][k];
        }
        s_gauss[i][1] = (int16_t)(s_gauss[i][1] + (0x7F80 - total));
    }
}

uint16_t spu_ram_read16(uint32_t addr) {
    addr &= RAM_SIZE - 2;
    return (uint16_t)(s_ram[addr] | s_ram[addr + 1] << 8);
}

static void ram_write16(uint32_t addr, uint16_t v) {
    addr &= RAM_SIZE - 2;
    s_ram[addr] = (uint8_t)v;
    s_ram[addr + 1] = (uint8_t)(v >> 8);
}

static void check_irq(uint32_t addr) {
    if (!(s_cnt & 0x40) || s_irq_flag) return;
    if ((addr & (RAM_SIZE - 8)) / 8 == s_irq_addr) {
        s_irq_flag = 1;
        irq_raise(IRQ_SPU);
    }
}

/* ---- ADPCM and envelopes ---------------------------------------------- */

static const int k_pos[5] = {0, 60, 115, 98, 122};
static const int k_neg[5] = {0, 0, -52, -55, -60};

void spu_adpcm_decode(const uint8_t block[16], int16_t hist[2], int16_t out[28]) {
    int shift = block[0] & 15, filter = (block[0] >> 4) & 7;
    if (shift > 12) shift = 9;
    if (filter > 4) filter = 4;
    for (int i = 0; i < 28; ++i) {
        int nib = (block[2 + i / 2] >> ((i & 1) * 4)) & 15;
        int32_t s = (int16_t)(nib << 12) >> shift;
        s += (hist[0] * k_pos[filter] + hist[1] * k_neg[filter] + 32) >> 6;
        out[i] = clamp16(s);
        hist[1] = hist[0];
        hist[0] = out[i];
    }
}

SpuEnvelopeStep spu_envelope_step(int rate, int decrease, int exponential, int level) {
    SpuEnvelopeStep r;
    int shift = rate >> 2, step = rate & 3;
    r.cycles = 1 << (shift > 11 ? shift - 11 : 0);
    r.step = decrease ? -8 + step : 7 - step;
    r.step *= 1 << (shift < 11 ? 11 - shift : 0);
    if (exponential && !decrease && level > 0x6000) r.cycles *= 4;
    if (exponential && decrease) r.step = r.step * level >> 15;
    return r;
}

static void env_tick(Voice* v) {
    int rate, dec, exp;
    switch (v->phase) {
        case 1: rate = (v->adsr1 >> 8) & 0x7F; dec = 0; exp = v->adsr1 >> 15; break;
        case 2: rate = ((v->adsr1 >> 4) & 15) << 2; dec = 1; exp = 1; break;
        case 3: rate = (v->adsr2 >> 6) & 0x7F; dec = (v->adsr2 >> 14) & 1; exp = v->adsr2 >> 15; break;
        case 4: rate = (v->adsr2 & 0x1F) << 2; dec = 1; exp = (v->adsr2 >> 5) & 1; break;
        default: return;
    }
    if (--v->env_wait > 0) return;
    SpuEnvelopeStep s = spu_envelope_step(rate, dec, exp, v->env);
    v->env_wait = s.cycles;
    v->env += s.step;
    if (v->env > 0x7FFF) v->env = 0x7FFF;
    if (v->env < 0) v->env = 0;
    if (v->phase == 1 && v->env >= 0x7FFF) v->phase = 2;
    else if (v->phase == 2 && v->env <= (int32_t)(((v->adsr1 & 15) + 1) * 0x800)) v->phase = 3;
    else if (v->phase == 4 && v->env == 0) v->phase = 0;
}

/* A volume register: fixed, or sweeping by the envelope rules. */
static int16_t volume(uint16_t reg, Sweep* s) {
    if (!(reg & 0x8000)) {
        s->level = (int16_t)(reg << 1);
        return s->level;
    }
    if (--s->wait > 0) return s->level;
    int dec = (reg >> 13) & 1, exp = (reg >> 14) & 1, rate = reg & 0x7F;
    int level = s->level < 0 ? -s->level : s->level;
    SpuEnvelopeStep st = spu_envelope_step(rate, dec, exp, level);
    s->wait = st.cycles;
    level += st.step;
    if (level > 0x7FFF) level = 0x7FFF;
    if (level < 0) level = 0;
    s->level = (int16_t)((reg & 0x1000) ? -level : level);
    return s->level;
}

/* ---- sounds from outside ---------------------------------------------- */

static struct {
    const int16_t* samples;
    uint32_t count, loop, pitch;
    int tagged;
    uint8_t tag[12];
} s_own[SPU_OWN_SOUNDS];
static int s_next_own; /* + 1 */
static int s_tags;

void spu_own_sound(int which, const int16_t* samples, uint32_t count, uint32_t loop, uint32_t pitch_16_16, const uint8_t tag[12]) {
    if (which < 0 || which >= SPU_OWN_SOUNDS || count < 4 || loop >= count) return;
    s_own[which].samples = samples;
    s_own[which].count = count;
    s_own[which].loop = loop;
    s_own[which].pitch = pitch_16_16;
    s_own[which].tagged = tag != NULL;
    if (tag) memcpy(s_own[which].tag, tag, 12);
    s_tags |= tag != NULL;
}

void spu_play_own(int which) { s_next_own = which >= 0 && which < SPU_OWN_SOUNDS && s_own[which].samples ? which + 1 : 0; }

void spu_forget_own(void) {
    memset(s_own, 0, sizeof(s_own));
    s_next_own = s_tags = 0;
    for (int i = 0; i < 24; ++i) s_v[i].own = s_v[i].playing_own = 0;
}

static int own_for(uint16_t start) {
    if (s_next_own || !s_tags) return s_next_own;
    const uint32_t at = ((uint32_t)start * 8 + 18) & (RAM_SIZE - 1);
    if (at > RAM_SIZE - 12) return 0;
    for (int k = 0; k < SPU_OWN_SOUNDS; ++k)
        if (s_own[k].tagged && memcmp(s_ram + at, s_own[k].tag, 12) == 0) return k + 1;
    return 0;
}

/* The next sample of an own sound; step is the voice's pitch. */
static int32_t own_sample(Voice* v, uint32_t step) {
    const int k = v->playing_own - 1;
    const int16_t* from = s_own[k].samples;
    const uint32_t count = s_own[k].count, round = count - s_own[k].loop;
    const int16_t* g = s_gauss[v->own_frac >> 4 & 0xFF];
    int32_t s = 0;
    for (uint32_t i = 0; i < 4; ++i) {
        const uint32_t at = v->own_at + i;
        s += from[at < count ? at : at - round] * g[i];
    }
    v->own_frac += (uint32_t)((uint64_t)step * s_own[k].pitch >> 16);
    v->own_at += v->own_frac >> 12;
    v->own_frac &= 0xFFF;
    while (v->own_at >= count) v->own_at -= round;
    return s >> 15;
}

/* ---- voices ----------------------------------------------------------- */

static void load_block(Voice* v) {
    check_irq(v->addr);
    check_irq(v->addr + 8);
    const uint8_t* b = s_ram + (v->addr & (RAM_SIZE - 16));
    v->flags = b[1];
    if ((v->flags & 4) && !v->repeat_set) v->repeat = (uint16_t)(v->addr / 8);
    memmove(v->buf, v->buf + 28, 3 * sizeof(int16_t));
    spu_adpcm_decode(b, v->hist, v->buf + 3);
}

static void key_on(int i) {
    Voice* v = &s_v[i];
    v->addr = (uint32_t)v->start * 8;
    v->counter = 0;
    memset(v->buf, 0, sizeof(v->buf));
    v->hist[0] = v->hist[1] = 0;
    v->phase = 1;
    v->env = 0;
    v->env_wait = 0;
    v->first_block = 1;
    v->repeat_set = 0;
    v->playing_own = v->own;
    v->own_at = v->own_frac = 0;
    s_endx &= ~(1u << i);
    load_block(v);
}

static void next_block(Voice* v, int i) {
    v->first_block = 0;
    if (v->flags & 1) {
        s_endx |= 1u << i;
        if (v->flags & 2) {
            v->addr = (uint32_t)v->repeat * 8;
        } else {
            v->phase = 0; /* end without repeat: the voice goes silent */
            v->env = 0;
            v->addr += 16;
        }
    } else {
        v->addr += 16;
    }
    v->addr &= RAM_SIZE - 1;
    load_block(v);
}

static void noise_tick(void) {
    int step = ((s_cnt >> 8) & 3) + 4, shift = (s_cnt >> 10) & 15;
    s_noise_timer -= step;
    int parity = ((s_noise_level >> 15) ^ (s_noise_level >> 12) ^ (s_noise_level >> 11) ^ (s_noise_level >> 10) ^ 1) & 1;
    if (s_noise_timer < 0) s_noise_level = (s_noise_level * 2 + parity) & 0xFFFF;
    if (s_noise_timer < 0) s_noise_timer += 0x20000 >> shift;
    if (s_noise_timer < 0) s_noise_timer += 0x20000 >> shift;
}

/* One voice's sample for this tick, before its own volume. */
static int16_t voice_sample(Voice* v, int i) {
    int idx = (int)(v->counter >> 12), frac = (int)((v->counter >> 4) & 0xFF);
    const int16_t* g = s_gauss[frac];
    int32_t s = (v->buf[idx] * g[0] + v->buf[idx + 1] * g[1] + v->buf[idx + 2] * g[2] + v->buf[idx + 3] * g[3]) >> 15;
    uint32_t step = v->pitch;
    if (i > 0 && (s_pmon & (1u << i))) step = (uint32_t)(((int32_t)step * (s_v[i - 1].out + 0x8000)) >> 15);
    if (step > 0x3FFF) step = 0x3FFF;
    if (v->playing_own) s = own_sample(v, step);
    if (s_non & (1u << i)) s = (int16_t)s_noise_level;
    s = s * v->env >> 15;
    v->counter += step;
    while ((v->counter >> 12) >= 28) {
        v->counter -= 28u << 12;
        next_block(v, i);
    }
    return (int16_t)s;
}

/* ---- reverb ----------------------------------------------------------- */

enum {
    dAPF1, dAPF2, vIIR, vCOMB1, vCOMB2, vCOMB3, vCOMB4, vWALL, vAPF1, vAPF2, mLSAME, mRSAME, mLCOMB1, mRCOMB1,
    mLCOMB2, mRCOMB2, dLSAME, dRSAME, mLDIFF, mRDIFF, mLCOMB3, mRCOMB3, mLCOMB4, mRCOMB4, dLDIFF, dRDIFF,
    mLAPF1, mRAPF1, mLAPF2, mRAPF2, vLIN, vRIN
};

static uint32_t rev_addr(uint32_t off) {
    uint32_t base = (uint32_t)s_mbase * 8, size = RAM_SIZE - base;
    if (!size) size = 8;
    uint32_t a = s_rev_addr + off - base;
    return base + (a % size);
}
static int16_t rr(uint32_t reg_off, int32_t extra) { /* read [reg*8 + extra*2] */
    return (int16_t)spu_ram_read16(rev_addr((uint32_t)(reg_off * 8 + (uint32_t)(extra * 2))));
}
static void rw(uint32_t reg_off, int32_t v) {
    uint32_t a = rev_addr(reg_off * 8);
    if (s_cnt & 0x80) ram_write16(a, (uint16_t)clamp16(v));
}
static int32_t mul(int32_t a, int16_t b) { return (int32_t)(((int64_t)a * b) >> 15); }

static void reverb(int32_t in_l, int32_t in_r) {
    const int16_t* r = (const int16_t*)s_rev;
    int32_t lin = mul(in_l, r[vLIN]), rin = mul(in_r, r[vRIN]);
    uint16_t* u = s_rev;
    rw(u[mLSAME], mul(lin + mul(rr(u[dLSAME], 0), r[vWALL]) - rr(u[mLSAME], -1), r[vIIR]) + rr(u[mLSAME], -1));
    rw(u[mRSAME], mul(rin + mul(rr(u[dRSAME], 0), r[vWALL]) - rr(u[mRSAME], -1), r[vIIR]) + rr(u[mRSAME], -1));
    rw(u[mLDIFF], mul(lin + mul(rr(u[dRDIFF], 0), r[vWALL]) - rr(u[mLDIFF], -1), r[vIIR]) + rr(u[mLDIFF], -1));
    rw(u[mRDIFF], mul(rin + mul(rr(u[dLDIFF], 0), r[vWALL]) - rr(u[mRDIFF], -1), r[vIIR]) + rr(u[mRDIFF], -1));
    int32_t l = mul(rr(u[mLCOMB1], 0), r[vCOMB1]) + mul(rr(u[mLCOMB2], 0), r[vCOMB2]) +
                mul(rr(u[mLCOMB3], 0), r[vCOMB3]) + mul(rr(u[mLCOMB4], 0), r[vCOMB4]);
    int32_t rt = mul(rr(u[mRCOMB1], 0), r[vCOMB1]) + mul(rr(u[mRCOMB2], 0), r[vCOMB2]) +
                 mul(rr(u[mRCOMB3], 0), r[vCOMB3]) + mul(rr(u[mRCOMB4], 0), r[vCOMB4]);
    l -= mul(rr((uint32_t)(u[mLAPF1] - u[dAPF1]), 0), r[vAPF1]);
    rw(u[mLAPF1], l);
    l = mul(l, r[vAPF1]) + rr((uint32_t)(u[mLAPF1] - u[dAPF1]), 0);
    rt -= mul(rr((uint32_t)(u[mRAPF1] - u[dAPF1]), 0), r[vAPF1]);
    rw(u[mRAPF1], rt);
    rt = mul(rt, r[vAPF1]) + rr((uint32_t)(u[mRAPF1] - u[dAPF1]), 0);
    l -= mul(rr((uint32_t)(u[mLAPF2] - u[dAPF2]), 0), r[vAPF2]);
    rw(u[mLAPF2], l);
    l = mul(l, r[vAPF2]) + rr((uint32_t)(u[mLAPF2] - u[dAPF2]), 0);
    rt -= mul(rr((uint32_t)(u[mRAPF2] - u[dAPF2]), 0), r[vAPF2]);
    rw(u[mRAPF2], rt);
    rt = mul(rt, r[vAPF2]) + rr((uint32_t)(u[mRAPF2] - u[dAPF2]), 0);
    s_rev_l = clamp16(l);
    s_rev_r = clamp16(rt);
    uint32_t next = (s_rev_addr + 2) & (RAM_SIZE - 2);
    s_rev_addr = next < (uint32_t)s_mbase * 8 ? (uint32_t)s_mbase * 8 : next;
}

/* The half-band filter between 44 100 and 22 050 Hz, over 39 samples ending
   at the newest: every other weight is zero apart from the middle one. */
static int32_t half_band(const int16_t ring[REV_TAPS]) {
    static const int16_t k[10] = {-1, 2, -10, 35, -103, 266, -616, 1332, -2960, 10246};
    int32_t sum = 0x4000 * ring[(s_rev_pos + 19) % REV_TAPS];
    for (int i = 0; i < 10; ++i)
        sum += k[i] * (ring[(s_rev_pos + i * 2) % REV_TAPS] + ring[(s_rev_pos + 38 - i * 2) % REV_TAPS]);
    return sum >> 15;
}

/* One output sample's step of the reverb: sound in, reverb out in s_rev_l/r
   (the unit itself runs on every other one). */
static void reverb_step(int16_t in_l, int16_t in_r, int32_t* out_l, int32_t* out_r) {
    s_rev_in[0][s_rev_pos] = in_l;
    s_rev_in[1][s_rev_pos] = in_r;
    s_rev_hist[0][s_rev_pos] = s_rev_hist[1][s_rev_pos] = 0;
    const int at = s_rev_pos;
    s_rev_pos = (s_rev_pos + 1) % REV_TAPS; /* the oldest sample is now first */
    if (s_rev_phase ^= 1) {
        reverb(clamp16(half_band(s_rev_in[0])), clamp16(half_band(s_rev_in[1])));
        s_rev_hist[0][at] = (int16_t)s_rev_l;
        s_rev_hist[1][at] = (int16_t)s_rev_r;
    }
    *out_l = clamp16(half_band(s_rev_hist[0]) * 2);
    *out_r = clamp16(half_band(s_rev_hist[1]) * 2);
}

/* ---- CD audio input ---------------------------------------------------- */

void spu_cd_set_volume(uint8_t ll, uint8_t lr, uint8_t rl, uint8_t rr) {
    s_cdv[0] = ll;
    s_cdv[1] = lr;
    s_cdv[2] = rl;
    s_cdv[3] = rr;
}

void spu_cd_set_mute(int all, int xa) {
    s_cd_mute = all;
    s_xa_mute = xa;
}

static void cd_push(int16_t in_l, int16_t in_r) {
    int16_t l = 0, r = 0;
    if (!s_cd_mute && !(s_pushing_xa && s_xa_mute)) {
        l = clamp16((in_l * s_cdv[0] + in_r * s_cdv[2]) >> 7);
        r = clamp16((in_l * s_cdv[1] + in_r * s_cdv[3]) >> 7);
    }
    uint32_t next = (s_cd_head + 1) % CD_FRAMES;
    if (next == s_cd_tail) return; /* full: drop (the game reads faster than real time) */
    s_cd[s_cd_head * 2] = l;
    s_cd[s_cd_head * 2 + 1] = r;
    s_cd_head = next;
}

void spu_cd_cdda(const uint8_t sector[2352]) {
    for (int i = 0; i < 588; ++i) {
        int16_t l, r;
        memcpy(&l, sector + i * 4, 2);
        memcpy(&r, sector + i * 4 + 2, 2);
        cd_push(l, r);
    }
}

void spu_cd_flush(void) {
    s_cd_head = s_cd_tail = 0;
    s_cd_lead = CD_LEAD;
    memset(s_xa_hist, 0, sizeof(s_xa_hist));
    resampler_init(&s_xa_rs, s_xa_rs.in_rate, 44100);
}

/* XA filters (4 of them) on one 28-sample unit. */
static void xa_unit(const uint8_t* portion, int unit, int bits8, int16_t hist[2], int16_t out[28]) {
    uint8_t head = portion[4 + unit];
    int shift = head & 15, filter = (head >> 4) & 3;
    if (shift > 12) shift = 9;
    for (int i = 0; i < 28; ++i) {
        int32_t s;
        if (bits8) s = (int16_t)(portion[16 + i * 4 + unit] << 8) >> shift;
        else s = (int16_t)(((portion[16 + i * 4 + unit / 2] >> ((unit & 1) * 4)) & 15) << 12) >> shift;
        s += (hist[0] * k_pos[filter] + hist[1] * k_neg[filter] + 32) >> 6;
        out[i] = clamp16(s);
        hist[1] = hist[0];
        hist[0] = out[i];
    }
}

static int spu_cd_xa_decode(const uint8_t sector[2352]);

int spu_cd_xa(const uint8_t sector[2352]) {
    s_pushing_xa = 1;
    int produced = spu_cd_xa_decode(sector);
    s_pushing_xa = 0;
    return produced;
}

static int spu_cd_xa_decode(const uint8_t sector[2352]) {
    uint8_t coding = sector[19];
    int stereo = coding & 1, half = (coding >> 2) & 1, bits8 = ((coding >> 4) & 3) == 1;
    uint32_t rate = half ? 18900 : 37800;
    int units = bits8 ? 4 : 8;
    int produced = 0;
    resampler_set_rate(&s_xa_rs, rate);
    for (int g = 0; g < 18; ++g) {
        const uint8_t* portion = sector + 24 + g * 128;
        for (int u = 0; u < units; u += stereo ? 2 : 1) {
            int16_t l[28], r[28];
            xa_unit(portion, u, bits8, s_xa_hist[0], l);
            if (stereo) xa_unit(portion, u + 1, bits8, s_xa_hist[1], r);
            else memcpy(r, l, sizeof(r));
            for (int i = 0; i < 28; ++i) {
                int16_t out[4 * 2];
                int n = resampler_push(&s_xa_rs, l[i], r[i], out, 4);
                for (int k = 0; k < n; ++k) cd_push(out[k * 2], out[k * 2 + 1]);
                produced += n;
            }
        }
    }
    return produced;
}

/* ---- one output sample ------------------------------------------------- */

static void out_push(int16_t l, int16_t r) {
    uint32_t next = (s_out_head + 1) % OUT_FRAMES;
    if (next == s_out_tail) s_out_tail = (s_out_tail + 1) % OUT_FRAMES; /* nobody listening: drop oldest */
    s_out[s_out_head * 2] = l;
    s_out[s_out_head * 2 + 1] = r;
    s_out_head = next;
}

static void sample(void) {
    int32_t l = 0, r = 0, rl = 0, rrv = 0;
    noise_tick();
    for (int i = 0; i < 24; ++i) {
        Voice* v = &s_v[i];
        int16_t vl = volume(v->vol_l, &v->sl), vr = volume(v->vol_r, &v->sr);
        if (!v->phase) {
            v->out = 0;
            if (i == 1) ram_write16(0x800 + s_capture * 2, 0);
            if (i == 3) ram_write16(0xC00 + s_capture * 2, 0);
            continue;
        }
        int16_t s = voice_sample(v, i);
        v->out = s;
        env_tick(v);
        int32_t ol = (s * vl) >> 15, orr = (s * vr) >> 15;
        l += ol;
        r += orr;
        if (s_eon & (1u << i)) {
            rl += ol;
            rrv += orr;
        }
        if (i == 1) ram_write16(0x800 + s_capture * 2, (uint16_t)s);
        if (i == 3) ram_write16(0xC00 + s_capture * 2, (uint16_t)s);
    }
    if (!(s_cnt & 0x4000)) l = r = 0; /* muted: the voices, not the CD audio */
    if (s_effects != 100) {
        l = l * s_effects / 100;
        r = r * s_effects / 100;
        rl = rl * s_effects / 100;
        rrv = rrv * s_effects / 100;
    }
    int16_t cdl = 0, cdr = 0;
    if (s_cd_tail == s_cd_head) {
        s_cd_lead = CD_LEAD;
    } else if (s_cd_lead > 0) {
        --s_cd_lead;
    } else {
        cdl = s_cd[s_cd_tail * 2];
        cdr = s_cd[s_cd_tail * 2 + 1];
        s_cd_tail = (s_cd_tail + 1) % CD_FRAMES;
    }
    ram_write16(0x000 + s_capture * 2, (uint16_t)cdl);
    ram_write16(0x400 + s_capture * 2, (uint16_t)cdr);
    for (uint32_t a = 0; a < 0x1000; a += 0x400) check_irq(a + s_capture * 2);
    s_capture = (s_capture + 1) & 0x1FF;
    if (s_cnt & 1) {
        int32_t cl = (cdl * (int16_t)s_cd_l) >> 15, cr = (cdr * (int16_t)s_cd_r) >> 15;
        if (s_music != 100) {
            /* after the capture buffers, which the game can read back */
            cl = cl * s_music / 100;
            cr = cr * s_music / 100;
        }
        l += cl;
        r += cr;
        if (s_cnt & 4) {
            rl += cl;
            rrv += cr;
        }
    }
    int32_t wet_l, wet_r;
    reverb_step(clamp16(rl), clamp16(rrv), &wet_l, &wet_r);
    l = (clamp16(l) * volume(s_main_l, &s_main_sl)) >> 15;
    r = (clamp16(r) * volume(s_main_r, &s_main_sr)) >> 15;
    l += (wet_l * (int16_t)s_rev_out_l) >> 15;
    r += (wet_r * (int16_t)s_rev_out_r) >> 15;
    out_push(clamp16(l), clamp16(r));
}

void spu_update(void) {
    uint64_t now = rt_cycles();
    while (s_next_sample <= now) {
        sample();
        s_next_sample += CYCLES_PER_SAMPLE;
    }
}

size_t rt_audio_read(int16_t* out, size_t frames) {
    size_t n = 0;
    while (n < frames && s_out_tail != s_out_head) {
        out[n * 2] = s_out[s_out_tail * 2];
        out[n * 2 + 1] = s_out[s_out_tail * 2 + 1];
        s_out_tail = (s_out_tail + 1) % OUT_FRAMES;
        ++n;
    }
    return n;
}

/* ---- registers ---------------------------------------------------------- */

void spu_reset(void) {
    build_gauss();
    memset(s_ram, 0, sizeof(s_ram));
    memset(s_v, 0, sizeof(s_v));
    s_main_l = s_main_r = s_rev_out_l = s_rev_out_r = 0;
    s_pmon = s_non = s_eon = s_endx = 0;
    s_mbase = s_irq_addr = s_xfer_addr_reg = s_cnt = s_cd_l = s_cd_r = s_ext_l = s_ext_r = 0;
    s_xfer_ctrl = 4;
    s_xfer_addr = 0;
    s_fifo_n = 0;
    s_irq_flag = 0;
    memset(s_rev, 0, sizeof(s_rev));
    s_rev_addr = 0;
    s_rev_phase = 0;
    s_rev_l = s_rev_r = 0;
    memset(s_rev_in, 0, sizeof(s_rev_in));
    memset(s_rev_hist, 0, sizeof(s_rev_hist));
    s_rev_pos = 0;
    memset(&s_main_sl, 0, sizeof(s_main_sl));
    memset(&s_main_sr, 0, sizeof(s_main_sr));
    s_noise_level = 1;
    s_noise_timer = 0;
    s_capture = 0;
    s_next_sample = rt_cycles() + CYCLES_PER_SAMPLE;
    s_out_head = s_out_tail = 0;
    s_cd_head = s_cd_tail = 0;
    s_cd_lead = CD_LEAD;
    spu_cd_set_volume(0x80, 0, 0, 0x80);
    spu_cd_set_mute(0, 0);
    memset(s_xa_hist, 0, sizeof(s_xa_hist));
    resampler_init(&s_xa_rs, 37800, 44100);
}

static void xfer_write(uint16_t v) {
    check_irq(s_xfer_addr);
    ram_write16(s_xfer_addr, v);
    s_xfer_addr = (s_xfer_addr + 2) & (RAM_SIZE - 1);
}

static void flush_fifo(void) {
    for (int i = 0; i < s_fifo_n; ++i) xfer_write(s_fifo[i]);
    s_fifo_n = 0;
}

static uint16_t status(void) {
    uint16_t st = (uint16_t)(s_cnt & 0x3F);
    if (s_irq_flag) st |= 0x40;
    if ((s_cnt & 0x30) == 0x20) st |= 0x100 | 0x80;
    if ((s_cnt & 0x30) == 0x30) st |= 0x200 | 0x80;
    st |= (uint16_t)((s_capture & 0x100) ? 0x800 : 0);
    return st;
}

uint16_t spu_read16(uint32_t off) {
    off &= 0x3FE;
    if (off < 0x180) {
        const Voice* v = &s_v[off >> 4];
        switch (off & 15) {
            case 0x0: return v->vol_l;
            case 0x2: return v->vol_r;
            case 0x4: return v->pitch;
            case 0x6: return v->start;
            case 0x8: return v->adsr1;
            case 0xA: return v->adsr2;
            case 0xC: return (uint16_t)v->env;
            default: return v->repeat;
        }
    }
    if (off >= 0x1C0 && off < 0x200) return s_rev[(off - 0x1C0) / 2];
    if (off >= 0x200 && off < 0x260) {
        const Voice* v = &s_v[(off - 0x200) / 4];
        return (uint16_t)((off & 2) ? v->sr.level : v->sl.level);
    }
    switch (off) {
        case 0x180: return s_main_l;
        case 0x182: return s_main_r;
        case 0x184: return s_rev_out_l;
        case 0x186: return s_rev_out_r;
        case 0x190: return (uint16_t)s_pmon;
        case 0x192: return (uint16_t)(s_pmon >> 16);
        case 0x194: return (uint16_t)s_non;
        case 0x196: return (uint16_t)(s_non >> 16);
        case 0x198: return (uint16_t)s_eon;
        case 0x19A: return (uint16_t)(s_eon >> 16);
        case 0x19C: return (uint16_t)s_endx;
        case 0x19E: return (uint16_t)(s_endx >> 16);
        case 0x1A2: return s_mbase;
        case 0x1A4: return s_irq_addr;
        case 0x1A6: return s_xfer_addr_reg;
        case 0x1AA: return s_cnt;
        case 0x1AC: return s_xfer_ctrl;
        case 0x1AE: return status();
        case 0x1B0: return s_cd_l;
        case 0x1B2: return s_cd_r;
        case 0x1B4: return s_ext_l;
        case 0x1B6: return s_ext_r;
        default: return 0;
    }
}

void spu_write16(uint32_t off, uint16_t v) {
    off &= 0x3FE;
    if (off < 0x180) {
        Voice* vo = &s_v[off >> 4];
        switch (off & 15) {
            case 0x0: vo->vol_l = v; break;
            case 0x2: vo->vol_r = v; break;
            case 0x4: vo->pitch = v; break;
            case 0x6:
                vo->start = v;
                vo->own = own_for(v);
                break;
            case 0x8: vo->adsr1 = v; break;
            case 0xA: vo->adsr2 = v; break;
            case 0xC: vo->env = (int16_t)v; break;
            default:
                vo->repeat = v;
                if (vo->phase && !vo->first_block) vo->repeat_set = 1;
                break;
        }
        return;
    }
    if (off >= 0x1C0 && off < 0x200) {
        s_rev[(off - 0x1C0) / 2] = v;
        return;
    }
    switch (off) {
        case 0x180: s_main_l = v; break;
        case 0x182: s_main_r = v; break;
        case 0x184: s_rev_out_l = v; break;
        case 0x186: s_rev_out_r = v; break;
        case 0x188:
        case 0x18A:
            for (int i = 0; i < 16; ++i) {
                int k = i + (off == 0x18A ? 16 : 0);
                if ((v & (1u << i)) && k < 24) key_on(k);
            }
            break;
        case 0x18C:
        case 0x18E:
            for (int i = 0; i < 16; ++i) {
                int k = i + (off == 0x18E ? 16 : 0);
                if ((v & (1u << i)) && k < 24 && s_v[k].phase) {
                    s_v[k].phase = 4;
                    s_v[k].env_wait = 0;
                }
            }
            break;
        case 0x190: s_pmon = (s_pmon & 0xFFFF0000u) | v; break;
        case 0x192: s_pmon = (s_pmon & 0xFFFFu) | ((uint32_t)v << 16); break;
        case 0x194: s_non = (s_non & 0xFFFF0000u) | v; break;
        case 0x196: s_non = (s_non & 0xFFFFu) | ((uint32_t)v << 16); break;
        case 0x198: s_eon = (s_eon & 0xFFFF0000u) | v; break;
        case 0x19A: s_eon = (s_eon & 0xFFFFu) | ((uint32_t)v << 16); break;
        case 0x1A2:
            s_mbase = v;
            s_rev_addr = (uint32_t)v * 8;
            break;
        case 0x1A4: s_irq_addr = v; break;
        case 0x1A6:
            s_xfer_addr_reg = v;
            s_xfer_addr = (uint32_t)v * 8;
            break;
        case 0x1A8:
            if (s_fifo_n < 32) s_fifo[s_fifo_n++] = v;
            if ((s_cnt & 0x30) == 0x10) flush_fifo();
            break;
        case 0x1AA:
            s_cnt = v;
            if (!(v & 0x40)) s_irq_flag = 0;
            if ((v & 0x30) == 0x10) flush_fifo();
            if (!(v & 0x8000)) /* off: every voice stops */
                for (int i = 0; i < 24; ++i) s_v[i].phase = 0, s_v[i].env = 0;
            break;
        case 0x1AC: s_xfer_ctrl = v; break;
        case 0x1B0: s_cd_l = v; break;
        case 0x1B2: s_cd_r = v; break;
        case 0x1B4: s_ext_l = v; break;
        case 0x1B6: s_ext_r = v; break;
        default: break;
    }
}

void spu_dma_write(uint32_t word) {
    xfer_write((uint16_t)word);
    xfer_write((uint16_t)(word >> 16));
}

uint32_t spu_dma_read(void) {
    uint32_t lo = spu_ram_read16(s_xfer_addr);
    s_xfer_addr = (s_xfer_addr + 2) & (RAM_SIZE - 1);
    uint32_t hi = spu_ram_read16(s_xfer_addr);
    s_xfer_addr = (s_xfer_addr + 2) & (RAM_SIZE - 1);
    return lo | hi << 16;
}
