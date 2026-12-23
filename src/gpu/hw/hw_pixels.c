#include "hw_pixels.h"

#include <string.h>

/* Whole words at a time, so that the compiler can do several at once. */
#define TO8(c) (((c) * 255u + 511u) / 1023u)

static void convert(uint8_t* out, const uint8_t* src, int count, int low, int high) {
    for (int i = 0; i < count; ++i) {
        uint32_t p;
        memcpy(&p, src + (size_t)i * 4, 4);
        const uint32_t v = TO8(p & 1023u) << low | TO8((p >> 10) & 1023u) << 8 | TO8((p >> 20) & 1023u) << high |
                           (0u - (p >> 31)) << 24;
        memcpy(out + (size_t)i * 4, &v, 4);
    }
}

void hw_pixels_from_10bit(uint8_t* out, const uint8_t* src, int count, int bgra) {
    if (bgra) convert(out, src, count, 16, 0);
    else convert(out, src, count, 0, 16);
}
