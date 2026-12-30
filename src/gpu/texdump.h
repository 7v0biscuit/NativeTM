#ifndef NATIVETM_GPU_TEXDUMP_H
#define NATIVETM_GPU_TEXDUMP_H

/* Saves each texture the game draws as a PNG named for texture packs
   (texkey.h), the first time it is drawn. */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Folder to write into, made if missing; NULL turns dumping off. */
void texdump_set_dir(const char* dir);
/* Whether dumping is on. */
int texdump_on(void);
/* The whole page as it is drawn: 256 x 256 RGBA, colour 0 transparent. */
void texdump_decode(uint16_t texpage, uint16_t clut, uint8_t rgba[256 * 256 * 4]);
/* A textured primitive was drawn with this page and palette. */
void texdump_draw(uint16_t texpage, uint16_t clut);
/* Files written, and messages printed, since the program started. */
int texdump_count(void);
int texdump_messages(void);

#ifdef __cplusplus
}
#endif

#endif
