/* Launcher for a recompiled game:
     nativetm-<game> [options] <extracted-disc-folder | executable>
   Loads the original executable's data into guest memory and runs the
   recompiled entry function. Options:
     --headless          no window (tests, servers)
     --fullscreen        open the window full screen
     --filter nearest|bilinear  how the picture is scaled to the window
                         (default nearest)
     --screenshot FILE   save what the window shows (BMP) when the run stops
     --frames N          stop after N frames
     --dump DIR          save every frame as DIR/frame_0001.bmp, ...
     --dump-every N      with --dump, save only every Nth frame
     --hash-every N      print "[hash] <frame> <hash of RAM>" every N frames, to
                         check two runs (or two systems) stay identical
     --renderer NAME     dx12, vulkan or software; without it, the first that
                         works of Direct3D 12 (Windows), Vulkan, software
     --scale N           internal resolution, 1-8 times the console's (default 4)
     --cpu-speed N       run game code as if the CPU were N times the
                         console's, 1-8 (default 4), so busy scenes keep up
     --true-colour on|off  keep 8-bit colour instead of the console's 5 bits
                         (default: on above 1x)
     --memcard1 FILE, --memcard2 FILE  memory card files (default memcard1.mcd
                         and memcard2.mcd here; created formatted if missing;
                         "none" for an empty slot)
     --precise-vertices on|off  draw 3D vertices at the GTE's unrounded
                         positions instead of whole pixels, which stops
                         polygons wobbling (default: on for Direct3D 12 and
                         Vulkan above 1x; not available in software)
     --dump-audio FILE   save everything the game played as a WAV file
     --frame-limit on|off  in a window, run at the console's 60 frames a
                         second (default on); off runs as fast as it can */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "backend.h"
#include "frame.h"
#include "gpu.h"
#include "gte.h"
#include "disc_c.h"
#include "psx_runtime.h"
#include "input_script.h"
#include "wav.h"
#ifdef NATIVETM_HAVE_VULKAN
#include "vk_renderer.h"
#endif
#ifdef NATIVETM_HAVE_D3D12
#include "dx_renderer.h"
#endif
#ifdef NATIVETM_HAVE_WINDOW
#include "window.h"
#endif

static long s_frame_limit;
static const char* s_dump_dir;
static long s_dump_every = 1;
static long s_hash_every;
static long s_frame;
static InputScript s_input;
static int s_have_input;
static WavFile* s_wav;
static uint8_t s_rgb[GPU_FRAME_MAX_BYTES];

#ifdef NATIVETM_HAVE_WINDOW
static int s_window_open;
static int s_frame_limit_on = 1;
static const char* s_screenshot;
/* The hardware renderer's scaled read-back, or NULL for the software one. */
static int (*s_read_scaled)(GpuBackend*, int, int, int, int, uint8_t*);
static int s_scale = 1;
static uint8_t* s_big;     /* scaled RGB frame */
static uint8_t* s_chunk;   /* RGBA rows read back */
#define READ_CHUNK_BYTES (2u * 1024u * 1024u)

/* The frame to show: the display area at the renderer's resolution, or at 1x
   for the software renderer and 24-bit (movie) displays. */
static const uint8_t* window_frame(int* w, int* h) {
    GpuDisplay d = gpu_display();
    if (s_read_scaled && d.enabled && !d.depth24 && d.x + d.width <= 1024 && d.y + d.height <= 512) {
        int s = s_scale, sw = d.width * s, sh = d.height * s;
        if (!s_big) s_big = (uint8_t*)malloc((size_t)640 * 8 * 512 * 8 * 3);
        if (!s_chunk) s_chunk = (uint8_t*)malloc(READ_CHUNK_BYTES);
        int rows = (int)(READ_CHUNK_BYTES / ((unsigned)sw * 4u + 256u));
        int ok = s_big && s_chunk && rows > 0;
        for (int y = 0; ok && y < sh; y += rows) {
            int n = sh - y < rows ? sh - y : rows;
            if (s_read_scaled(gpu_backend(), d.x * s, d.y * s + y, sw, n, s_chunk) != 0) {
                ok = 0;
                break;
            }
            for (int i = 0; i < sw * n; ++i) memcpy(s_big + ((size_t)y * sw + i) * 3, s_chunk + (size_t)i * 4, 3);
        }
        if (ok) {
            *w = sw;
            *h = sh;
            return s_big;
        }
    }
    gpu_sync_vram(d.x, d.y, d.depth24 ? (d.width * 3 + 1) / 2 : d.width, d.height);
    if (gpu_frame_rgb(s_rgb, w, h) != 0) return NULL;
    return s_rgb;
}

static void stop(int code) {
    if (s_window_open) {
        if (s_screenshot && window_screenshot(s_screenshot) != 0)
            fprintf(stderr, "[nativetm] cannot write %s\n", s_screenshot);
        window_close();
    }
    if (s_wav && wav_close(s_wav) != 0) fprintf(stderr, "[nativetm] cannot finish the sound file\n");
    s_wav = NULL;
    fflush(stdout);
    exit(code);
}
#else
static void stop(int code) {
    if (s_wav && wav_close(s_wav) != 0) fprintf(stderr, "[nativetm] cannot finish the sound file\n");
    s_wav = NULL;
    fflush(stdout);
    exit(code);
}
#endif

/* Called on every VBlank: dump the frame, stop when the limit is reached. */
static void on_frame(void) {
    ++s_frame;
    /* Everything the sound chip produced since the last frame. */
    static int16_t audio[4096 * 2];
    size_t got;
    while ((got = rt_audio_read(audio, 4096)) > 0) {
        if (s_wav && wav_write(s_wav, audio, got) != 0) {
            fprintf(stderr, "[nativetm] cannot write the sound file\n");
            wav_close(s_wav);
            s_wav = NULL;
        }
#ifdef NATIVETM_HAVE_WINDOW
        if (s_window_open) window_audio_push(audio, (int)got);
#endif
    }
#ifdef NATIVETM_HAVE_WINDOW
    if (s_window_open) {
        int w = 0, h = 0;
        const uint8_t* rgb = window_frame(&w, &h);
        if (s_frame_limit_on) window_wait_frame(1000000000ull / 60);
        if (rgb) window_present(rgb, w, h);
        if (window_poll()) {
            printf("[nativetm] window closed\n");
            stop(0);
        }
        WindowPad pads[2];
        window_pads(pads);
        for (int i = 0; i < 2; ++i) {
            RtPad p = {pads[i].connected, pads[i].buttons, pads[i].rx, pads[i].ry, pads[i].lx, pads[i].ly};
            rt_set_pad(i, &p);
        }
    }
#endif
    if (s_have_input) {
        /* A script drives both pads (overriding the window's) from this frame on. */
        for (int i = 0; i < 2; ++i) {
            RtPad p = {1, input_script_buttons(&s_input, i, (uint32_t)s_frame), 0x80, 0x80, 0x80, 0x80};
            rt_set_pad(i, &p);
        }
    }
    if (s_hash_every > 0 && s_frame % s_hash_every == 0)
        printf("[hash] %ld %016llx\n", s_frame, (unsigned long long)rt_state_hash());
    if (s_dump_dir && s_frame % s_dump_every == 0) {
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
#ifdef NATIVETM_HAVE_WINDOW
        if (s_window_open) printf("[nativetm] %ld frames in %.3f s\n", s_frame, window_seconds());
#endif
        printf("[nativetm] stopped after %ld frames\n", s_frame);
        stop(0);
    }
}

static int usage(const char* prog) {
    fprintf(stderr,
            "usage: %s [--headless] [--fullscreen] [--filter nearest|bilinear] [--screenshot FILE]\n"
            "       [--frames N] [--dump DIR] [--dump-every N] [--hash-every N]\n"
            "       [--renderer dx12|vulkan|software] [--scale 1-8]\n"
            "       [--true-colour on|off] [--precise-vertices on|off]\n"
            "       [--memcard1 FILE|none] [--memcard2 FILE|none] [--dump-audio FILE]\n"
            "       [--frame-limit on|off] [--input FILE] [--widescreen on|off]\n"
            "       [--cpu-speed 1-8]\n"
            "       <extracted-disc-folder | executable>\n",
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

/* Writes the boot executable named by SYSTEM.CNF text, '/'-separated and
   prefixed with `prefix` ("" or a folder and '/'), to out. */
static int boot_path_from_cnf(const char* cnf, const char* prefix, char* out, size_t cap) {
    const char* boot = strstr(cnf, "BOOT");
    const char* name = NULL;
    if (boot) {
        const char* colon = strchr(boot, ':');
        const char* eq = strchr(boot, '=');
        name = colon ? colon + 1 : (eq ? eq + 1 : NULL);
    }
    if (!name) return 0;
    while (*name == ' ' || *name == '\\' || *name == '/') ++name;
    size_t len = strcspn(name, ";\r\n ");
    int n = snprintf(out, cap, "%s%.*s", prefix, (int)len, name);
    for (char* p = out + strlen(prefix); *p; ++p)
        if (*p == '\\') *p = '/';
    return n > 0 && (size_t)n < cap;
}

/* If dir holds a SYSTEM.CNF, writes the boot executable's path to out. */
static int boot_path_from_folder(const char* dir, char* out, size_t cap) {
    char cnf_path[4096], prefix[4096];
    snprintf(cnf_path, sizeof(cnf_path), "%s/SYSTEM.CNF", dir);
    snprintf(prefix, sizeof(prefix), "%s/", dir);
    size_t size = 0;
    char* cnf = (char*)read_all(cnf_path, &size);
    if (!cnf) return 0;
    int ok = boot_path_from_cnf(cnf, prefix, out, cap);
    free(cnf);
    return ok;
}

/* .cue, .bin, .iso or .img: the user's own disc image. */
static int is_disc_image(const char* path) {
    const char* dot = strrchr(path, '.');
    if (!dot) return 0;
    static const char* const exts[] = {".cue", ".bin", ".iso", ".img"};
    for (size_t i = 0; i < sizeof(exts) / sizeof(exts[0]); ++i) {
        size_t k = 0;
        while (exts[i][k] && dot[k] && (dot[k] | 0x20) == exts[i][k]) ++k;
        if (!exts[i][k] && !dot[k]) return 1;
    }
    return 0;
}

/* Reads a whole file from the disc (a NUL is appended). */
static uint8_t* read_disc_file(PsxDisc* disc, const char* path, size_t* size) {
    uint32_t lba = 0, bytes = 0;
    if (!psx_disc_find_file(disc, path, &lba, &bytes)) return NULL;
    uint8_t* data = (uint8_t*)malloc((size_t)bytes + 1);
    if (!data) return NULL;
    uint8_t raw[2352];
    for (uint32_t done = 0; done < bytes; done += 2048, ++lba) {
        if (!psx_disc_read_raw(disc, lba, raw)) {
            free(data);
            return NULL;
        }
        uint32_t n = bytes - done < 2048 ? bytes - done : 2048;
        memcpy(data + done, raw + (raw[15] == 2 ? 24 : 16), n);
    }
    data[bytes] = 0;
    *size = bytes;
    return data;
}

/* The renderer make_renderer created last ("dx12", "vulkan", "software"). */
static const char* s_renderer_name = "software";

/* Creates the chosen renderer, or prints why it cannot and returns NULL. */
static int s_hardware; /* the renderer made last draws on the graphics card */

static GpuBackend* make_renderer(const char* name, int scale, int true_colour) {
    s_hardware = 0;
    if (strcmp(name, "software") == 0) {
        s_renderer_name = "software";
        return soft_renderer_create(gpu_vram());
    }
#ifdef NATIVETM_HAVE_D3D12
    if (strcmp(name, "dx12") == 0) {
        GpuBackend* b = dx_renderer_create(gpu_vram(), scale, true_colour);
        if (!b) {
            printf("[nativetm] Direct3D 12 is not available on this machine (try --renderer vulkan or software)\n");
            return NULL;
        }
        printf("[nativetm] Direct3D 12 renderer on %s at %dx\n", dx_renderer_device_name(b), scale);
        s_renderer_name = "dx12";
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
        s_renderer_name = "vulkan";
        s_hardware = 1;
        return b;
    }
#endif
    (void)scale;
    (void)true_colour;
    printf("[nativetm] renderer '%s' is not available in this build\n", name);
    return NULL;
}

#ifdef NATIVETM_PLAYER
/* The player loads the game's code from a plugin (src/plugin) and calls this. */
#include "plugin_host.h"
#define GAME_ENTRY_PC plugin_entry_pc()
#define GAME_CPU_SPEED plugin_cpu_speed()
int nativetm_main(int argc, char** argv) {
#else
#define GAME_ENTRY_PC recomp_entry_pc
#define GAME_CPU_SPEED recomp_cpu_speed
int main(int argc, char** argv) {
#endif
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
    const char* memcards[2] = {"memcard1.mcd", "memcard2.mcd"};
    int headless = 0, fullscreen = 0, filter_linear = 0;
    const char* screenshot = NULL;
    int widescreen = 0;
    int cpu_speed = 0; /* 0: the game's own default, else 4 */
    const char* audio_path = NULL;
    int frame_limit = 1;
    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        if (strcmp(a, "--headless") == 0) {
            headless = 1;
            continue;
        }
        if (strcmp(a, "--fullscreen") == 0) {
            fullscreen = 1;
            continue;
        }
        if (strcmp(a, "--filter") == 0 && i + 1 < argc) {
            const char* v = argv[++i];
            if (strcmp(v, "nearest") == 0) filter_linear = 0;
            else if (strcmp(v, "bilinear") == 0) filter_linear = 1;
            else {
                fprintf(stderr, "[nativetm] --filter needs nearest or bilinear\n");
                return 2;
            }
            continue;
        }
        if (strcmp(a, "--screenshot") == 0 && i + 1 < argc) {
            screenshot = argv[++i];
            continue;
        }
        if (strcmp(a, "--frames") == 0 && i + 1 < argc) {
            char* end = NULL;
            s_frame_limit = strtol(argv[++i], &end, 10);
            if (!end || *end || s_frame_limit <= 0) {
                fprintf(stderr, "[nativetm] --frames needs a positive number\n");
                return 2;
            }
        } else if (strcmp(a, "--frame-limit") == 0 && i + 1 < argc) {
            const char* v = argv[++i];
            if (strcmp(v, "on") == 0) frame_limit = 1;
            else if (strcmp(v, "off") == 0) frame_limit = 0;
            else {
                fprintf(stderr, "[nativetm] --frame-limit needs on or off\n");
                return 2;
            }
        } else if (strcmp(a, "--dump-audio") == 0 && i + 1 < argc) {
            audio_path = argv[++i];
        } else if (strcmp(a, "--widescreen") == 0 && i + 1 < argc) {
            const char* v = argv[++i];
            if (strcmp(v, "on") != 0 && strcmp(v, "off") != 0) {
                fprintf(stderr, "[nativetm] --widescreen takes on or off, not %s\n", v);
                return 2;
            }
            widescreen = strcmp(v, "on") == 0;
        } else if (strcmp(a, "--cpu-speed") == 0 && i + 1 < argc) {
            const char* v = argv[++i];
            char* end;
            long n = strtol(v, &end, 10);
            if (*v == '\0' || *end != '\0' || n < 1 || n > 8) {
                fprintf(stderr, "[nativetm] --cpu-speed takes 1 to 8, not %s\n", v);
                return 2;
            }
            cpu_speed = (int)n;
        } else if (strcmp(a, "--input") == 0 && i + 1 < argc) {
            char err[256];
            if (!input_script_load(argv[++i], &s_input, err, sizeof err)) {
                fprintf(stderr, "[nativetm] %s\n", err);
                return 2;
            }
            s_have_input = 1;
            printf("[nativetm] input script: %zu steps\n", s_input.count);
        } else if (strcmp(a, "--dump") == 0 && i + 1 < argc) {
            s_dump_dir = argv[++i];
        } else if (strcmp(a, "--dump-every") == 0 && i + 1 < argc) {
            s_dump_every = atol(argv[++i]);
            if (s_dump_every < 1) s_dump_every = 1;
        } else if (strcmp(a, "--hash-every") == 0 && i + 1 < argc) {
            s_hash_every = atol(argv[++i]);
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
        } else if ((strcmp(a, "--memcard1") == 0 || strcmp(a, "--memcard2") == 0) && i + 1 < argc) {
            memcards[a[9] - '1'] = argv[++i];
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
    if (audio_path) {
        s_wav = wav_open(audio_path, 44100, 2);
        if (!s_wav) {
            fprintf(stderr, "[nativetm] cannot write %s\n", audio_path);
            return 1;
        }
        printf("[nativetm] saving sound to %s\n", audio_path);
    }
    char exe_path[4096];
    size_t size = 0;
    uint8_t* exe = NULL;
    PsxDisc* disc = NULL;
    if (is_disc_image(input)) {
        char err[512];
        disc = psx_disc_open(input, err, sizeof(err));
        if (!disc) {
            fprintf(stderr, "[nativetm] cannot open the disc image %s: %s\n", input, err);
            return 1;
        }
        size_t cnf_size = 0;
        char* cnf = (char*)read_disc_file(disc, "SYSTEM.CNF", &cnf_size);
        if (!cnf || !boot_path_from_cnf(cnf, "", exe_path, sizeof(exe_path))) {
            fprintf(stderr, "[nativetm] %s has no SYSTEM.CNF naming a boot executable\n", input);
            free(cnf);
            return 1;
        }
        free(cnf);
        printf("[nativetm] loading %s from the disc image\n", exe_path);
        exe = read_disc_file(disc, exe_path, &size);
    } else {
        if (!boot_path_from_folder(input, exe_path, sizeof(exe_path)))
            snprintf(exe_path, sizeof(exe_path), "%s", input);
        printf("[nativetm] loading %s\n", exe_path);
        printf("[nativetm] no disc image: the game's CD reads will find no disc"
               " (pass your .cue, .bin or .iso instead to play from the disc)\n");
        exe = read_all(exe_path, &size);
    }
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
    cdrom_insert(disc);
    for (int i = 0; i < 2; ++i) {
        const char* card = strcmp(memcards[i], "none") == 0 ? NULL : memcards[i];
        if (rt_memcard_attach(i, card) != 0) card = NULL;
        printf("[nativetm] memory card %d: %s\n", i + 1, card ? card : "none");
    }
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
    gte_set_widescreen(widescreen);
    gpu_set_widescreen_2d(widescreen ? rt_vertex_from_gte : NULL);
    printf("[nativetm] widescreen %s\n", widescreen ? "on (16:9)" : "off");
    if (cpu_speed == 0) cpu_speed = GAME_CPU_SPEED >= 1 && GAME_CPU_SPEED <= 8 ? (int)GAME_CPU_SPEED : 4;
    rt_set_cpu_speed(cpu_speed);
    printf("[nativetm] cpu speed %dx\n", cpu_speed);
    rt_set_context(&ctx);
    rt_frame_hook = on_frame;
    if (ctx.pc != GAME_ENTRY_PC) {
        fprintf(stderr,
                "[nativetm] %s starts at %08X but the code was recompiled from an executable starting at %08X.\n"
                "           Recompile from this file.\n",
                exe_path, ctx.pc, GAME_ENTRY_PC);
        return 1;
    }
    RecompFunc entry = recomp_lookup(GAME_ENTRY_PC);
    if (!entry) {
        fprintf(stderr, "[nativetm] no recompiled entry function\n");
        return 1;
    }
#ifdef NATIVETM_HAVE_WINDOW
    if (!headless) {
        window_set_widescreen(widescreen);
        if (window_open(fullscreen, filter_linear) != 0) return 1;
        s_window_open = 1;
        s_frame_limit_on = frame_limit;
        s_screenshot = screenshot;
        s_scale = scale;
#ifdef NATIVETM_HAVE_VULKAN
        if (strcmp(s_renderer_name, "vulkan") == 0) s_read_scaled = vk_renderer_read_scaled;
#endif
#ifdef NATIVETM_HAVE_D3D12
        if (strcmp(s_renderer_name, "dx12") == 0) s_read_scaled = dx_renderer_read_scaled;
#endif
    }
#else
    (void)fullscreen;
    (void)filter_linear;
    (void)screenshot;
    (void)frame_limit;
    if (!headless) {
        printf("[nativetm] this build has no window support (use --headless)\n");
        return 1;
    }
#endif
    entry(&ctx);
    printf("[nativetm] game code returned (v0 = %08X)\n", ctx.r[2]);
    stop(0);
    return 0;
}
