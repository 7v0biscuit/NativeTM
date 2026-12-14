/* A 16-bit PCM WAV writer, used to save everything a game played. */
#ifndef NATIVETM_WAV_H
#define NATIVETM_WAV_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct WavFile WavFile;

/* Creates the file with a placeholder header; NULL if it can't be written. */
WavFile* wav_open(const char* path, int rate, int channels);
/* Appends `frames` interleaved frames. 0 on success. */
int wav_write(WavFile* w, const int16_t* samples, size_t frames);
/* Fills in the sizes and closes the file. 0 on success. */
int wav_close(WavFile* w);

#ifdef __cplusplus
}
#endif

#endif
