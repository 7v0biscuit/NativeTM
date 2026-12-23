/* Turning rows of the hardware renderers' VRAM (10 bits a channel, red lowest,
   the mask bit on top) into 8-bit pixels. */
#ifndef NATIVETM_HW_PIXELS_H
#define NATIVETM_HW_PIXELS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* bgra: blue first, as windows want it; otherwise red first. The fourth byte
   is 255 where the mask bit is set, else 0. src and out may not overlap. */
void hw_pixels_from_10bit(uint8_t* out, const uint8_t* src, int count, int bgra);

#ifdef __cplusplus
}
#endif

#endif
