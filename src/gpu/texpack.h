#ifndef NATIVETM_GPU_TEXPACK_H
#define NATIVETM_GPU_TEXPACK_H

/* A texture pack: a folder of PNGs named for the textures they replace
   (texkey.h). Images are read when they are first needed. */

#include <stdint.h>

#include "texkey.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TEXPACK_SIZE 1024 /* a loaded replacement is TEXPACK_SIZE square */

/* Lists the folder's textures; returns how many (files not named like a
   texture are left out), or -1 if it can't be read. */
int texpack_open(const char* dir);
void texpack_close(void);
/* Whether the pack has a usable image for this texture. */
int texpack_has(const TexKey* k);
/* Whether a pack with any textures is open. */
int texpack_active(void);
/* Reads the texture's image into TEXPACK_SIZE x TEXPACK_SIZE RGBA. Returns 0,
   or -1 after printing why (and texpack_has is then 0 for it). */
int texpack_load(const TexKey* k, uint8_t* rgba);
/* Messages printed since the program started. */
int texpack_messages(void);

#ifdef __cplusplus
}
#endif

#endif
