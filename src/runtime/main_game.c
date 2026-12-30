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
     --dump-every N      with --dump or --dump-ram, save only every Nth frame
     --own-view 1|2      show only that controller's view, full screen, while
                         the game's split view is up (online: always on, for
                         your own controller)
     --vehicle WHO=DIR   give a driver an imported vehicle: WHO is 1 or 2,
                         or c1 to c8 for the computer's, or b1 to b8 for its
                         bosses'
     --stats FILE        change vehicle and weapon numbers (written with the
                         game's own numbers when FILE does not exist)
     --file-mods DIR     files in DIR replace the disc's files of the same path
     --dump-ram DIR      save main RAM (2 MB) as DIR/ram_0001.bin, ... (for
                         finding where a game keeps things, e.g. [result])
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
     --volume N          sound volume, 0 to 100 (default 100)
     --music N           the disc's music and film scenes, 0 to 100 (default 100)
     --effects N         everything the sound chip plays, 0 to 100 (default 100)
     --vibration on|off  let the game shake the controllers (default on)
     --deadzone N        ignore stick movement within N% of the centre (default 0)
     --keys TEXT         keys for the buttons, "cross=29 circle=27" (scancodes)
     --pad-buttons TEXT  pad inputs for the buttons, "cross=0 circle=1"
     --settings-out FILE write the settings changed in the in-game menu (key=value)
     --texture-pack DIR  draw the PNGs in DIR in place of the textures they are
                         named for (Direct3D 12 and Vulkan)
     --dump-textures DIR save each texture the first time it is drawn, as a PNG
                         named for texture packs
     --anti-aliasing on|off  draw at twice the resolution and show each pixel
                           as the average of four, for smooth edges (Direct3D 12
                           and Vulkan, resolution 4x or less; default off)
     --smooth-textures on|off  blend the nearest texels where a texture is
                           stretched (Direct3D 12 and Vulkan; default off)
     --true-textures on|off  textures lie flat on their surface instead of
                           bending and swimming (default: on)
     --game-logic original|60  run the game's logic at its own pace, or 60
                           times a second where the game has the corrections
                           for it (all five Twisted Metal games);
                           online always use the original pace (default:
                           original)
     --precise-vertices on|off  draw 3D vertices at the GTE's unrounded
                         positions instead of whole pixels, which stops
                         polygons wobbling (default: on for Direct3D 12 and
                         Vulkan above 1x; not available in software)
     --menu STEPS        go through the game's menus by itself (menu_script.h), turning
                         to --level N, from 0; the players pick cars and play
     --menu-check N      with --menu: take any cars, stop after N frames in the match
     --dump-audio FILE   save everything the game played as a WAV file
     --frame-limit on|off  in a window, run at the console's 60 frames a
                         second (default on); off runs as fast as it can
     --net-host [PORT]   play online as controller 1, waiting for the other
                         player on UDP PORT (default 47631)
     --net-join HOST:PORT  play online as controller 2 against a host
     --net-delay N       online input delay in frames, 0-8 (default 2)
     --online-vehicles on|off  let both players bring an imported vehicle to an
                         online match (default on; only through NativeTM) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "texdump.h"
#include "texpack.h"
#include "backend.h"
#include "frame.h"
#include "gpu.h"
#include "gte.h"
#include "disc_c.h"
#include "psx_runtime.h"
#include "input_script.h"
#include "menu_script.h"
#include "wav.h"
#include "cli.h"
#include "own_view.h"
#include "show.h"
#include "stats.h"
#include "imports.h"
#include "predict.h"
#include "result.h"
#include "lockstep.h"
#include "meet.h"
#include "online_vehicles.h"
#include "udp.h"
#ifdef NATIVETM_HAVE_VULKAN
#include "vk_renderer.h"
#endif
#ifdef NATIVETM_HAVE_D3D12
#include "dx_renderer.h"
#endif
#ifdef NATIVETM_HAVE_WINDOW
#include "pacer.h"
#include "pad_map.h"
#include "window.h"
#include "ingame.h"
#endif

static long s_frame_limit;
static const char* s_dump_dir;
static const char* s_dump_ram_dir;
static long s_dump_every = 1;
static long s_hash_every;
static long s_frame;
static int s_hardware; /* the renderer made last draws on the graphics card */
static InputScript s_input;
static int s_have_input;
/* The input script's clock: game frames, plus ticks while the in-game menu
   holds the game. Without the menu it is the frame number. */
static long s_input_tick;

/* Online play (lockstep over UDP). */
#define NET_DEFAULT_PORT 47631
static int s_online;          /* 1 = hosting (controller 1), 2 = joined (controller 2) */
static int s_own_view;        /* 0, or the controller whose view is shown (--own-view, online) */
static const RecompOnlineView* s_view; /* the game's [online] split view */
static uint32_t s_view_split;  /* which way it is split */
static int s_view_up;         /* the split view is up this frame */

/* The part of the display to show: all of it, or the own view's half. */
static GpuDisplay shown_display(void) {
    GpuDisplay d = gpu_display();
    return s_view_up ? own_view_area(d, s_view_split, s_own_view) : d;
}

/* Own view, once per frame: both copies of an online match do the same here
   (the 3D maths chip change depends only on game memory), so they stay in step. */
static void own_view_frame(void) {
    if (!s_own_view) return;
    const int up = own_view_hold(own_view_active(s_view));
    if (!s_view_up || own_view_active(s_view)) s_view_split = own_view_split(s_view);
    if (up && !s_view_up) {
        static int told;
        if (!told) printf("[nativetm] own view: controller %d\n", s_own_view);
        told = 1;
    }
    s_view_up = up;
    gte_set_split_squash(up ? (int)s_view_split : 0);
    gpu_set_split_2d(up ? (int)s_view_split : 0, rt_vertex_from_gte);
}

/* A half picture saved at the full size: each row (or column) twice. */
static void double_half(uint8_t* rgb, int* w, int* h, uint32_t split) {
    if (split == 1) {
        for (int y = *h - 1; y >= 0; --y) {
            memmove(rgb + (size_t)(2 * y + 1) * (size_t)*w * 3, rgb + (size_t)y * (size_t)*w * 3, (size_t)*w * 3);
            memmove(rgb + (size_t)(2 * y) * (size_t)*w * 3, rgb + (size_t)y * (size_t)*w * 3, (size_t)*w * 3);
        }
        *h *= 2;
    } else if (split == 2) {
        for (int y = *h - 1; y >= 0; --y)
            for (int x = *w - 1; x >= 0; --x) {
                const uint8_t* src = rgb + ((size_t)y * (size_t)*w + (size_t)x) * 3;
                uint8_t px[3] = {src[0], src[1], src[2]};
                uint8_t* dst = rgb + ((size_t)y * (size_t)*w * 2 + (size_t)x * 2) * 3;
                memcpy(dst, px, 3);
                memcpy(dst + 3, px, 3);
            }
        *w *= 2;
    }
}
static UdpSocket* s_sock;
static NetTransport s_net;
static Lockstep s_ls;
static int s_net_trace;
static long s_net_poke = -1;
static uint16_t s_local_pad; /* this player's buttons from the window */
static char s_card_path[2][4200];
static WavFile* s_wav;
static uint8_t s_rgb[GPU_FRAME_MAX_BYTES];

#ifdef NATIVETM_HAVE_WINDOW
static int s_window_open;
static int s_vibration = 1; /* --vibration */
static int s_music = 100, s_effects = 100; /* --music, --effects */
static int s_frame_limit_on = 1;
static const char* s_screenshot;
/* The hardware renderer's scaled read-back, or NULL for the software one. */
static int (*s_read_scaled)(GpuBackend*, int, int, int, int, uint8_t*);
static int s_scale = 1;
static uint8_t* s_big; /* the picture at the renderer's resolution, BGRA */

/* The picture to show: the display area at the renderer's resolution (4 bytes
   a pixel), or at 1x (3 bytes, in s_rgb) for the software renderer and 24-bit
   (movie) displays. */
/* Shows a picture straight from the graphics card, when the window and the
   renderer share it. NULL when pictures go through memory. */
static int (*s_show)(GpuBackend*, int, int, int, int, GpuShown*);
/* Anti-aliasing: 2 when the game is drawn at twice the resolution asked for
   and each shown pixel averages a 2x2 block, else 1. */
static int s_supersample = 1;
static const char* s_renderer_name;
static void supersample_on(GpuBackend* b);

static int picture_on_card(GpuShown* out) {
    const GpuDisplay d = shown_display();
    const int s = s_scale;
    if (!s_show || !d.enabled || d.depth24 || d.width <= 0 || d.height <= 0 || d.x + d.width > 1024 || d.y + d.height > 512)
        return 0;
    supersample_on(gpu_backend());
    return s_show(gpu_backend(), d.x * s, d.y * s, d.width * s, d.height * s, out) == 0;
}

static const uint8_t* window_frame(int* w, int* h, int* bytes) {
    GpuDisplay d = shown_display();
    if (s_read_scaled && d.enabled && !d.depth24 && d.x + d.width <= 1024 && d.y + d.height <= 512) {
        const int s = s_scale;
        if (!s_big) s_big = (uint8_t*)malloc((size_t)640 * s * 512 * s * 4);
        if (s_big && d.width <= 640 && s_read_scaled(gpu_backend(), d.x * s, d.y * s, d.width * s, d.height * s, s_big) == 0) {
            *w = d.width * s;
            *h = d.height * s;
            *bytes = 4;
            return s_big;
        }
    }
    *bytes = 3;
    /* A movie's picture or a blank screen stays the same until the next
       console frame, and fetching it means waiting for the graphics card. */
    static uint64_t fetched = UINT64_MAX;
    static GpuDisplay was;
    static int fw, fh;
    const int still = s_hardware && (d.depth24 || !d.enabled);
    if (!still || fetched != (uint64_t)s_frame || memcmp(&was, &d, sizeof d) != 0) {
        fetched = UINT64_MAX;
        if (d.enabled) gpu_sync_vram(d.x, d.y, d.depth24 ? (d.width * 3 + 1) / 2 : d.width, d.height);
        if (gpu_frame_rgb_area(d, s_rgb, &fw, &fh) != 0) return NULL;
        if (still) fetched = (uint64_t)s_frame;
        was = d;
    }
    *w = fw;
    *h = fh;
    return s_rgb;
}

/* Settings changed in the in-game menu, written for the launcher on the way
   out (--settings-out): one key=value line each, the last value chosen. */
static const char* s_settings_out;
static char s_changed[16][2][32];
static int s_changed_n;
static void record_change(const char* key, const char* value) {
    int i = 0;
    while (i < s_changed_n && strcmp(s_changed[i][0], key) != 0) ++i;
    if (i == s_changed_n) {
        if (s_changed_n == 16) return;
        ++s_changed_n;
    }
    snprintf(s_changed[i][0], sizeof s_changed[i][0], "%s", key);
    snprintf(s_changed[i][1], sizeof s_changed[i][1], "%s", value);
}
static void write_changes(void) {
    if (!s_settings_out || s_changed_n == 0) return;
    FILE* f = fopen(s_settings_out, "w");
    if (!f) {
        fprintf(stderr, "[nativetm] cannot write %s\n", s_settings_out);
        return;
    }
    for (int i = 0; i < s_changed_n; ++i) fprintf(f, "%s=%s\n", s_changed[i][0], s_changed[i][1]);
    fclose(f);
}

static void stop(int code) {
    write_changes();
    if (s_window_open) {
        window_print_stats();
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
    write_changes();
    if (s_wav && wav_close(s_wav) != 0) fprintf(stderr, "[nativetm] cannot finish the sound file\n");
    s_wav = NULL;
    fflush(stdout);
    exit(code);
}
#endif

static void remove_online_cards(void) {
    for (int i = 0; i < 2; ++i)
        if (s_card_path[i][0]) remove(s_card_path[i]);
}

/* Fresh memory cards for an online match, so both games start alike. */
static void online_cards(const char* memcards[2]) {
    const char* tmp = getenv("TMPDIR");
    if (!tmp || !*tmp) tmp = getenv("TEMP");
    if (!tmp || !*tmp) tmp = getenv("TMP");
    if (!tmp || !*tmp) tmp = ".";
    for (int i = 0; i < 2; ++i) {
        snprintf(s_card_path[i], sizeof s_card_path[i], "%s/nativetm-online-%ld-%d.mcd", tmp, (long)net_process_id(), i + 1);
        remove(s_card_path[i]);
        memcards[i] = s_card_path[i];
    }
    atexit(remove_online_cards);
}

static void online_fail(NetStatus st) {
    if (st == NET_DESYNC) {
        fprintf(stderr, "[nativetm] online: the two games went out of sync at frame %u\n", lockstep_desync_frame(&s_ls));
        stop(RT_EXIT_DESYNC);
    }
    fprintf(stderr, "[nativetm] online: the other player stopped responding\n");
    stop(RT_EXIT_NET_LOST);
}

/* What each controller holds this frame. */
static RtPad s_pad[2];

static void give_pad(int port, const RtPad* p) {
    s_pad[port] = *p;
    rt_set_pad(port, p);
}

/* A ranked match goes through the game's menus by itself (--menu). */
static MenuScript s_menu;
static int s_have_menu;
static long s_menu_check; /* --menu-check: frames to stay in the match, then stop */

static void menu_frame(void) {
    static int told_pick, told_match;
    if (!s_have_menu) return;
    uint16_t b[2] = {s_pad[0].buttons, s_pad[1].buttons};
    if (menu_script_frame(&s_menu, b) != 0) {
        fprintf(stderr, "[nativetm] the game's menus never got to the match\n");
        stop(1);
    }
    for (int i = 0; i < 2; ++i) {
        RtPad p = {1, b[i], 0x80, 0x80, 0x80, 0x80};
        if (s_menu.at >= s_menu.steps) p = s_pad[i], p.connected = 1, p.buttons = b[i];
        rt_set_pad(i, &p);
    }
    if (s_menu_check && s_menu.at >= s_menu.steps && --s_menu_check == 0) {
        if (rt_result_has_reader() && !rt_result_started())
            printf("[nativetm] menus: the level works, but nobody could win: [result] doesn't see the match\n");
        else printf("[nativetm] menus: the level works\n");
        stop(0);
    }
    if (!told_match && s_menu.at >= s_menu.steps) {
        printf("[nativetm] menus: in the match (frame %ld)\n", s_frame);
        fflush(stdout);
        told_match = 1;
    } else if (!told_pick && !menu_script_busy(&s_menu)) {
        printf("[nativetm] menus: pick a car (frame %ld)\n", s_frame);
        fflush(stdout);
        told_pick = 1;
    }
}

/* One frame online: send this player's buttons, wait for the other's, then
   set both controllers from the agreed input. */
static void online_frame(void) {
    if (s_frame == s_net_poke) mem_ram()[0x1F0000] ^= 0xFF;
    if (s_frame % 60 == 0) lockstep_report_hash(&s_ls, (uint32_t)s_frame, rt_state_hash());
    const uint32_t f = (uint32_t)(s_frame - 1);
    const uint16_t mine = s_have_input ? input_script_buttons(&s_input, 0, (uint32_t)s_input_tick) : s_local_pad;
    lockstep_local_input(&s_ls, &s_net, f, mine, net_now_ms());
    for (;;) {
        NetStatus st = lockstep_poll(&s_ls, &s_net, net_now_ms());
        if (st != NET_OK) online_fail(st);
        if (lockstep_ready(&s_ls, f)) break;
        net_sleep_ms(1);
    }
    for (int port = 0; port < 2; ++port) {
        RtPad p = {1, lockstep_input(&s_ls, port, f), 0x80, 0x80, 0x80, 0x80};
        give_pad(port, &p);
    }
    if (s_net_trace) {
        printf("[net] %ld %04x %04x\n", s_frame, lockstep_input(&s_ls, 0, f), lockstep_input(&s_ls, 1, f));
        fflush(stdout);
    }
}

/* A fingerprint of the game's program as it was read. The two copies swap
   theirs as they connect: online, both must play the original game's numbers. */
static uint64_t s_program;

static uint64_t program_hash(const uint8_t* d, size_t n) {
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < n; ++i) h = (h ^ d[i]) * 1099511628211ull;
    return h;
}

/* Changes when what two copies say to each other before a match does. */
#define ONLINE_TALK 2

static NetMeet s_meet;

static int meet_wait(const char* host, uint16_t port) {
    for (;;) {
        const MeetStatus st = meet_poll(&s_meet, &s_net, net_now_ms());
        if (st == MEET_DONE) return 0;
        if (st == MEET_OTHER_GAME) {
            fprintf(stderr, "[nativetm] online: the two players have different games "
                            "(another release, a changed program, or another version of NativeTM)\n");
            return 1;
        }
        if (st == MEET_LOST) {
            if (host) fprintf(stderr, "[nativetm] online: the other player stopped responding (nobody answered at %s:%u)\n", host, port);
            else fprintf(stderr, "[nativetm] online: the other player stopped responding\n");
            return RT_EXIT_NET_LOST;
        }
        net_sleep_ms(5);
    }
}

static int swap_notes(const void* note, size_t size, uint64_t timeout_ms) {
    meet_exchange(&s_meet, note, size, timeout_ms, net_now_ms());
    return meet_wait(NULL, 0);
}

/* First of all: the host waits to be greeted, the joiner greets until the
   host answers (or gives up after NET_TIMEOUT_MS). */
static int online_connect(const char* host, uint16_t port) {
    char err[512];
    s_sock = udp_open(s_online == 1 ? port : 0, err, sizeof err);
    if (!s_sock) {
        fprintf(stderr, "[nativetm] online: %s\n", err);
        return 1;
    }
    s_net = udp_transport(s_sock);
    if (s_online == 1) {
        printf("[nativetm] online: waiting for the other player on UDP port %u\n", port);
    } else {
        if (udp_set_peer(s_sock, host, port, err, sizeof err) != 0) {
            fprintf(stderr, "[nativetm] online: %s\n", err);
            return 1;
        }
        printf("[nativetm] online: joining %s:%u\n", host, port);
    }
    fflush(stdout);
    meet_init(&s_meet, s_online == 1, s_program ^ ONLINE_TALK, NET_TIMEOUT_MS, net_now_ms());
    return meet_wait(s_online == 1 ? NULL : host, port);
}

/* The vehicles both players bring from other games (online_vehicles.h). */
const RtOnlineVehicles* rt_online_vehicles;
static int s_bring_vehicles = 1; /* --online-vehicles */
#define SETTINGS 24
static char s_setting[SETTINGS][1000];
static int s_settings;

static void keep_setting(const char* text) {
    if (s_settings < SETTINGS && strlen(text) < sizeof s_setting[0]) strcpy(s_setting[s_settings++], text);
}

static int online_bring_vehicles(PsxDisc* disc, uint8_t* exe, size_t size) {
    char mine[MEET_NOTE_MAX] = "off", theirs[MEET_NOTE_MAX + 1];
    if (rt_online_vehicles && disc && s_bring_vehicles) rt_online_vehicles->offer(mine, sizeof mine);
    int rc = swap_notes(mine, strlen(mine), 60000);
    if (rc != 0) return rc;
    memcpy(theirs, s_meet.theirs, s_meet.their_size);
    theirs[s_meet.their_size] = 0;
    const char* const lines[2] = {s_online == 1 ? mine : theirs, s_online == 1 ? theirs : mine};
    const uint64_t made = rt_online_vehicles && disc ? rt_online_vehicles->make(lines, !s_have_menu, keep_setting) : 0;
    uint8_t b[8];
    for (int i = 0; i < 8; ++i) b[i] = (uint8_t)(made >> (8 * i));
    /* The other PC may take a while to make its own. */
    rc = swap_notes(b, sizeof b, 120000);
    if (rc != 0) return rc;
    if (s_meet.their_size != sizeof b || memcmp(b, s_meet.theirs, sizeof b) != 0) {
        printf("[nativetm] online: the imported vehicles came out different on the two PCs, so you both drive the game's own\n");
        return 0;
    }
    if (!made) return 0;
    for (int i = 0; i < s_settings; ++i) {
        char err[256];
        if (imports_add(s_setting[i], err, sizeof err) != 0) {
            fprintf(stderr, "[nativetm] online: %s\n", err);
            return 1;
        }
    }
    imports_use_disc(disc);
    psx_disc_fix_file_table(disc, exe, size);
    printf("[nativetm] online: both PCs made the same imported vehicles\n");
    return 0;
}

/* Last, with everything loaded: both start the first frame together. */
static int online_start(int delay) {
    const int rc = swap_notes("", 0, 60000);
    if (rc != 0) return rc;
    lockstep_init(&s_ls, s_online == 1 ? 0 : 1, delay, net_now_ms());
    printf("[nativetm] online: connected, controller %d, input delay %d frames\n", s_online, delay);
    return 0;
}

/* Called on every VBlank: dump the frame, stop when the limit is reached. */
/* The match's result, once the game's [result] reader sees one. */
static int s_result;
/* Ranked matches: stop as soon as there is a result, and write it here. */
static int s_exit_on_result;
static const char* s_result_file;


/* One console refresh: 60 a second, or the logic rate. */
static uint64_t refresh_ns(void) { return 1000000000ull / rt_refresh_hz(); }
/* Pictures shown a second: the screen's rate with blended pictures, else one
   for every console refresh. */
static int s_picture_hz = 60;
/* Read the controllers as late as the next frame allows (window only). */
static int s_late_input;

static void replace_lost_renderer(void);

/* How often the game itself draws: it shows another part of VRAM each time. */
static unsigned char s_updated[600]; /* the last ten seconds */
static void count_update(void) {
    static int x = -1, y = -1;
    const GpuDisplay d = gpu_display();
    s_updated[s_frame % 600] = d.x != x || d.y != y;
    x = d.x;
    y = d.y;
}
static void print_updates(void) {
    int n = 0;
    for (int i = 0; i < 600; ++i) n += s_updated[i];
    if (s_frame >= 600) printf("[nativetm] the game itself drew %.1f times a second over the last ten seconds\n", n / 10.0);
}

#ifdef NATIVETM_HAVE_WINDOW
/* The in-game menu: Escape, a controller's Home button, or Start and Select
   pressed together. Offline the game and its sound wait while it is open;
   online the match goes on and gets no buttons from this player. */
static int s_refresh_asked;        /* --refresh-rate, for frame blending turned on here */
static int s_menu_combo;           /* Start and Select are held from opening it */
static uint16_t s_menu_held;       /* port 1's buttons last time, for presses */
static uint32_t s_menu_drawn = ~0u;
static int s_menu_w, s_menu_h;
static uint32_t* s_menu_px;

static int on_value(const char* v) { return strcmp(v, "on") == 0; }

static void apply_change(const char* key, const char* value) {
    record_change(key, value);
    const char* later = "";
    if (strcmp(key, "widescreen") == 0) {
        const int on = on_value(value);
        gte_set_widescreen(on);
        gpu_set_widescreen_2d(on ? rt_vertex_from_gte : NULL);
        window_set_widescreen(on);
    } else if (strcmp(key, "filter") == 0) {
        window_set_filter(strcmp(value, "bilinear") == 0);
    } else if (strcmp(key, "fullscreen") == 0) {
        window_set_fullscreen(on_value(value));
    } else if (strcmp(key, "vsync") == 0) {
        window_set_vsync(on_value(value));
    } else if (strcmp(key, "volume") == 0) {
        window_set_volume(atoi(value));
    } else if (strcmp(key, "music") == 0 || strcmp(key, "effects") == 0) {
        if (key[0] == 'm') s_music = atoi(value);
        else s_effects = atoi(value);
        rt_audio_mix(s_music, s_effects);
    } else if (strcmp(key, "smoothing") == 0) {
        if (strcmp(value, "blend") == 0 && s_frame_limit_on) {
            int hz = s_refresh_asked ? s_refresh_asked : window_refresh_hz();
            if (!s_refresh_asked && hz > 240) hz = 240;
            if (hz >= 57 && hz <= 60) hz = 60;
            s_picture_hz = hz;
            gpu_set_point_lookup(rt_point_lookup);
            gpu_predict_enable(1);
        } else {
            gpu_predict_enable(0);
            s_picture_hz = 60;
        }
    } else if (strcmp(key, "look") == 0) {
        /* Its colour depth is part of the renderer: that waits for the next start. */
        const int ps1 = strcmp(value, "playstation") == 0;
        gpu_set_precise_lookup(!ps1 && s_hardware && s_scale > 1 ? rt_precise_lookup : NULL);
        gpu_set_true_textures(!ps1);
        if (!ps1) gpu_set_point_lookup(rt_point_lookup);
        gpu_set_smooth_textures(strcmp(value, "smooth") == 0);
        later = " (in full from the next start)";
    } else {
        later = " (from the next start)"; /* scale, anti-aliasing */
    }
    printf("[nativetm] menu: %s %s%s\n", key, value, later);
    fflush(stdout);
}

/* Draws the menu into the window when it has changed or the window has. */
static void show_menu(void) {
    if (!s_window_open) return;
    int w = 0, h = 0;
    window_size(&w, &h);
    if (w <= 0 || h <= 0) return;
    if (w != s_menu_w || h != s_menu_h) {
        free(s_menu_px);
        s_menu_px = (uint32_t*)malloc((size_t)w * (size_t)h * 4);
        if (!s_menu_px) return;
        s_menu_w = w;
        s_menu_h = h;
        s_menu_drawn = ~0u;
    }
    if (ingame_serial() == s_menu_drawn) return;
    s_menu_drawn = ingame_serial();
    ingame_draw(s_menu_px, w, h);
    window_set_overlay(ingame_is_open() ? s_menu_px : NULL, w, h);
}

/* Port 1's buttons this tick: the script's while one runs, else the window's. */
static uint16_t menu_buttons(void) {
    if (s_have_input) return input_script_buttons(&s_input, 0, (uint32_t)s_input_tick);
    WindowPad pads[2];
    window_pads(pads);
    return pads[0].connected ? pads[0].buttons : 0;
}

/* One tick of the menu; returns 1 once it has closed. */
static int menu_tick(uint16_t held, int keys) {
    const uint16_t pressed = (uint16_t)(held & ~s_menu_held);
    const int both = (held & RT_PAD_START) && (held & RT_PAD_SELECT);
    const int combo = both && !((s_menu_held & RT_PAD_START) && (s_menu_held & RT_PAD_SELECT));
    s_menu_held = held;
    if (!both) s_menu_combo = 0;
    int ev = INGAME_NONE;
    char key[32], value[32];
    if (combo || (keys & WINDOW_KEY_MENU)) {
        ev = INGAME_CLOSED;
        if (combo) s_menu_combo = 1;
    } else {
        static const struct { uint16_t button; int in; } k_map[] = {
            {RT_PAD_UP, INGAME_UP},       {RT_PAD_DOWN, INGAME_DOWN},   {RT_PAD_LEFT, INGAME_LEFT},
            {RT_PAD_RIGHT, INGAME_RIGHT}, {RT_PAD_CROSS, INGAME_CONFIRM}, {RT_PAD_CIRCLE, INGAME_BACK},
        };
        for (size_t i = 0; i < sizeof k_map / sizeof k_map[0] && ev == INGAME_NONE; ++i) {
            if (!(pressed & k_map[i].button)) continue;
            ev = ingame_input(k_map[i].in, key, sizeof key, value, sizeof value);
            if (ev == INGAME_CHANGED) apply_change(key, value), ev = INGAME_NONE;
        }
        if (ev == INGAME_NONE && (pressed & RT_PAD_START) && !s_menu_combo) {
            ev = ingame_input(INGAME_CONFIRM, key, sizeof key, value, sizeof value);
            if (ev == INGAME_CHANGED) apply_change(key, value), ev = INGAME_NONE;
        }
        if (ev == INGAME_NONE && (keys & WINDOW_KEY_BACK)) ev = ingame_input(INGAME_BACK, key, sizeof key, value, sizeof value);
    }
    if (ev == INGAME_QUIT) {
        printf("[nativetm] menu: back to the launcher\n");
        stop(0);
    }
    if (ev == INGAME_CLOSED) {
        /* Closed by Escape or Start and Select: back out of the menu's pages. */
        while (ingame_is_open()) ingame_input(INGAME_BACK, key, sizeof key, value, sizeof value);
        window_set_overlay(NULL, 0, 0);
        s_menu_drawn = ~0u;
        printf("[nativetm] menu: closed at frame %ld\n", s_frame);
        fflush(stdout);
        return 1;
    }
    show_menu();
    return 0;
}

static void ingame_frame(void) {
    const uint16_t held = s_have_input ? input_script_buttons(&s_input, 0, (uint32_t)s_input_tick) : s_local_pad;
    const int keys = s_window_open ? window_menu_keys() : 0;
    if (!ingame_is_open()) {
        const int both = (held & RT_PAD_START) && (held & RT_PAD_SELECT);
        const int combo = both && !((s_menu_held & RT_PAD_START) && (s_menu_held & RT_PAD_SELECT));
        s_menu_held = held;
        if (!both) s_menu_combo = 0;
        if (!combo && !(keys & WINDOW_KEY_MENU)) {
            if (s_menu_combo) {
                /* Start and Select that opened or closed the menu stay away from the game. */
                RtPad p = s_pad[0];
                p.buttons &= (uint16_t)~(RT_PAD_START | RT_PAD_SELECT);
                give_pad(0, &p);
            }
            return;
        }
        s_menu_combo = combo;
        ingame_open();
        printf("[nativetm] menu: open at frame %ld, %s\n", s_frame, s_online ? "the match goes on" : "the game waits");
        fflush(stdout);
        show_menu();
        if (s_online) {
            /* Start and Select that opened it never reach the match. */
            RtPad p = s_pad[0];
            p.buttons = 0;
            give_pad(0, &p);
            s_local_pad = 0;
            return;
        }
        /* Offline the game waits here until the menu closes. */
        if (s_window_open) {
            window_pause_sound(1);
            window_rumble(0, 0, 0);
            window_rumble(1, 0, 0);
        }
        for (;;) {
            ++s_input_tick;
            if (s_window_open && window_poll()) {
                printf("[nativetm] window closed\n");
                stop(0);
            }
            if (s_have_input && s_frame_limit > 0 && s_input_tick >= s_frame_limit) {
                printf("[nativetm] stopped after %ld frames, with the menu open\n", s_frame);
                stop(0);
            }
            const int k = s_window_open ? window_menu_keys() : 0;
            if (menu_tick(menu_buttons(), k)) break;
            if (s_window_open) {
                window_redraw();
                if (!s_have_input) window_wait_frame(16666667ull);
            }
        }
        if (s_window_open) window_pause_sound(0);
        RtPad p = s_pad[0];
        p.buttons &= (uint16_t)~(RT_PAD_START | RT_PAD_SELECT);
        give_pad(0, &p);
        return;
    }
    /* Online: the menu takes this player's buttons while it is open. */
    menu_tick(held, keys);
    RtPad p = s_pad[0];
    p.buttons = 0;
    give_pad(0, &p);
    s_local_pad = 0;
}
#endif

static void on_frame(void) {
    show_vblank();
    ++s_frame;
    ++s_input_tick;
    if (s_hardware) replace_lost_renderer();
    count_update();
    gpu_predict_vblank();
    /* While the menus go by themselves they go as fast as they can, silent
       and with only a glimpse of the picture. */
    const int skipping = s_have_menu && menu_script_busy(&s_menu);
    (void)skipping;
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
        if (s_window_open && !skipping) window_audio_push(audio, (int)got);
#endif
    }
#ifdef NATIVETM_HAVE_WINDOW
    if (s_window_open && s_late_input) window_frame_done();
    if (s_window_open) {
        float at[PICTURES_MAX] = {0};
        const int pictures = skipping ? s_frame % 10 == 0 : pacer_pictures((uint64_t)s_frame, s_picture_hz, at);
        for (int k = 0; k < pictures; ++k) {
            if (s_frame_limit_on && !skipping && window_skip_picture(1000000000ull / (uint64_t)s_picture_hz)) continue;
            /* Picture k: the last two game frames blended at its moment, or
               the newest frame as it is. */
            const float t = gpu_predict_enabled() && !skipping ? gpu_predict_at(at[k]) : -1.0f;
            int ahead = gpu_predict_begin(t) == 0;
            int w = 0, h = 0;
            int bytes = 3;
            GpuShown shown;
            const int direct = picture_on_card(&shown);
            const uint8_t* picture = direct ? NULL : window_frame(&w, &h, &bytes);
            if (ahead) gpu_predict_end();
            if (s_frame_limit_on && !skipping) window_wait_frame(1000000000ull / (uint64_t)s_picture_hz);
            if (direct) {
                const int drew = window_present_shared(shown.image, shown.w, shown.h, shown.serial) == 0;
#ifdef NATIVETM_HAVE_D3D12
                if (drew && s_show == dx_renderer_show) dx_renderer_window_drew(gpu_backend());
#endif
                (void)drew;
            } else if (picture) {
                window_present(picture, w, h, bytes);
            }
        }
        if (!pictures && s_frame_limit_on && !skipping) window_wait_until(pacer_early_ns((uint64_t)s_frame, s_picture_hz));
        /* Online play waits on the other player each frame, and an input
           script sets the pads itself: reading late gains nothing there. */
        if (s_late_input && !s_online && !s_have_input && !skipping) window_wait_for_input(pacer_early_ns((uint64_t)s_frame + 1, s_picture_hz));
        if (window_poll()) {
            printf("[nativetm] window closed\n");
            stop(0);
        }
        WindowPad pads[2];
        window_pads(pads);
        s_local_pad = pads[0].connected ? pads[0].buttons : 0;
        for (int i = 0; i < 2; ++i) {
            RtPad p = {pads[i].connected, pads[i].buttons, pads[i].rx, pads[i].ry, pads[i].lx, pads[i].ly};
            give_pad(i, &p);
        }
    }
#endif
    if (s_have_input) {
        /* A script drives both pads (overriding the window's) from this frame on. */
        for (int i = 0; i < 2; ++i) {
            RtPad p = {1, input_script_buttons(&s_input, i, (uint32_t)s_input_tick), 0x80, 0x80, 0x80, 0x80};
            give_pad(i, &p);
        }
    }
#ifdef NATIVETM_HAVE_WINDOW
    ingame_frame();
    if (s_window_open && s_vibration) {
        /* Each controller shakes as the game drives its port: online this
           player's controller is the port they play on. */
        for (int pad = 0; pad < 2; ++pad) {
            const int port = s_online ? (pad == 0 ? s_online - 1 : -1) : pad;
            uint8_t small_motor = 0, large_motor = 0;
            if (port >= 0) rt_pad_rumble(port, &small_motor, &large_motor);
            window_rumble(pad, small_motor, large_motor);
        }
    }
#endif
    if (s_online) online_frame();
    menu_frame();
    own_view_frame();
    const int verdict = rt_result_settle(rt_result_poll());
    if (!s_result && (s_result = verdict) != RT_RESULT_NONE) {
        /* Tests: a copy whose reader disagrees with the other's. */
        const char* flip = getenv("NATIVETM_TEST_FLIP_RESULT");
        if (flip && *flip && strcmp(flip, "0") != 0) s_result = 3 - s_result;
        printf("[nativetm] result: controller %d won (frame %ld)\n", s_result, s_frame);
        fflush(stdout);
        if (s_result_file) {
            FILE* f = fopen(s_result_file, "w");
            if (f) {
                fprintf(f, "%d\n", s_result);
                fclose(f);
            }
        }
        if (s_exit_on_result) stop(0);
    }
    if (s_hash_every > 0 && s_frame % s_hash_every == 0)
        printf("[hash] %ld %016llx\n", s_frame, (unsigned long long)rt_state_hash());
    if (s_dump_ram_dir && s_frame % s_dump_every == 0) {
        char path[4200];
        snprintf(path, sizeof(path), "%s/ram_%04ld.bin", s_dump_ram_dir, s_frame);
        FILE* f = fopen(path, "wb");
        if (!f || fwrite(mem_ram(), 1, mem_ram_size(), f) != mem_ram_size())
            fprintf(stderr, "[nativetm] cannot write %s\n", path);
        if (f) fclose(f);
    }
    if (s_dump_dir && s_frame % s_dump_every == 0) {
        /* Hardware renderers keep VRAM on the card: bring the shown area back
           to the 1x copy first. */
        GpuDisplay d = shown_display();
        gpu_sync_vram(d.x, d.y, d.depth24 ? (d.width * 3 + 1) / 2 : d.width, d.height);
        int w = 0, h = 0;
        char path[4200];
        snprintf(path, sizeof(path), "%s/frame_%04ld.bmp", s_dump_dir, s_frame);
        int bad = gpu_frame_rgb_area(d, s_rgb, &w, &h) != 0;
        if (!bad && s_view_up && !d.depth24 && d.enabled) double_half(s_rgb, &w, &h, s_view_split);
        if (bad || bmp_write(path, s_rgb, w, h) != 0)
            fprintf(stderr, "[nativetm] cannot write %s\n", path);
    }
    if (s_frame_limit > 0 && s_frame >= s_frame_limit) {
#ifdef NATIVETM_HAVE_WINDOW
        if (s_window_open) printf("[nativetm] %ld frames in %.3f s\n", s_frame, window_seconds());
#endif
        print_updates();
        printf("[nativetm] stopped after %ld frames\n", s_frame);
        stop(0);
    }
#ifdef NATIVETM_HAVE_WINDOW
    /* The game runs its next frame from here. */
    if (s_window_open && s_late_input) window_frame_started();
#endif
}

static int usage(const char* prog) {
    fprintf(stderr,
            "usage: %s [--headless] [--fullscreen] [--filter nearest|bilinear] [--screenshot FILE]\n"
            "       [--frames N] [--dump DIR] [--dump-ram DIR] [--file-mods DIR] [--stats FILE] [--vehicle WHO=DIR] [--dump-every N] [--hash-every N]\n"
            "       [--renderer dx12|vulkan|software] [--scale 1-8]\n"
            "       [--true-colour on|off] [--precise-vertices on|off] [--true-textures on|off] [--smooth-textures on|off]\n"
            "       [--anti-aliasing on|off] [--texture-pack DIR] [--dump-textures DIR] [--volume N] [--music N] [--effects N] [--vibration on|off]\n"
           "       [--deadzone N] [--keys TEXT] [--pad-buttons TEXT]\n"
            "       [--game-logic original|60]\n"
            "       [--memcard1 FILE|none] [--memcard2 FILE|none] [--dump-audio FILE]\n"
            "       [--frame-limit on|off] [--smoothing blend|off] [--refresh-rate HZ] [--vsync on|off]\n"
            "       [--late-input on|off]\n"
            "       [--input FILE] [--widescreen on|off]\n"
            "       [--cpu-speed 1-8] [--net-host [PORT] | --net-join HOST:PORT] [--net-delay 0-8]\n"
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

static void log_file_mod(const char* line) { printf("[nativetm] %s\n", line); }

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

/* Tells the renderer in use how much to shrink the shown picture by. The
   Direct3D 12 renderer moves to the window's device after it is made, so
   this is done just before each picture. */
static void supersample_on(GpuBackend* b) {
#ifdef NATIVETM_HAVE_VULKAN
    if (strcmp(s_renderer_name, "vulkan") == 0) vk_renderer_set_supersample(b, s_supersample);
#endif
#ifdef NATIVETM_HAVE_D3D12
    if (strcmp(s_renderer_name, "dx12") == 0) dx_renderer_set_supersample(b, s_supersample);
#endif
    (void)b;
}

/* Creates the chosen renderer, or prints why it cannot and returns NULL. */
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

/* Reads the shown picture at full resolution from the renderer in use. */
static void use_scaled_reads(int scale) {
    s_scale = scale;
    s_read_scaled = NULL;
#ifdef NATIVETM_HAVE_VULKAN
    if (strcmp(s_renderer_name, "vulkan") == 0) s_read_scaled = vk_renderer_read_picture;
#endif
#ifdef NATIVETM_HAVE_D3D12
    if (strcmp(s_renderer_name, "dx12") == 0) s_read_scaled = dx_renderer_read_picture;
#endif
}

/* Tests: lose the graphics card after so many submits. */
static void lose_for_test(GpuBackend* backend) {
    const char* lose = getenv("NATIVETM_TEST_LOSE_GPU");
    if (!lose || !s_hardware) return;
#ifdef NATIVETM_HAVE_VULKAN
    if (strcmp(s_renderer_name, "vulkan") == 0) vk_renderer_lose_after(backend, atoi(lose));
#endif
#ifdef NATIVETM_HAVE_D3D12
    if (strcmp(s_renderer_name, "dx12") == 0) dx_renderer_lose_after(backend, atoi(lose));
#endif
    (void)backend;
}

#ifdef NATIVETM_HAVE_WINDOW
/* What the window could share with the renderer in use. */
static void offer_device(WindowDevice* share) {
#ifdef NATIVETM_HAVE_VULKAN
#ifndef __APPLE__ /* Vulkan goes through MoltenVK there: not tried yet */
    VkSharedDevice v;
    if (strcmp(s_renderer_name, "vulkan") == 0 && vk_renderer_shared_device(gpu_backend(), &v) == 0) {
        share->kind = WINDOW_SHARES_VULKAN;
        share->instance = v.instance;
        share->physical = v.physical;
        share->device = v.device;
        share->queue_family = v.queue_family;
    }
#endif
#endif
#ifdef NATIVETM_HAVE_D3D12
    if (strcmp(s_renderer_name, "dx12") == 0) share->kind = WINDOW_SHARES_D3D12;
#endif
    (void)share;
}

static void use_shared_device(const WindowDevice* share, int scale, int true_colour) {
#ifdef NATIVETM_HAVE_VULKAN
    if (share->kind == WINDOW_SHARES_VULKAN) s_show = vk_renderer_show;
#endif
#ifdef NATIVETM_HAVE_D3D12
    if (share->kind == WINDOW_SHARES_D3D12) {
        /* Direct3D 12 works the other way round: the window made the device,
           and the renderer moves over to it. */
        GpuBackend* old = gpu_backend();
        GpuBackend* moved = dx_renderer_create_on(share->device, share->queue, gpu_vram(), scale, true_colour);
        if (moved) {
            gpu_replace_backend(moved);
            dx_renderer_destroy(old);
            s_show = dx_renderer_show;
            lose_for_test(moved);
        } else {
            window_stop_sharing();
        }
    }
#endif
    (void)share;
    (void)scale;
    (void)true_colour;
}
#endif

/* A driver reset or update takes the graphics card away for a moment: start
   the renderer again, or carry on with the software one if it stays away. */
static int s_scale_asked = 1, s_true_colour_asked;
static void replace_lost_renderer(void) {
    GpuBackend* old = gpu_backend();
    const char* name = s_renderer_name;
    int lost = 0;
    static int times;
#ifdef NATIVETM_HAVE_VULKAN
    if (strcmp(name, "vulkan") == 0) lost = vk_renderer_lost(old);
#endif
#ifdef NATIVETM_HAVE_D3D12
    if (strcmp(name, "dx12") == 0) lost = dx_renderer_lost(old);
#endif
    if (!lost) return;
    printf("[nativetm] the graphics card stopped answering (frame %ld): starting the renderer again\n", s_frame);
    gpu_replace_backend(soft_renderer_create(gpu_vram()));
#ifdef NATIVETM_HAVE_WINDOW
    /* The window's own drawing went with it; from here on it uses its own. */
    if (s_show) window_stop_sharing();
    s_show = NULL;
#endif
#ifdef NATIVETM_HAVE_VULKAN
    if (strcmp(name, "vulkan") == 0) vk_renderer_destroy(old);
#endif
#ifdef NATIVETM_HAVE_D3D12
    if (strcmp(name, "dx12") == 0) dx_renderer_destroy(old);
#endif
    /* Three times and it is not going to get better. */
    GpuBackend* again = ++times <= 3 ? make_renderer(name, s_scale_asked, s_true_colour_asked) : NULL;
    if (again) {
        gpu_replace_backend(again);
    } else {
        s_hardware = 0;
        s_renderer_name = "software";
        gpu_set_precise_lookup(NULL);
        gpu_predict_enable(0);
        printf("[nativetm] carrying on with the software renderer\n");
    }
    if (s_window_open) use_scaled_reads(s_scale_asked);
    fflush(stdout);
}

static void log_stat(const char* line) { printf("[nativetm] stats: %s\n", line); }

static void use_stats(const RecompStat* stats, uint32_t count, const char* path, PsxDisc* disc) {
    if (count == 0) {
        printf("[nativetm] stats: this game has none to change yet\n");
        return;
    }
    stats = stats_read_originals(stats, count, disc, log_stat);
    if (stats_write_new(stats, count, path)) {
        printf("[nativetm] stats: wrote %s with the game's own numbers\n", path);
        return;
    }
    if (s_online) {
        printf("[nativetm] online: stats mods are off; matches use the original numbers\n");
        return;
    }
    stats_load(stats, count, path, log_stat);
    stats_apply_memory();
    stats_apply_disc(disc);
}

#ifdef NATIVETM_PLAYER
/* The player loads the game's code from a plugin (src/plugin) and calls this. */
#include "plugin_host.h"
#define GAME_ENTRY_PC plugin_entry_pc()
#define GAME_CPU_SPEED plugin_cpu_speed()
#define GAME_RESULT_READER plugin_result_reader()
#define GAME_ONLINE_VIEW plugin_online_view()
#define GAME_SHOW plugin_show()
#define GAME_STATS plugin_stats()
#define GAME_CODE_MODS plugin_code_mods()
#define GAME_STAT_COUNT plugin_stat_count()
int nativetm_main(int argc, char** argv) {
#else
#define GAME_ENTRY_PC recomp_entry_pc
#define GAME_CPU_SPEED recomp_cpu_speed
#define GAME_RESULT_READER (&recomp_result)
#define GAME_ONLINE_VIEW (&recomp_online)
#define GAME_SHOW (&recomp_show)
#define GAME_STATS recomp_stats
#define GAME_CODE_MODS recomp_code_mods
#define GAME_STAT_COUNT recomp_stat_count
int main(int argc, char** argv) {
#endif
    {
        const int online_rc = online_cli(argc, argv);
        if (online_rc >= 0) return online_rc;
    }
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
    int scale = 4, true_colour = -1, renderer_chosen = 0, precise = -1, true_textures = 1, game_logic = 0;
    int smooth_textures = 0, anti_aliasing = 0;
    const char* texture_pack = NULL;
    int volume = 100;
    int music = 100, effects = 100;
    int vibration = 1;
    int deadzone = 0;
    const char* keys_text = NULL;
    const char* pad_text = NULL;
    const char* dump_textures = NULL;
    const char* memcards[2] = {"memcard1.mcd", "memcard2.mcd"};
    int headless = 0, fullscreen = 0, filter_linear = 0;
    const char* screenshot = NULL;
    int widescreen = 0;
    int cpu_speed = 0; /* 0: the game's own default, else 4 */
    char net_host[256] = "";
    uint16_t net_port = NET_DEFAULT_PORT;
    int net_delay = 2;
    const char* audio_path = NULL;
    const char* menu_text = NULL;
    unsigned long menu_level = 0;
    const char* file_mods = NULL;
    const char* stats_file = NULL;
    int vehicles = 0;
    int frame_limit = 1;
    int smoothing = 0; /* blended in-between pictures (window only) */
    int refresh_hz = 0; /* 0: ask the screen */
    int vsync = 0;
    int late_input = 1; /* read the controllers just in time (window only) */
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
        } else if (strcmp(a, "--smoothing") == 0 && i + 1 < argc) {
            const char* v = argv[++i];
            if (strcmp(v, "blend") == 0) smoothing = 1;
            else if (strcmp(v, "off") == 0) smoothing = 0;
            else {
                fprintf(stderr, "[nativetm] --smoothing takes blend or off, not %s\n", v);
                return 2;
            }
        } else if (strcmp(a, "--late-input") == 0 && i + 1 < argc) {
            const char* v = argv[++i];
            if (strcmp(v, "on") == 0) late_input = 1;
            else if (strcmp(v, "off") == 0) late_input = 0;
            else {
                fprintf(stderr, "[nativetm] --late-input takes on or off, not %s\n", v);
                return 2;
            }
        } else if (strcmp(a, "--vsync") == 0 && i + 1 < argc) {
            const char* v = argv[++i];
            if (strcmp(v, "on") != 0 && strcmp(v, "off") != 0) {
                fprintf(stderr, "[nativetm] --vsync takes on or off, not %s\n", v);
                return 1;
            }
            vsync = strcmp(v, "on") == 0;
        } else if (strcmp(a, "--refresh-rate") == 0 && i + 1 < argc) {
            char* end = NULL;
            refresh_hz = (int)strtol(argv[++i], &end, 10);
            if (!end || *end || refresh_hz < 30 || refresh_hz > 500) {
                fprintf(stderr, "[nativetm] --refresh-rate needs a rate from 30 to 500 Hz\n");
                return 2;
            }
        } else if (strcmp(a, "--dump-audio") == 0 && i + 1 < argc) {
            audio_path = argv[++i];
        } else if (strcmp(a, "--own-view") == 0 && i + 1 < argc) {
            const char* v = argv[++i];
            if (strcmp(v, "1") != 0 && strcmp(v, "2") != 0) {
                fprintf(stderr, "[nativetm] --own-view takes 1 or 2, not %s\n", v);
                return 2;
            }
            s_own_view = v[0] - '0';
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
        } else if (strcmp(a, "--net-host") == 0) {
            s_online = 1;
            net_port = NET_DEFAULT_PORT;
            if (i + 1 < argc && argv[i + 1][0] >= '0' && argv[i + 1][0] <= '9') {
                char* end;
                long n = strtol(argv[++i], &end, 10);
                if (*end || n < 1 || n > 65535) {
                    fprintf(stderr, "[nativetm] --net-host takes a UDP port, 1 to 65535\n");
                    return 2;
                }
                net_port = (uint16_t)n;
            }
        } else if (strcmp(a, "--net-join") == 0 && i + 1 < argc) {
            const char* v = argv[++i];
            const char* colon = strrchr(v, ':');
            char* end = NULL;
            long n = colon ? strtol(colon + 1, &end, 10) : 0;
            if (!colon || colon == v || (size_t)(colon - v) >= sizeof net_host || !end || *end || n < 1 || n > 65535) {
                fprintf(stderr, "[nativetm] --net-join takes HOST:PORT, not %s\n", v);
                return 2;
            }
            memcpy(net_host, v, (size_t)(colon - v));
            net_host[colon - v] = 0;
            net_port = (uint16_t)n;
            s_online = 2;
        } else if (strcmp(a, "--exit-on-result") == 0) {
            s_exit_on_result = 1;
        } else if (strcmp(a, "--result-file") == 0 && i + 1 < argc) {
            s_result_file = argv[++i];
        } else if (strcmp(a, "--net-delay") == 0 && i + 1 < argc) {
            char* end;
            long n = strtol(argv[++i], &end, 10);
            if (*end || n < 0 || n > NET_MAX_DELAY) {
                fprintf(stderr, "[nativetm] --net-delay takes 0 to 8\n");
                return 2;
            }
            net_delay = (int)n;
        } else if (strcmp(a, "--online-vehicles") == 0 && i + 1 < argc) {
            const char* v = argv[++i];
            if (strcmp(v, "on") != 0 && strcmp(v, "off") != 0) {
                fprintf(stderr, "[nativetm] --online-vehicles takes on or off\n");
                return 2;
            }
            s_bring_vehicles = strcmp(v, "on") == 0;
        } else if (strcmp(a, "--file-mods") == 0 && i + 1 < argc) {
            file_mods = argv[++i];
        } else if (strcmp(a, "--vehicle") == 0 && i + 1 < argc) {
            char err[1200];
            if (imports_add(argv[++i], err, sizeof(err)) != 0) {
                fprintf(stderr, "[nativetm] %s\n", err);
                return 2;
            }
            vehicles = 1;
        } else if (strcmp(a, "--stats") == 0 && i + 1 < argc) {
            stats_file = argv[++i];
        } else if (strcmp(a, "--menu") == 0 && i + 1 < argc) {
            menu_text = argv[++i];
        } else if (strcmp(a, "--menu-check") == 0 && i + 1 < argc) {
            s_menu_check = strtol(argv[++i], NULL, 10);
        } else if (strcmp(a, "--level") == 0 && i + 1 < argc) {
            menu_level = strtoul(argv[++i], NULL, 10);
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
        } else if (strcmp(a, "--dump-ram") == 0 && i + 1 < argc) {
            s_dump_ram_dir = argv[++i];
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
        } else if (strcmp(a, "--game-logic") == 0 && i + 1 < argc) {
            const char* v = argv[++i];
            if (strcmp(v, "original") == 0) game_logic = 0;
            else if (strcmp(v, "60") == 0) game_logic = 60;
            else {
                fprintf(stderr, "[nativetm] --game-logic needs original or 60\n");
                return 1;
            }
        } else if (strcmp(a, "--anti-aliasing") == 0 && i + 1 < argc) {
            const char* v = argv[++i];
            if (strcmp(v, "on") == 0) anti_aliasing = 1;
            else if (strcmp(v, "off") == 0) anti_aliasing = 0;
            else {
                fprintf(stderr, "[nativetm] --anti-aliasing needs on or off\n");
                return 1;
            }
        } else if (strcmp(a, "--keys") == 0 && i + 1 < argc) {
            keys_text = argv[++i];
        } else if (strcmp(a, "--pad-buttons") == 0 && i + 1 < argc) {
            pad_text = argv[++i];
        } else if (strcmp(a, "--deadzone") == 0 && i + 1 < argc) {
            char* end = NULL;
            deadzone = (int)strtol(argv[++i], &end, 10);
            if (!end || *end || deadzone < 0 || deadzone > 50) {
                fprintf(stderr, "[nativetm] --deadzone needs a percent from 0 to 50\n");
                return 1;
            }
        } else if (strcmp(a, "--vibration") == 0 && i + 1 < argc) {
            const char* v = argv[++i];
            if (strcmp(v, "on") == 0) vibration = 1;
            else if (strcmp(v, "off") == 0) vibration = 0;
            else {
                fprintf(stderr, "[nativetm] --vibration needs on or off\n");
                return 1;
            }
        } else if (strcmp(a, "--settings-out") == 0 && i + 1 < argc) {
            s_settings_out = argv[++i];
        } else if (strcmp(a, "--volume") == 0 && i + 1 < argc) {
            volume = (int)strtol(argv[++i], NULL, 10);
            if (volume < 0 || volume > 100) {
                fprintf(stderr, "[nativetm] --volume needs 0 to 100\n");
                return 1;
            }
        } else if ((strcmp(a, "--music") == 0 || strcmp(a, "--effects") == 0) && i + 1 < argc) {
            const int v = (int)strtol(argv[++i], NULL, 10);
            if (v < 0 || v > 100) {
                fprintf(stderr, "[nativetm] %s needs 0 to 100\n", a);
                return 1;
            }
            if (a[2] == 'm') music = v;
            else effects = v;
        } else if (strcmp(a, "--texture-pack") == 0 && i + 1 < argc) {
            texture_pack = argv[++i];
        } else if (strcmp(a, "--dump-textures") == 0 && i + 1 < argc) {
            dump_textures = argv[++i];
        } else if (strcmp(a, "--smooth-textures") == 0 && i + 1 < argc) {
            const char* v = argv[++i];
            if (strcmp(v, "on") == 0) smooth_textures = 1;
            else if (strcmp(v, "off") == 0) smooth_textures = 0;
            else {
                fprintf(stderr, "[nativetm] --smooth-textures needs on or off\n");
                return 1;
            }
        } else if (strcmp(a, "--true-textures") == 0 && i + 1 < argc) {
            const char* v = argv[++i];
            if (strcmp(v, "on") == 0) true_textures = 1;
            else if (strcmp(v, "off") == 0) true_textures = 0;
            else {
                fprintf(stderr, "[nativetm] --true-textures needs on or off\n");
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
    if (s_dump_ram_dir && make_dirs(s_dump_ram_dir) != 0) {
        fprintf(stderr, "[nativetm] cannot create %s\n", s_dump_ram_dir);
        return 1;
    }
    if (s_dump_dir && make_dirs(s_dump_dir) != 0) {
        fprintf(stderr, "[nativetm] cannot create %s\n", s_dump_dir);
        return 1;
    }
    if (menu_text) {
        char err[300];
        if (menu_level > 99 || !menu_script_parse(menu_text, (uint32_t)menu_level, &s_menu, err, sizeof err)) {
            fprintf(stderr, "[nativetm] %s\n", menu_level > 99 ? "--level is too high" : err);
            return 2;
        }
        if (s_menu_check > 0) s_menu.pick_frames = 60; /* no players: take the cars shown */
        s_have_menu = 1;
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
        if (file_mods && s_online)
            printf("[nativetm] online: file mods are off; matches use the original game\n");
        else if (file_mods)
            psx_disc_replace_files(disc, file_mods, log_file_mod);
        if (vehicles && !s_online) imports_use_disc(disc);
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
        if (exe) psx_disc_fix_file_table(disc, exe, size);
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
    s_program = program_hash(exe, size);
    if (s_online && GAME_CODE_MODS > 0) {
        fprintf(stderr, "[nativetm] online: this copy of the game has code mods built in; "
                        "matches use the original game, so build it without them\n");
        return 1;
    }
    if (s_online) {
        if (vehicles) { /* only what both players agree on */
            imports_clear();
            mem_use_imports(0);
        }
        int rc = online_connect(net_host, net_port);
        if (rc == 0) rc = online_bring_vehicles(disc, exe, size);
        if (rc != 0) return rc;
    }
    CPUContext ctx;
    memset(&ctx, 0, sizeof(ctx));
    mem_reset();
    if (mem_load_exe(exe, size, &ctx) != 0) {
        fprintf(stderr, "[nativetm] %s is not a PS-X EXE\n", exe_path);
        return 1;
    }
    free(exe);
    imports_use_stats(GAME_STATS, GAME_STAT_COUNT);
    show_place(GAME_SHOW);
    if (stats_file) use_stats(GAME_STATS, GAME_STAT_COUNT, stats_file, disc);
    cdrom_insert(disc);
    if (s_online) {
        if (strcmp(memcards[0], "memcard1.mcd") != 0 || strcmp(memcards[1], "memcard2.mcd") != 0)
            printf("[nativetm] online: using fresh memory cards, not --memcard1/--memcard2\n");
        online_cards(memcards);
        if (cpu_speed != 0) printf("[nativetm] online: using the game's own cpu speed, not --cpu-speed\n");
        cpu_speed = 0;
        if (widescreen) printf("[nativetm] online: widescreen is off, so both games see the same 3D maths\n");
        widescreen = 0;
        const char* trace = getenv("NATIVETM_NET_TRACE");
        s_net_trace = trace && *trace && strcmp(trace, "0") != 0;
        const char* poke = getenv("NATIVETM_NET_TEST_POKE");
        if (poke && *poke) s_net_poke = atol(poke);
    }
    for (int i = 0; i < 2; ++i) {
        const char* card = strcmp(memcards[i], "none") == 0 ? NULL : memcards[i];
        if (rt_memcard_attach(i, card) != 0) card = NULL;
        printf("[nativetm] memory card %d: %s\n", i + 1, card ? card : "none");
    }
    if (true_colour < 0) true_colour = scale > 1;
    if (anti_aliasing && scale <= 4) {
        scale *= 2;
        s_supersample = 2;
        printf("[nativetm] anti-aliasing: drawn at %dx, each pixel shown the average of four\n", scale);
    } else if (anti_aliasing) {
        printf("[nativetm] anti-aliasing works up to a resolution of 4x, so it is off at %dx\n", scale);
    }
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
    s_scale_asked = scale;
    s_true_colour_asked = true_colour;
    gpu_init(backend);
    lose_for_test(backend);
    rt_precise_reset();
    if (precise > 0 && !s_hardware) {
        printf("[nativetm] precise vertices need a hardware renderer; drawing on whole pixels\n");
        precise = 0;
    }
    if (precise < 0) precise = s_hardware && scale > 1;
    gpu_set_precise_lookup(precise ? rt_precise_lookup : NULL);
    gpu_set_copied_lookup(rt_vertex_from_gte, rt_copied_lookup, rt_vertex_middle);
    printf("[nativetm] precise vertices %s\n", precise ? "on" : "off");
    gpu_set_true_textures(true_textures);
    gpu_set_smooth_textures(smooth_textures);
    if (smooth_textures) printf("[nativetm] smooth textures on (Direct3D 12 and Vulkan)\n");
    window_set_volume(volume);
    if (volume != 100) printf("[nativetm] volume %d%%\n", volume);
    s_music = music;
    s_effects = effects;
    rt_audio_mix(music, effects);
    if (music != 100 || effects != 100) printf("[nativetm] music %d%%, effects %d%%\n", music, effects);
    s_vibration = vibration;
    window_set_deadzone(deadzone);
    if (keys_text || pad_text) {
        PadBindings b;
        pad_bindings_default(&b);
        if ((keys_text && pad_bindings_parse_keys(&b, keys_text) != 0) ||
            (pad_text && pad_bindings_parse_pad(&b, pad_text) != 0)) {
            fprintf(stderr, "[nativetm] --keys and --pad-buttons need text like \"cross=29 circle=27\"\n");
            return 1;
        }
        window_set_bindings(&b);
        printf("[nativetm] controls remapped\n");
    }
    if (deadzone) printf("[nativetm] stick deadzone %d%%\n", deadzone);
    if (!vibration) printf("[nativetm] vibration off\n");
    if (texture_pack) {
        const int n = texpack_open(texture_pack);
        if (n < 0)
            printf("[nativetm] texture pack: can't read %s\n", texture_pack);
        else
            printf("[nativetm] texture pack: %d textures from %s (drawn by Direct3D 12 and Vulkan)\n", n, texture_pack);
    }
    if (dump_textures) {
        texdump_set_dir(dump_textures);
        printf("[nativetm] dumping textures to %s\n", dump_textures);
    }
    if (smoothing && headless) printf("[nativetm] frame blending: window only, so it is off here\n");
    if (true_textures) gpu_set_point_lookup(rt_point_lookup);
    printf("[nativetm] true textures %s\n", true_textures ? "on" : "off");
    /* Both players of an online match must run the same logic, so it keeps
       the game's own pace there. */
    if (s_online && game_logic) {
        printf("[nativetm] game logic: online matches use the original pace\n");
        game_logic = 0;
    }
    rt_set_logic_rate((uint32_t)game_logic);
    if (game_logic) printf("[nativetm] game logic %d updates a second\n", game_logic);
    else printf("[nativetm] game logic at the original pace\n");
    gte_set_widescreen(widescreen);
    gpu_set_widescreen_2d(widescreen ? rt_vertex_from_gte : NULL);
    printf("[nativetm] widescreen %s\n", widescreen ? "on (16:9)" : "off");
    /* At 60 the game does three updates' work in the time of one, so unless
       a speed was chosen it gets 8x the CPU: at the usual speed busy moments
       (firing, explosions) don't fit and it drops to 30 for a while. */
    if (cpu_speed == 0 && game_logic) cpu_speed = 8 * game_logic / 60;
    if (cpu_speed == 0) cpu_speed = GAME_CPU_SPEED >= 1 && GAME_CPU_SPEED <= 8 ? (int)GAME_CPU_SPEED : 4;
    rt_set_cpu_speed(cpu_speed);
    printf("[nativetm] cpu speed %dx\n", cpu_speed);
    rt_set_context(&ctx);
    rt_frame_hook = on_frame;
    rt_result_set_reader(GAME_RESULT_READER);
    s_view = GAME_ONLINE_VIEW;
    if (s_online) s_own_view = s_online;
    if (s_own_view && (s_view->split != 1 && s_view->split != 2)) {
        printf("[nativetm] own view: this game has no split view\n");
        s_own_view = 0;
    }
    if (s_online) {
        int rc = online_start(net_delay);
        if (rc != 0) return rc;
    }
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
    {
        /* The in-game menu starts from the settings this game was started with. */
        char num[16];
        ingame_start(s_online != 0);
        snprintf(num, sizeof num, "%d", scale);
        ingame_set("scale", num);
        ingame_set("anti-aliasing", anti_aliasing ? "on" : "off");
        ingame_set("look", !true_textures && precise == 0 ? "playstation" : smooth_textures ? "smooth" : "modern");
        ingame_set("widescreen", widescreen ? "on" : "off");
        ingame_set("filter", filter_linear ? "bilinear" : "nearest");
        ingame_set("fullscreen", fullscreen ? "on" : "off");
        ingame_set("vsync", vsync ? "on" : "off");
        ingame_set("smoothing", smoothing ? "blend" : "off");
        snprintf(num, sizeof num, "%d", volume);
        ingame_set("volume", num);
        snprintf(num, sizeof num, "%d", music);
        ingame_set("music", num);
        snprintf(num, sizeof num, "%d", effects);
        ingame_set("effects", num);
        if (keys_text) ingame_set("keys", keys_text);
        if (pad_text) ingame_set("pad-buttons", pad_text);
        s_refresh_asked = refresh_hz;
    }
    if (!headless) {
        window_set_widescreen(widescreen);
        WindowDevice share = {0};
        const char* apart = getenv("NATIVETM_NO_SHARING"); /* to rule it out when pictures go wrong */
        if (!(apart && *apart && strcmp(apart, "0") != 0)) offer_device(&share);
        if (window_open(fullscreen, filter_linear, &share) != 0) return 1;
        use_shared_device(&share, scale, true_colour);
        printf("[nativetm] pictures go %s\n", s_show ? "straight from the graphics card to the window" : "to the window through memory");
        s_window_open = 1;
        window_set_vsync(vsync);
        s_frame_limit_on = frame_limit;
        if (smoothing && frame_limit) {
            /* Pictures per console refresh: as many as the screen shows. */
            int hz = refresh_hz ? refresh_hz : window_refresh_hz();
            if (!refresh_hz && hz > 240) hz = 240;
            if (hz >= 57 && hz <= 60) hz = 60; /* 59.94 and the like */
            s_picture_hz = hz;
            gpu_set_point_lookup(rt_point_lookup);
            gpu_predict_enable(1);
            printf("[nativetm] frame blending: %d pictures a second, one game step behind\n", hz);
        }
        s_late_input = late_input && frame_limit;
        s_screenshot = screenshot;
        use_scaled_reads(scale);
    }
#else
    (void)fullscreen;
    (void)filter_linear;
    (void)screenshot;
    (void)frame_limit;
    (void)smoothing;
    (void)refresh_hz;
    (void)late_input;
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
