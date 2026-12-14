/* Launcher for a recompiled game: nativetm-<game> <extracted-disc-folder | executable>
   Loads the original executable's data into guest memory and runs the
   recompiled entry function. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "psx_runtime.h"

static uint8_t* read_all(const char* path, size_t* size) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t* data = n > 0 ? (uint8_t*)malloc((size_t)n + 1) : NULL;
    if (data && fread(data, 1, (size_t)n, f) != (size_t)n) {
        free(data);
        data = NULL;
    }
    if (data) data[n] = 0;
    fclose(f);
    *size = (size_t)n;
    return data;
}

/* If dir holds a SYSTEM.CNF, writes the boot executable's path to out. */
static int boot_path_from_folder(const char* dir, char* out, size_t cap) {
    char cnf_path[4096];
    snprintf(cnf_path, sizeof(cnf_path), "%s/SYSTEM.CNF", dir);
    size_t size = 0;
    char* cnf = (char*)read_all(cnf_path, &size);
    if (!cnf) return 0;
    const char* boot = strstr(cnf, "BOOT");
    const char* name = NULL;
    if (boot) {
        const char* colon = strchr(boot, ':');
        const char* eq = strchr(boot, '=');
        name = colon ? colon + 1 : (eq ? eq + 1 : NULL);
    }
    if (!name) {
        free(cnf);
        return 0;
    }
    while (*name == ' ' || *name == '\\' || *name == '/') ++name;
    size_t len = strcspn(name, ";\r\n ");
    int n = snprintf(out, cap, "%s/%.*s", dir, (int)len, name);
    for (char* p = out + strlen(dir); *p; ++p)
        if (*p == '\\') *p = '/';
    free(cnf);
    return n > 0 && (size_t)n < cap;
}

int main(int argc, char** argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: %s <extracted-disc-folder | executable>\n", argv[0]);
        return 2;
    }
    char exe_path[4096];
    if (!boot_path_from_folder(argv[1], exe_path, sizeof(exe_path)))
        snprintf(exe_path, sizeof(exe_path), "%s", argv[1]);
    printf("[nativetm] loading %s\n", exe_path);

    size_t size = 0;
    uint8_t* exe = read_all(exe_path, &size);
    if (!exe) {
        fprintf(stderr, "[nativetm] cannot read %s\n", exe_path);
        return 1;
    }
    CPUContext ctx;
    memset(&ctx, 0, sizeof(ctx));
    mem_reset();
    if (mem_load_exe(exe, size, &ctx) != 0) {
        fprintf(stderr, "[nativetm] %s is not a PS-X EXE\n", exe_path);
        return 1;
    }
    free(exe);
    if (ctx.pc != recomp_entry_pc) {
        fprintf(stderr,
                "[nativetm] %s starts at %08X but the code was recompiled from an executable starting at %08X.\n"
                "           Recompile from this file.\n",
                exe_path, ctx.pc, recomp_entry_pc);
        return 1;
    }
    RecompFunc entry = recomp_lookup(recomp_entry_pc);
    if (!entry) {
        fprintf(stderr, "[nativetm] no recompiled entry function\n");
        return 1;
    }
    entry(&ctx);
    printf("[nativetm] game code returned (v0 = %08X)\n", ctx.r[2]);
    return 0;
}
