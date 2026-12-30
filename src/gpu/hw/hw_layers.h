#ifndef NATIVETM_GPU_HW_LAYERS_H
#define NATIVETM_GPU_HW_LAYERS_H

/* Texture pack replacements a hardware renderer is holding: HW_LAYERS layers
   of a texture array, reused least recently drawn first. */

#include <stdint.h>

#include "texkey.h"

#define HW_LAYERS 32

typedef struct {
    TexKey key;
    uint32_t used; /* when it was last drawn, in hw_layer_for calls */
    int valid;
} HwLayer;

typedef struct {
    HwLayer slot[HW_LAYERS];
    uint32_t clock;
    uint8_t* pixels; /* TEXPACK_SIZE squared RGBA, made when first needed */
} HwLayers;

void hw_layers_free(HwLayers* l);

#endif
