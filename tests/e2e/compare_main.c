/* Runs a test program with the reference interpreter and as recompiled code,
   and checks that both end in the same state and that the program's own
   checks passed (v0 == 0). Usage: e2e_<name> <program.exe> */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "interp.h"
#include "psx_runtime.h"

#define EXIT_PC 0xFFFFFFF0u

static uint8_t* read_all(const char* path, size_t* size) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t* data = (uint8_t*)malloc((size_t)n);
    if (data && fread(data, 1, (size_t)n, f) != (size_t)n) {
        free(data);
        data = NULL;
    }
    fclose(f);
    *size = (size_t)n;
    return data;
}

static int start(CPUContext* ctx, const uint8_t* exe, size_t size) {
    memset(ctx, 0, sizeof(*ctx));
    mem_reset();
    if (mem_load_exe(exe, size, ctx) != 0) return 1;
    ctx->r[31] = EXIT_PC;
    return 0;
}

int main(int argc, char** argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: %s <program.exe>\n", argv[0]);
        return 2;
    }
    size_t size = 0;
    uint8_t* exe = read_all(argv[1], &size);
    if (!exe) {
        fprintf(stderr, "cannot read %s\n", argv[1]);
        return 2;
    }

    CPUContext ref, rec;
    if (start(&ref, exe, size) != 0) return 2;
    if (interp_run(&ref, EXIT_PC, 10000000) != 0) {
        fprintf(stderr, "interpreter did not finish\n");
        return 1;
    }
    uint8_t* ref_ram = (uint8_t*)malloc(PSX_RAM_SIZE);
    memcpy(ref_ram, mem_ram(), PSX_RAM_SIZE);

    if (start(&rec, exe, size) != 0) return 2;
    RecompFunc entry = recomp_lookup(recomp_entry_pc);
    if (!entry) {
        fprintf(stderr, "no recompiled entry function\n");
        return 1;
    }
    entry(&rec);

    int bad = 0;
    for (int i = 1; i < 32; ++i) {
        if (ref.r[i] != rec.r[i]) {
            fprintf(stderr, "r%d: interpreter %08X, recompiled %08X\n", i, ref.r[i], rec.r[i]);
            ++bad;
        }
    }
    if (ref.hi != rec.hi || ref.lo != rec.lo) {
        fprintf(stderr, "hi/lo differ\n");
        ++bad;
    }
    if (memcmp(ref.gte_data, rec.gte_data, sizeof(ref.gte_data)) != 0 ||
        memcmp(ref.gte_ctrl, rec.gte_ctrl, sizeof(ref.gte_ctrl)) != 0 ||
        memcmp(ref.cop0, rec.cop0, sizeof(ref.cop0)) != 0) {
        fprintf(stderr, "coprocessor registers differ\n");
        ++bad;
    }
    for (uint32_t a = 0; a < PSX_RAM_SIZE; ++a) {
        if (ref_ram[a] != mem_ram()[a]) {
            fprintf(stderr, "RAM differs first at %08X: interpreter %02X, recompiled %02X\n", 0x80000000u + a,
                    ref_ram[a], mem_ram()[a]);
            ++bad;
            break;
        }
    }
    if (ref.r[2] != 0) {
        fprintf(stderr, "interpreter: %u self-check(s) failed\n", ref.r[2]);
        ++bad;
    }
    if (rec.r[2] != 0) {
        fprintf(stderr, "recompiled: %u self-check(s) failed\n", rec.r[2]);
        ++bad;
    }
    printf("%s: %s\n", argv[1], bad ? "MISMATCH" : "interpreter and recompiled code agree");
    free(ref_ram);
    free(exe);
    return bad ? 1 : 0;
}
