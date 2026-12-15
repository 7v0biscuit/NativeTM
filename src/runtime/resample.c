#include "resample.h"

#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define PHASES 512
#define HALF (RESAMPLE_TAPS / 2)

/* One coefficient table per input rate the CD drive uses (to 44 100 Hz). */
typedef struct {
    uint32_t in_rate, out_rate;
    float coefs[PHASES + 1][RESAMPLE_TAPS];
} Table;
static Table s_tables[4];
static int s_table_count;

static double sinc(double x) { return fabs(x) < 1e-9 ? 1.0 : sin(M_PI * x) / (M_PI * x); }

/* Blackman-Harris window over [-1, 1]. */
static double window(double x) {
    if (x <= -1.0 || x >= 1.0) return 0.0;
    double t = (x + 1.0) * 0.5;
    return 0.35875 - 0.48829 * cos(2 * M_PI * t) + 0.14128 * cos(4 * M_PI * t) - 0.01168 * cos(6 * M_PI * t);
}

static const float* table_for(uint32_t in_rate, uint32_t out_rate) {
    for (int i = 0; i < s_table_count; ++i)
        if (s_tables[i].in_rate == in_rate && s_tables[i].out_rate == out_rate) return &s_tables[i].coefs[0][0];
    Table* t = &s_tables[s_table_count < 4 ? s_table_count++ : 3];
    t->in_rate = in_rate;
    t->out_rate = out_rate;
    /* Cut off a little below the lower of the two Nyquist frequencies, in
       units of the input rate's Nyquist. */
    double fc = 0.92 * (out_rate < in_rate ? (double)out_rate / in_rate : 1.0);
    for (int p = 0; p <= PHASES; ++p) {
        double frac = (double)p / PHASES, sum = 0;
        double c[RESAMPLE_TAPS];
        for (int k = 0; k < RESAMPLE_TAPS; ++k) {
            /* Tap k is the k-th oldest sample; the output point sits frac
               past tap HALF-1. */
            double d = (double)(k - (HALF - 1)) - frac;
            c[k] = fc * sinc(fc * d) * window(d / (HALF + 0.5));
            sum += c[k];
        }
        for (int k = 0; k < RESAMPLE_TAPS; ++k) t->coefs[p][k] = (float)(c[k] / sum);
    }
    return &t->coefs[0][0];
}

void resampler_init(Resampler* rs, uint32_t in_rate, uint32_t out_rate) {
    memset(rs, 0, sizeof *rs);
    rs->in_rate = in_rate;
    rs->out_rate = out_rate;
    rs->coefs = table_for(in_rate, out_rate);
}

void resampler_set_rate(Resampler* rs, uint32_t in_rate) {
    if (in_rate == rs->in_rate) return;
    /* Keep the output clock at the same point within the current sample. */
    rs->frac = (uint32_t)((uint64_t)rs->frac * in_rate / rs->in_rate);
    rs->in_rate = in_rate;
    rs->coefs = table_for(in_rate, rs->out_rate);
}

static int16_t clamp16(float v) {
    if (v > 32767.0f) return 32767;
    if (v < -32768.0f) return -32768;
    return (int16_t)lrintf(v);
}

int resampler_push(Resampler* rs, int16_t l, int16_t r, int16_t* out, int max) {
    memmove(&rs->hist[0][0], &rs->hist[0][1], (RESAMPLE_TAPS - 1) * sizeof(int16_t));
    memmove(&rs->hist[1][0], &rs->hist[1][1], (RESAMPLE_TAPS - 1) * sizeof(int16_t));
    rs->hist[0][RESAMPLE_TAPS - 1] = l;
    rs->hist[1][RESAMPLE_TAPS - 1] = r;
    int n = 0;
    /* Output points fall at HALF-1 + frac samples into the history, frac
       stepping by in_rate/out_rate; frac is kept in units of 1/out_rate. */
    while (rs->frac < rs->out_rate) {
        uint64_t pos = (uint64_t)rs->frac * PHASES;
        uint32_t p = (uint32_t)(pos / rs->out_rate);
        float t = (float)(pos % rs->out_rate) / (float)rs->out_rate;
        const float* a = rs->coefs + p * RESAMPLE_TAPS;
        const float* b = a + RESAMPLE_TAPS;
        float sl = 0, sr = 0;
        for (int k = 0; k < RESAMPLE_TAPS; ++k) {
            float c = a[k] + (b[k] - a[k]) * t;
            /* Tap k pairs with the k-th oldest sample in the history. */
            sl += c * rs->hist[0][k];
            sr += c * rs->hist[1][k];
        }
        if (n < max) {
            out[n * 2] = clamp16(sl);
            out[n * 2 + 1] = clamp16(sr);
            ++n;
        }
        rs->frac += rs->in_rate;
    }
    rs->frac -= rs->out_rate;
    return n;
}
