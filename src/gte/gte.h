/* The GTE (geometry transformation engine, coprocessor 2): registers and
   commands, as the hardware computes them. Written from the public hardware
   documentation of the chip. */
#ifndef NATIVETM_GTE_H
#define NATIVETM_GTE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The 32 data and 32 control registers as stored (reads apply the quirks). */
typedef struct {
    uint32_t data[32];
    uint32_t ctrl[32];
    /* Unrounded SXY0-2 in 1/16 pixels, kept for the renderers (the game
       only ever sees the rounded registers). */
    int32_t precise_x16[3], precise_y16[3];
    uint8_t precise_valid[3];
    /* What each of them is of: the model point (its coordinates folded to one
       number, 0 for none) and how far from the eye it is. */
    uint32_t point[3];
    float depth[3];
} Gte;

uint32_t gte_read_data(const Gte* g, int reg);
void gte_write_data(Gte* g, int reg, uint32_t value);
uint32_t gte_read_ctrl(const Gte* g, int reg);
void gte_write_ctrl(Gte* g, int reg, uint32_t value);
/* Runs one GTE command (the whole COP2 instruction word). */
void gte_command(Gte* g, uint32_t instruction);
/* SXY0-2 (i = 0..2) before rounding, in 1/16 pixels. 0 when the GTE has none
   for that entry (written by the game, saturated, or divided by too little). */
int gte_precise_sxy(const Gte* g, int i, int32_t* x16, int32_t* y16);
/* Puts back what is known of SXY i, which was loaded from memory. */
void gte_restore_point(Gte* g, int i, int valid, int32_t x16, int32_t y16, uint32_t point, float depth);
/* The model point SXY i shows, its depth and where it really is, which may be
   further off the screen than SXY can say. 0 when it isn't of one. */
uint32_t gte_point(const Gte* g, int i, float* depth, int32_t* x16, int32_t* y16);

/* Narrows the perspective projection's screen x by 3/4 for a 16:9 picture
   (off by default). Applies to every GTE. */
void gte_set_widescreen(int on);
/* Split view: 0 off, 1 halves projected heights around OFY, 2 halves
   projected widths around OFX, so half the screen holds a whole view. */
void gte_set_split_squash(int mode);

#ifdef __cplusplus
}
#endif

#endif
