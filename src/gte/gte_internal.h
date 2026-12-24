/* Shared by the GTE's source files. */
#ifndef NATIVETM_GTE_INTERNAL_H
#define NATIVETM_GTE_INTERNAL_H

#include "gte.h"

/* FLAG bits that set the summary bit 31: 30..23 and 18..13. */
#define GTE_FLAG_ERRORS 0x7F87E000u

/* Pushes an entry onto the precise SXY FIFO alongside SXY0-2. */
void gte_precise_push(Gte* g, int valid, int32_t x16, int32_t y16, uint32_t point, float depth);

#endif
