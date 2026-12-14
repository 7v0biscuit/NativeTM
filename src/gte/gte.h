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
} Gte;

uint32_t gte_read_data(const Gte* g, int reg);
void gte_write_data(Gte* g, int reg, uint32_t value);
uint32_t gte_read_ctrl(const Gte* g, int reg);
void gte_write_ctrl(Gte* g, int reg, uint32_t value);
/* Runs one GTE command (the whole COP2 instruction word). */
void gte_command(Gte* g, uint32_t instruction);

#ifdef __cplusplus
}
#endif

#endif
