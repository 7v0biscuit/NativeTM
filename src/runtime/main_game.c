/* Launcher for a recompiled game:
     nativetm-<game> [options] <extracted-disc-folder | executable>
   Loads the original executable's data into guest memory and runs the
   recompiled entry function. Options:
     --headless          no window (the only mode until the window arrives)
     --frames N          stop after N frames
     --dump DIR          save every frame as DIR/frame_0001.bmp, ...
     --renderer NAME     dx12, vulkan or software; without it, the first that
                         works of Direct3D 12 (Windows), Vulkan, software
     --scale N           internal resolution, 1-8 times the console's (default 4)
     --true-colour on|off  keep 8-bit colour instead of the console's 5 bits
                         (default: on above 1x)
     --precise-vertices on|off  draw 3D vertices at the GTE's unrounded
                         positions instead of whole pixels, which stops
                         polygons wobbling (default: on for Direct3D 12 and
                         Vulkan above 1x; not available in software) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "backend.h"
#include "frame.h"
#include "gpu.h"
#include "psx_runtime.h"
#ifdef NATIVETM_HAVE_VULKAN
#include "vk_renderer.h"
#endif
#ifdef NATIVETM_HAVE_D3D12
#include "dx_renderer.h"
#endif

static long s_frame_limit;
static const char* s_dump_dir;
static long s_frame;
static uint8_t s_rgb[GPU_FRAME_MAX_BYTES];

/* Called on every VBlank: dump the frame, stop when the limit is reached. */
static void on_frame(void) {
    ++s_frame;
    if (s_dump_dir) {
        /* Hardware renderers keep VRAM on the card: bring the shown area back
           to the 1x copy first. */
        GpuDisplay d = gpu_display();
        gpu_sync_vram(d.x, d.y, d.depth24 ? (d.width * 3 + 1) / 2 : d.width, d.height);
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
            "usage: %s [--headless] [--frames N] [--dump DIR] [--renderer dx12|vulkan|software] [--scale 1-8]\n"
            "       [--true-colour on|off] [--precise-vertices on|off] <extracted-disc-folder | executable>\n",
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

/* Creates the chosen renderer, or prints why it cannot and returns NULL. */
static int s_hardware; /* the renderer made last draws on the graphics card */

static GpuBackend* make_renderer(const char* name, int scale, int true_colour) {
    s_hardware = 0;
    if (strcmp(name, "software") == 0) return soft_renderer_create(gpu_vram());
#ifdef NATIVETM_HAVE_D3D12
    if (strcmp(name, "dx12") == 0) {
        GpuBackend* b = dx_renderer_create(gpu_vram(), scale, true_colour);
        if (!b) {
            printf("[nativetm] Direct3D 12 is not available on this machine (try --renderer vulkan or software)\n");
            return NULL;
        }
        printf("[nativetm] Direct3D 12 renderer on %s at %dx\n", dx_renderer_device_name(b), scale);
        s_hardware = 1;
        return b;
    }
#endif
#ifdef NATIVETM_HAVE_VULKAN
    if (strcmp(name, "vulkan") == 0) {
        GpuBackend* b = vk_renderer_create(gpu_vram(), scale, true_colour);
        if (!b) {
            printf("[nativetm] Vulkan is not available on this machine (try --renderer software)\n");
            return NULL;
        }
        printf("[nativetm] Vulkan renderer on %s at %dx\n", vk_renderer_device_name(b), scale);
        s_hardware = 1;
        return b;
    }
#endif
    (void)scale;
    (void)true_colour;
    printf("[nativetm] renderer '%s' is not available in this build\n", name);
    return NULL;
}

int main(int argc, char** argv) {
    const char* input = NULL;
    /* Tried in this order when --renderer is not given. */
    static const char* const defaults[] = {
#ifdef NATIVETM_HAVE_D3D12
        "dx12",
#endif
#ifdef NATIVETM_HAVE_VULKAN
        "vulkan",
#endif
        "software"};
    const char* renderer = defaults[0];
    int scale = 4, true_colour = -1, renderer_chosen = 0, precise = -1;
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
            renderer = argv[++i];
            renderer_chosen = 1;
            if (strcmp(renderer, "software") != 0 && strcmp(renderer, "vulkan") != 0 &&
                strcmp(renderer, "dx12") != 0) {
                fprintf(stderr, "[nativetm] unknown renderer '%s' (use dx12, vulkan or software)\n", renderer);
                return 2;
            }
        } else if (strcmp(a, "--scale") == 0 && i + 1 < argc) {
            char* end = NULL;
            long v = strtol(argv[++i], &end, 10);
            if (!end || *end || v < 1 || v > 8) {
                fprintf(stderr, "[nativetm] --scale needs a number from 1 to 8\n");
                return 2;
            }
            scale = (int)v;
        } else if (strcmp(a, "--precise-vertices") == 0 && i + 1 < argc) {
            const char* v = argv[++i];
            if (strcmp(v, "on") == 0) precise = 1;
            else if (strcmp(v, "off") == 0) precise = 0;
            else {
                fprintf(stderr, "[nativetm] --precise-vertices needs on or off\n");
                return 1;
            }
        } else if (strcmp(a, "--true-colour") == 0 && i + 1 < argc) {
            const char* v = argv[++i];
            if (strcmp(v, "on") == 0) true_colour = 1;
            else if (strcmp(v, "off") == 0) true_colour = 0;
            else {
                fprintf(stderr, "[nativetm] --true-colour needs on or off\n");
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
    if (true_colour < 0) true_colour = scale > 1;
    GpuBackend* backend = make_renderer(renderer, scale, true_colour);
    for (size_t i = 1; !backend && !renderer_chosen && i < sizeof(defaults) / sizeof(defaults[0]); ++i) {
        if (strcmp(defaults[i], "software") == 0) {
            printf("[nativetm] using the software renderer\n");
            backend = make_renderer("software", 1, 0);
        } else {
            backend = make_renderer(defaults[i], scale, true_colour);
        }
    }
    if (!backend) return 1;
    gpu_init(backend);
    rt_precise_reset();
    if (precise > 0 && !s_hardware) {
        printf("[nativetm] precise vertices need a hardware renderer; drawing on whole pixels\n");
        precise = 0;
    }
    if (precise < 0) precise = s_hardware && scale > 1;
    gpu_set_precise_lookup(precise ? rt_precise_lookup : NULL);
    printf("[nativetm] precise vertices %s\n", precise ? "on" : "off");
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
