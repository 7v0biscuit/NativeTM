/* The game window, through SDL3: each frame arrives as RGB pixels and is drawn
   by SDL's renderer into the 4:3 picture rectangle. */
#include "audio_sync.h"
#include "frame_stats.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "frame.h"
#include "pacer.h"
#include "pad_map.h"
#include "window.h"

static int s_widescreen;
void window_set_widescreen(int on) { s_widescreen = on != 0; }

static SDL_Window* s_window;
static SDL_Renderer* s_renderer;
static SDL_Texture* s_texture;
static int s_tex_w, s_tex_h, s_linear;
static int s_tex_bytes;
static SDL_Gamepad* s_gamepads[2];
static SDL_AudioStream* s_audio;
static FramePacer s_pacer;
static uint64_t s_opened_ns;

#define AUDIO_RATE 44100
#define AUDIO_TARGET_FRAMES (AUDIO_RATE / 20) /* 50 ms queued */

static void add_gamepad(SDL_JoystickID id) {
    for (int i = 0; i < 2; ++i)
        if (s_gamepads[i] && SDL_GetGamepadID(s_gamepads[i]) == id) return;
    for (int i = 0; i < 2; ++i) {
        if (s_gamepads[i]) continue;
        s_gamepads[i] = SDL_OpenGamepad(id);
        if (s_gamepads[i]) printf("[nativetm] controller %d: %s\n", i + 1, SDL_GetGamepadName(s_gamepads[i]));
        return;
    }
}

static void remove_gamepad(SDL_JoystickID id) {
    for (int i = 0; i < 2; ++i) {
        if (!s_gamepads[i] || SDL_GetGamepadID(s_gamepads[i]) != id) continue;
        SDL_CloseGamepad(s_gamepads[i]);
        s_gamepads[i] = NULL;
    }
}

static FrameStats s_frame_stats;
static int s_pictures_skipped; /* left out to keep the game's speed */
/* Sound: how often the queue ran dry or was too full, and pushes in all. */
static int s_audio_gaps, s_audio_drops, s_audio_pushes;

static void open_audio(void) {
    SDL_AudioSpec spec = {SDL_AUDIO_S16, 2, AUDIO_RATE};
    s_audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    if (s_audio) SDL_ResumeAudioStreamDevice(s_audio);
    s_audio_pushes = 0;
}

int window_open(int fullscreen, int filter_linear) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        printf("[nativetm] cannot open a window: %s (use --headless)\n", SDL_GetError());
        return -1;
    }
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | (fullscreen ? SDL_WINDOW_FULLSCREEN : 0);
    s_window = SDL_CreateWindow("NativeTM", s_widescreen ? 1280 : WINDOW_DEFAULT_W, WINDOW_DEFAULT_H, flags);
    if (s_window) s_renderer = SDL_CreateRenderer(s_window, NULL);
    /* No usable GPU drawing API (e.g. a machine without OpenGL behind SDL's
       offscreen driver): SDL's own software drawing still shows the picture. */
    if (s_window && !s_renderer) s_renderer = SDL_CreateRenderer(s_window, SDL_SOFTWARE_RENDERER);
    if (!s_window || !s_renderer) {
        printf("[nativetm] cannot open a window: %s (use --headless)\n", SDL_GetError());
        window_close();
        return -1;
    }
    s_linear = filter_linear;
    s_opened_ns = SDL_GetTicksNS();
    /* Sound is optional: a machine with no audio device still plays. */
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) open_audio();
    if (!s_audio) printf("[nativetm] no sound output: %s\n", SDL_GetError());
    return 0;
}

/* Draws the last frame into the back buffer. */
static void draw(void) {
    int ww = 0, wh = 0;
    SDL_GetCurrentRenderOutputSize(s_renderer, &ww, &wh);
    SDL_SetRenderDrawColor(s_renderer, 0, 0, 0, 255);
    SDL_RenderClear(s_renderer);
    if (s_texture) {
        WindowRect r = s_widescreen ? window_fit_aspect(ww, wh, 16, 9) : window_fit(ww, wh);
        SDL_FRect dst = {(float)r.x, (float)r.y, (float)r.w, (float)r.h};
        SDL_RenderTexture(s_renderer, s_texture, NULL, &dst);
    }
}

void window_present(const uint8_t* pixels, int w, int h, int bytes) {
    if (!s_renderer || w <= 0 || h <= 0) return;
    if (!s_texture || w != s_tex_w || h != s_tex_h || bytes != s_tex_bytes) {
        if (s_texture) SDL_DestroyTexture(s_texture);
        s_texture = SDL_CreateTexture(s_renderer, bytes == 4 ? SDL_PIXELFORMAT_ARGB8888 : SDL_PIXELFORMAT_RGB24, SDL_TEXTUREACCESS_STREAMING, w, h);
        if (!s_texture) return;
        SDL_SetTextureScaleMode(s_texture, s_linear ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
        s_tex_w = w;
        s_tex_h = h;
        s_tex_bytes = bytes;
        SDL_SetTextureBlendMode(s_texture, SDL_BLENDMODE_NONE);
    }
    SDL_UpdateTexture(s_texture, NULL, pixels, w * bytes);
    draw();
    SDL_RenderPresent(s_renderer);
    frame_stats_shown(&s_frame_stats, SDL_GetTicksNS());
}

void window_print_stats(void) {
    if (s_frame_stats.total)
        printf("[nativetm] pictures: %.1f a second, slowest 1%% %.1f; half within %.2f ms, 95%% %.2f, 99%% %.2f\n",
               frame_stats_average_fps(&s_frame_stats), frame_stats_low_fps(&s_frame_stats),
               frame_stats_ms(&s_frame_stats, 50), frame_stats_ms(&s_frame_stats, 95), frame_stats_ms(&s_frame_stats, 99));
    if (s_pictures_skipped) printf("[nativetm] left out %d pictures to keep the game's speed\n", s_pictures_skipped);
    if (s_audio) printf("[nativetm] sound: ran dry %d times, skipped ahead %d times\n", s_audio_gaps, s_audio_drops);
}

int window_poll(void) {
    SDL_Event e;
    int closed = 0;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) closed = 1;
        else if (e.type == SDL_EVENT_GAMEPAD_ADDED) add_gamepad(e.gdevice.which);
        else if (e.type == SDL_EVENT_GAMEPAD_REMOVED) remove_gamepad(e.gdevice.which);
        /* Speakers or headphones plugged in after a start without any. (SDL
           itself moves an open stream when the default device changes.) */
        else if (e.type == SDL_EVENT_AUDIO_DEVICE_ADDED && !e.adevice.recording && !s_audio) open_audio();
    }
    return closed;
}

int window_screenshot(const char* bmp_path) {
    if (!s_renderer) return -1;
    draw();
    SDL_Surface* shot = SDL_RenderReadPixels(s_renderer, NULL);
    if (!shot) return -1;
    SDL_Surface* rgb = SDL_ConvertSurface(shot, SDL_PIXELFORMAT_RGB24);
    SDL_DestroySurface(shot);
    if (!rgb) return -1;
    /* bmp_write takes tightly packed rows. */
    uint8_t* packed = (uint8_t*)malloc((size_t)rgb->w * (size_t)rgb->h * 3);
    int rc = -1;
    if (packed) {
        for (int y = 0; y < rgb->h; ++y)
            memcpy(packed + (size_t)y * (size_t)rgb->w * 3, (const uint8_t*)rgb->pixels + (size_t)y * (size_t)rgb->pitch,
                   (size_t)rgb->w * 3);
        rc = bmp_write(bmp_path, packed, rgb->w, rgb->h);
        free(packed);
    }
    SDL_DestroySurface(rgb);
    return rc;
}

void window_pads(WindowPad out[2]) {
    for (int i = 0; i < 2; ++i) {
        WindowPad* p = &out[i];
        p->connected = 0;
        p->buttons = 0;
        p->lx = p->ly = p->rx = p->ry = 0x80;
        SDL_Gamepad* g = s_gamepads[i];
        if (g) {
            uint8_t b[PAD_GP_COUNT];
            for (int k = 0; k < PAD_GP_COUNT; ++k) b[k] = SDL_GetGamepadButton(g, (SDL_GamepadButton)k) ? 1 : 0;
            p->buttons = pad_buttons_from_gamepad(b, SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFT_TRIGGER),
                                                  SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
            p->lx = pad_axis_byte(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX));
            p->ly = pad_axis_byte(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY));
            p->rx = pad_axis_byte(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHTX));
            p->ry = pad_axis_byte(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHTY));
            p->connected = 1;
        }
    }
    /* The keyboard always drives port 1. */
    int n = 0;
    const bool* keys = SDL_GetKeyboardState(&n);
    uint8_t k[PAD_KEY_COUNT] = {0};
    for (int i = 0; i < n && i < PAD_KEY_COUNT; ++i) k[i] = keys[i] ? 1 : 0;
    out[0].buttons |= pad_buttons_from_keys(k);
    out[0].connected = 1;
}

int window_refresh_hz(void) {
    SDL_DisplayID d = s_window ? SDL_GetDisplayForWindow(s_window) : SDL_GetPrimaryDisplay();
    const SDL_DisplayMode* m = d ? SDL_GetCurrentDisplayMode(d) : NULL;
    if (!m || m->refresh_rate <= 1.0f) return 60;
    return (int)(m->refresh_rate + 0.5f);
}

static WorkEstimate s_work;
static uint64_t s_started_ns;

void window_frame_started(void) { s_started_ns = SDL_GetTicksNS(); }

void window_frame_done(void) {
    if (s_started_ns) work_add(&s_work, SDL_GetTicksNS() - s_started_ns);
}

void window_wait_until(uint64_t early_ns) {
    const uint64_t wait = pacer_until_ns(&s_pacer, SDL_GetTicksNS(), early_ns);
    if (wait) SDL_DelayPrecise(wait);
}

void window_wait_for_input(uint64_t early_ns) {
    /* 2 ms spare covers the controller read, sound and the picture's upload. */
    const uint64_t wait = pacer_late_input_wait_ns(&s_pacer, SDL_GetTicksNS(), work_estimate_ns(&s_work), 2000000 + early_ns);
    if (wait) SDL_DelayPrecise(wait);
}

void window_wait_frame(uint64_t period_ns) {
    uint64_t wait = pacer_wait_ns(&s_pacer, SDL_GetTicksNS(), period_ns);
    if (wait) SDL_DelayPrecise(wait);
}

void window_set_vsync(int on) {
    if (s_renderer && !SDL_SetRenderVSync(s_renderer, on ? 1 : 0) && on)
        printf("[nativetm] vertical sync is not available: %s\n", SDL_GetError());
}

int window_skip_picture(uint64_t period_ns) {
    const int skip = pacer_skip(&s_pacer, SDL_GetTicksNS(), period_ns);
    s_pictures_skipped += skip;
    return skip;
}

double window_seconds(void) { return (double)(SDL_GetTicksNS() - s_opened_ns) / 1e9; }

void window_audio_push(const int16_t* samples, int frames) {
    if (!s_audio || frames <= 0) return;
    int queued = SDL_GetAudioStreamQueued(s_audio) / 4;
    if (audio_sync_should_drop(queued, AUDIO_TARGET_FRAMES)) {
        ++s_audio_drops;
        return;
    }
    static const int16_t silence[AUDIO_TARGET_FRAMES * 2];
    const int fill = audio_sync_silence(queued, AUDIO_TARGET_FRAMES);
    if (fill && s_audio_pushes) ++s_audio_gaps;
    ++s_audio_pushes;
    if (fill) SDL_PutAudioStreamData(s_audio, silence, fill * 4);
    queued += fill;
    SDL_SetAudioStreamFrequencyRatio(s_audio, audio_sync_ratio(queued, AUDIO_TARGET_FRAMES));
    SDL_PutAudioStreamData(s_audio, samples, frames * 4);
}

void window_close(void) {
    if (s_audio) SDL_DestroyAudioStream(s_audio);
    s_audio = NULL;
    for (int i = 0; i < 2; ++i) {
        if (s_gamepads[i]) SDL_CloseGamepad(s_gamepads[i]);
        s_gamepads[i] = NULL;
    }
    if (s_texture) SDL_DestroyTexture(s_texture);
    if (s_renderer) SDL_DestroyRenderer(s_renderer);
    if (s_window) SDL_DestroyWindow(s_window);
    s_texture = NULL;
    s_renderer = NULL;
    s_window = NULL;
    SDL_Quit();
}
