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

/* Sounds from outside the chip's memory. The next voices that get a start
   address play own sound `which` instead (-1: what is there), with the pitch,
   volume and envelope the game gives them. One with a tag plays instead of any
   sound that has those 12 bytes in its second block. The samples must stay. */
#define SPU_OWN_SOUNDS 18
void spu_own_sound(int which, const int16_t* samples, uint32_t count, uint32_t loop, uint32_t pitch_16_16, const uint8_t tag[12]);
void spu_play_own(int which);
void spu_forget_own(void);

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
