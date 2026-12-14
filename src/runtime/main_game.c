/* Launcher for a recompiled game:
     nativetm-<game> [options] <extracted-disc-folder | executable>
   Loads the original executable's data into guest memory and runs the
   recompiled entry function. Options:
     --headless          no window (the only mode until the window arrives)
     --frames N          stop after N frames
     --dump DIR          save every frame as DIR/frame_0001.bmp, ...
     --renderer NAME     software (vulkan and dx12 are not available yet) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "backend.h"
#include "frame.h"
#include "gpu.h"
#include "psx_runtime.h"

static long s_frame_limit;
static const char* s_dump_dir;
static long s_frame;
static uint8_t s_rgb[GPU_FRAME_MAX_BYTES];

/* Called on every VBlank: dump the frame, stop when the limit is reached. */
static void on_frame(void) {
    ++s_frame;
    if (s_dump_dir) {
        int w = 0, h = 0;
        char path[4200];
        snprintf(path, sizeof(path), "%s/frame_%04ld.bmp", s_dump_dir, s_frame);
        if (gpu_frame_rgb(s_rgb, &w, &h) != 0 || bmp_write(path, s_rgb, w, h) != 0)
            fprintf(stderr, "[nativetm] cannot write %s\n", path);
    }
    if (s_frame_limit > 0 && s_frame >= s_frame_limit) {
        printf("[nativetm] stopped after %ld frames\n", s_frame);
        fflush(stdout);
        exit(0);
    }
}

static int usage(const char* prog) {
    fprintf(stderr,
            "usage: %s [--headless] [--frames N] [--dump DIR] [--renderer software] "
            "<extracted-disc-folder | executable>\n",
            prog);
    return 2;
}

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
    const char* input = NULL;
    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        if (strcmp(a, "--headless") == 0) continue;
        if (strcmp(a, "--frames") == 0 && i + 1 < argc) {
            char* end = NULL;
            s_frame_limit = strtol(argv[++i], &end, 10);
            if (!end || *end || s_frame_limit <= 0) {
                fprintf(stderr, "[nativetm] --frames needs a positive number\n");
                return 2;
            }
        } else if (strcmp(a, "--dump") == 0 && i + 1 < argc) {
            s_dump_dir = argv[++i];
        } else if (strcmp(a, "--renderer") == 0 && i + 1 < argc) {
            const char* r = argv[++i];
            if (strcmp(r, "software") != 0) {
                fprintf(stderr, "[nativetm] renderer '%s' is not available yet (use software)\n", r);
                return 2;
            }
        } else if (a[0] == '-' && a[1] == '-') {
            return usage(argv[0]);
        } else if (!input) {
            input = a;
        } else {
            return usage(argv[0]);
        }
    }
    if (!input) return usage(argv[0]);
    if (s_dump_dir && make_dirs(s_dump_dir) != 0) {
        fprintf(stderr, "[nativetm] cannot create %s\n", s_dump_dir);
        return 1;
    }
    char exe_path[4096];
    if (!boot_path_from_folder(input, exe_path, sizeof(exe_path)))
        snprintf(exe_path, sizeof(exe_path), "%s", input);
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
    gpu_init(soft_renderer_create(gpu_vram()));
    rt_set_context(&ctx);
    rt_frame_hook = on_frame;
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
