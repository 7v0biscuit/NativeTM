/* Test mod: replaces the test program's entry function with one that runs
   the original, so the program must still match the interpreter. */
#include "recomp.h"

void func_80010000(CPUContext* ctx) {
    original_func_80010000(ctx);
}
