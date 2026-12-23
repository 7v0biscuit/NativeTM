/* Runs the program made by make_module_program.cpp: it returns how many of
   its own checks failed. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "psx_runtime.h"

int main(int argc, char** argv) {
    static uint8_t exe[1 << 20];
    FILE* f = argc == 2 ? fopen(argv[1], "rb") : NULL;
    const size_t size = f ? fread(exe, 1, sizeof exe, f) : 0;
    if (f) fclose(f);
    CPUContext ctx;
    memset(&ctx, 0, sizeof ctx);
    mem_reset();
    if (!size || mem_load_exe(exe, size, &ctx) != 0) return 2;
    ctx.r[31] = 0xFFFFFFF0u;
    RecompFunc entry = recomp_lookup(recomp_entry_pc);
    if (!entry) return 2;
    entry(&ctx);
    printf("%u checks failed\n", ctx.r[2]);
    return ctx.r[2] != 0;
}
