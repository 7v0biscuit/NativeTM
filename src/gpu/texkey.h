#ifndef NATIVETM_GPU_TEXKEY_H
#define NATIVETM_GPU_TEXKEY_H

/* Names of textures for texture packs: a texture is a whole texture page as
   it is drawn, with the palette it is drawn with at 4 and 8 bits. The names
   are hashes of video memory, so they never change between versions. */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint64_t page;    /* hash of the page's video memory */
    uint64_t palette; /* hash of the palette's entries; 0 at 15 bits */
    int depth;        /* 0: 4-bit, 1: 8-bit, 2: 15-bit */
} TexKey;

/* 64-bit FNV-1a over each value's low byte, then its high byte. */
uint64_t texkey_hash(const uint16_t* values, size_t n);
/* Forgets every remembered hash (at a GPU reset). */
void texkey_reset(void);
/* A rectangle of video memory was written; it may run past the right or
   bottom edge, which wraps. */
void texkey_written(int x, int y, int w, int h);
/* The name of the page and palette a primitive draws with (GPU texpage and
   CLUT words). Returns 1. */
int texkey_of(uint16_t texpage, uint16_t clut, TexKey* out);
/* "<page>-<palette>.png", or "<page>.png" at 15 bits. */
void texkey_name(const TexKey* k, char out[40]);

#ifdef __cplusplus
}
#endif

#endif
