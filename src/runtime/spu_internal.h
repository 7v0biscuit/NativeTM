/* Sound chip internals exposed for the tests and the CD drive. */
#ifndef NATIVETM_SPU_INTERNAL_H
#define NATIVETM_SPU_INTERNAL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Decodes one 16-byte ADPCM block into 28 samples; hist holds the last two
   decoded samples (newest first) and is updated. */
void spu_adpcm_decode(const uint8_t block[16], int16_t hist[2], int16_t out[28]);

/* One envelope rule: change `step` every `cycles` samples. */
typedef struct {
    int cycles;
    int step;
} SpuEnvelopeStep;
SpuEnvelopeStep spu_envelope_step(int rate, int decrease, int exponential, int level);

uint16_t spu_ram_read16(uint32_t addr);

/* CD audio input: a CD audio sector (588 stereo frames at 44 100 Hz), or an
   XA-ADPCM sector (returns the number of 44 100 Hz frames it produced). */
void spu_cd_flush(void); /* forget sound not played yet: the drive stopped or moved */
void spu_cd_cdda(const uint8_t sector[2352]);
int spu_cd_xa(const uint8_t sector[2352]);
/* The CD controller's audio volume matrix (0x80 = full, LL/RR 0x80 and the
   cross terms 0 by default) and its mutes: `all` silences every CD audio
   source, `xa` only the streamed XA-ADPCM sectors. */
void spu_cd_set_volume(uint8_t ll, uint8_t lr, uint8_t rl, uint8_t rr);
void spu_cd_set_mute(int all, int xa);

#ifdef __cplusplus
}
#endif

#endif
