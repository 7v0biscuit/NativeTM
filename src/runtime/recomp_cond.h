/* Conditions in a game's config ([result], [online]), shared by the
   recompiler and the runtime. */
#ifndef NATIVETM_RECOMP_COND_H
#define NATIVETM_RECOMP_COND_H

/* A condition's *_bytes field: the size (1, 2 or 4) in the low byte,
   RECOMP_COND_SIGNED when the value is read as signed, and the comparison
   (RECOMP_COND_EQ etc., 0 = equals) above RECOMP_COND_OP_SHIFT. */
enum {
    RECOMP_COND_SIGNED = 0x100,
    RECOMP_COND_OP_SHIFT = 12,
    RECOMP_COND_EQ = 0,
    RECOMP_COND_NE = 1,
    RECOMP_COND_LT = 2,
    RECOMP_COND_LE = 3,
    RECOMP_COND_GT = 4,
    RECOMP_COND_GE = 5
};
#endif
