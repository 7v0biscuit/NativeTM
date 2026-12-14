/* C interface to the disc reader, for the runtime. */
#ifndef NATIVETM_DISC_C_H
#define NATIVETM_DISC_C_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct PsxDisc PsxDisc;

/* Opens a .cue, raw .bin or .iso; on failure returns NULL and writes why. */
PsxDisc* psx_disc_open(const char* path, char* err, size_t err_cap);
void psx_disc_close(PsxDisc* disc);
/* Reads a 2352-byte sector (see DiscImage::read_raw); returns 1 on success. */
int psx_disc_read_raw(PsxDisc* disc, uint32_t lba, uint8_t out[2352]);
uint32_t psx_disc_sector_count(const PsxDisc* disc);
int psx_disc_track_count(const PsxDisc* disc);
/* For tracks 1..count: the LBA of INDEX 01, and whether it is CD audio. */
uint32_t psx_disc_track_start(const PsxDisc* disc, int track);
int psx_disc_track_audio(const PsxDisc* disc, int track);
/* Finds a file by its '/'-separated path (case-insensitive, no ";1"). */
int psx_disc_find_file(PsxDisc* disc, const char* path, uint32_t* lba, uint32_t* size);

#ifdef __cplusplus
}
#endif

#endif
