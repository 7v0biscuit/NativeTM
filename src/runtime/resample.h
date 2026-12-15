/* Band-limited resampling of stereo audio (windowed-sinc, polyphase). Used for
   XA audio, which the CD drive delivers at 37 800 or 18 900 Hz. */
#ifndef NATIVETM_RESAMPLE_H
#define NATIVETM_RESAMPLE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RESAMPLE_TAPS 16

typedef struct Resampler {
    uint32_t in_rate, out_rate;
    uint32_t frac;     /* output clock, in units of 1/out_rate input samples */
    int16_t hist[2][RESAMPLE_TAPS];
    const float* coefs; /* phases x taps, for this rate pair */
} Resampler;

/* Starts from silence. */
void resampler_init(Resampler* rs, uint32_t in_rate, uint32_t out_rate);
/* Changes the input rate mid-stream, keeping the recent samples. */
void resampler_set_rate(Resampler* rs, uint32_t in_rate);
/* Adds one input frame and writes the output frames it completes as L,R
   pairs to out (at most max). Returns how many it wrote. */
int resampler_push(Resampler* rs, int16_t l, int16_t r, int16_t* out, int max);

#ifdef __cplusplus
}
#endif

#endif
