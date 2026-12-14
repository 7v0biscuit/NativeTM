/* Reference MIPS R3000A interpreter, used by tests to check recompiled code. */
#ifndef NATIVETM_REF_INTERP_H
#define NATIVETM_REF_INTERP_H

#include <stdint.h>

#include "psx_runtime.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Runs from ctx->pc until pc == exit_pc (returns 0) or max_steps instructions
   have run (returns -1). Uses the runtime's memory, helpers and BIOS. */
int interp_run(CPUContext* ctx, uint32_t exit_pc, uint64_t max_steps);

#ifdef __cplusplus
}
#endif

#endif
