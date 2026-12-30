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
/* The LBA where a track's gap (INDEX 00 or PREGAP) begins: the silence
   before its music. Equal to its start when it has none; 0 for no track. */
uint32_t psx_disc_track_gap(const PsxDisc* disc, int track);
/* File mods: replaces the disc's files with those in dir, which mirrors the
   disc's folders. log (may be NULL) gets a line for each file replaced or
   skipped. Returns how many were replaced; a missing dir is no mods. */
int psx_disc_replace_files(PsxDisc* disc, const char* dir, void (*log)(const char* line));
/* Puts a file on the disc past its end, where the directory doesn't say.
   Returns 0 if it can't be read or there is no room left. */
int psx_disc_add_file(PsxDisc* disc, const char* path, uint32_t* lba, uint32_t* size);
/* Some games never read the directory: their program has a table of each
   file's position (BCD minute, second, frame, 0) and size. Updates the entries
   of replaced files in a program image; returns how many. */
int psx_disc_fix_file_table(PsxDisc* disc, uint8_t* program, size_t size);
/* Reads n bytes at offset into a file, or (write) changes them: only what is
   read from here on, never the image itself. Returns 0 if the file is not
   there or ends before that. */
int psx_disc_file_bytes(PsxDisc* disc, const char* path, uint32_t offset, uint8_t* bytes, uint32_t n, int write);
/* Finds a file by its '/'-separated path (case-insensitive, no ";1"). */
int psx_disc_find_file(PsxDisc* disc, const char* path, uint32_t* lba, uint32_t* size);

#ifdef __cplusplus
}
#endif

#endif
