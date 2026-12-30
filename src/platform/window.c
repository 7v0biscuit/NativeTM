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
static SDL_Texture* s_shared; /* wraps a picture on the shared device */
static uint32_t s_shared_serial;
static int s_shares, s_vsync_on;
static SDL_AudioStream* s_audio;
static float s_gain = 1.0f; /* window_set_volume, kept for streams opened later */
static SDL_Texture* s_overlay; /* window_set_overlay: drawn over the picture */
static int s_overlay_w, s_overlay_h, s_overlay_on;
static int s_menu_keys;        /* window_menu_keys, since the last call */
static int s_deadzone;         /* window_set_deadzone, percent */
static PadBindings s_bindings; /* window_set_bindings */
static int s_bindings_set;
static FramePacer s_pacer;
static uint64_t s_opened_ns;

#define AUDIO_RATE 44100
static AudioReserve s_reserve;
/* Shared with the sound thread, under the stream's lock. */
static int s_dry;           /* it ran out and nothing new has come yet */
static int s_end_l, s_end_r; /* the last sample queued */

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

/* On the sound thread, when the sound card wants more. Nothing here waits,
   allocates or prints. */
static void SDLCALL sound_wanted(void* userdata, SDL_AudioStream* stream, int additional, int total) {
    (void)userdata;
    (void)total;
    if (additional <= 0 || s_dry) return;
    int16_t tail[AUDIO_FADE_FRAMES * 2];
    audio_fade_out(tail, s_end_l, s_end_r);
    SDL_PutAudioStreamData(stream, tail, (int)sizeof tail);
    s_dry = 1;
}

static void open_audio(void) {
    SDL_AudioSpec spec = {SDL_AUDIO_S16, 2, AUDIO_RATE};
    s_audio = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    s_audio_pushes = 0;
    audio_reserve_start(&s_reserve, AUDIO_RATE);
    s_dry = 1; /* nothing yet: the first sound is preceded by the reserve */
    s_end_l = s_end_r = 0;
    if (!s_audio) return;
    SDL_SetAudioStreamGain(s_audio, s_gain);
    SDL_SetAudioStreamGetCallback(s_audio, sound_wanted, NULL);
    SDL_ResumeAudioStreamDevice(s_audio);
}

/* A renderer for the window on the same device as the game's. NULL when that
   is not possible here. */
static SDL_Renderer* shared_renderer(WindowDevice* share) {
    const int kind = share->kind;
    share->kind = WINDOW_SHARES_NOTHING;
    /* Someone chose how the window is drawn: leave it at that. */
    const char* chosen = SDL_GetHint(SDL_HINT_RENDER_DRIVER);
    if (kind == WINDOW_SHARES_NOTHING || (chosen && *chosen)) return NULL;
    SDL_PropertiesID p = SDL_CreateProperties();
    SDL_SetPointerProperty(p, SDL_PROP_RENDERER_CREATE_WINDOW_POINTER, s_window);
    if (kind == WINDOW_SHARES_VULKAN) {
        SDL_SetStringProperty(p, SDL_PROP_RENDERER_CREATE_NAME_STRING, "vulkan");
        SDL_SetPointerProperty(p, SDL_PROP_RENDERER_CREATE_VULKAN_INSTANCE_POINTER, share->instance);
        SDL_SetPointerProperty(p, SDL_PROP_RENDERER_CREATE_VULKAN_PHYSICAL_DEVICE_POINTER, share->physical);
        SDL_SetPointerProperty(p, SDL_PROP_RENDERER_CREATE_VULKAN_DEVICE_POINTER, share->device);
        SDL_SetNumberProperty(p, SDL_PROP_RENDERER_CREATE_VULKAN_GRAPHICS_QUEUE_FAMILY_INDEX_NUMBER, share->queue_family);
        SDL_SetNumberProperty(p, SDL_PROP_RENDERER_CREATE_VULKAN_PRESENT_QUEUE_FAMILY_INDEX_NUMBER, share->queue_family);
    } else {
        SDL_SetStringProperty(p, SDL_PROP_RENDERER_CREATE_NAME_STRING, "direct3d12");
    }
    SDL_Renderer* r = SDL_CreateRendererWithProperties(p);
    SDL_DestroyProperties(p);
    if (!r) return NULL;
    if (kind == WINDOW_SHARES_D3D12) {
        SDL_PropertiesID has = SDL_GetRendererProperties(r);
        share->device = SDL_GetPointerProperty(has, SDL_PROP_RENDERER_D3D12_DEVICE_POINTER, NULL);
        share->queue = SDL_GetPointerProperty(has, SDL_PROP_RENDERER_D3D12_COMMAND_QUEUE_POINTER, NULL);
        if (!share->device || !share->queue) {
            SDL_DestroyRenderer(r);
            return NULL;
        }
    }
    share->kind = kind;
    return r;
}

/* The ordinary way: pictures come from memory. */
static void plain_renderer(void) {
    if (s_window) s_renderer = SDL_CreateRenderer(s_window, NULL);
    /* No usable GPU drawing API (e.g. a machine without OpenGL behind SDL's
       offscreen driver): SDL's own software drawing still shows the picture. */
    if (s_window && !s_renderer) s_renderer = SDL_CreateRenderer(s_window, SDL_SOFTWARE_RENDERER);
}

int window_open(int fullscreen, int filter_linear, WindowDevice* share) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        printf("[nativetm] cannot open a window: %s (use --headless)\n", SDL_GetError());
        return -1;
    }
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | (fullscreen ? SDL_WINDOW_FULLSCREEN : 0);
    s_window = SDL_CreateWindow("NativeTM", s_widescreen ? 1280 : WINDOW_DEFAULT_W, WINDOW_DEFAULT_H, flags);
    if (s_window && share) s_renderer = shared_renderer(share);
    s_shares = s_renderer != NULL;
    if (!s_renderer) plain_renderer();
    if (!s_window || !s_renderer) {
        printf("[nativetm] cannot open a window: %s (use --headless)\n", SDL_GetError());
        window_close();
        return -1;
    }
    s_linear = filter_linear;
    s_opened_ns = SDL_GetTicksNS();
    /* The game, its pictures and its sound all come from this thread. */
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_HIGH);
    /* Sound is optional: a machine with no audio device still plays. */
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) open_audio();
    if (!s_audio) printf("[nativetm] no sound output: %s\n", SDL_GetError());
    return 0;
}

static SDL_Texture* s_last; /* the picture on screen */

/* Draws a picture into the back buffer. */
static void draw(SDL_Texture* picture) {
    int ww = 0, wh = 0;
    SDL_GetCurrentRenderOutputSize(s_renderer, &ww, &wh);
    SDL_SetRenderDrawColor(s_renderer, 0, 0, 0, 255);
    SDL_RenderClear(s_renderer);
    if (picture) {
        WindowRect r = s_widescreen ? window_fit_aspect(ww, wh, 16, 9) : window_fit(ww, wh);
        SDL_FRect dst = {(float)r.x, (float)r.y, (float)r.w, (float)r.h};
        SDL_RenderTexture(s_renderer, picture, NULL, &dst);
    }
    if (s_overlay_on && s_overlay) SDL_RenderTexture(s_renderer, s_overlay, NULL, NULL);
}

static void present(SDL_Texture* picture) {
    s_last = picture;
    draw(picture);
    SDL_RenderPresent(s_renderer);
    frame_stats_shown(&s_frame_stats, SDL_GetTicksNS());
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
    present(s_texture);
}

int window_present_shared(uint64_t image, int w, int h, uint32_t serial) {
    if (!s_renderer || !s_shares || !image) return -1;
    if (!s_shared || serial != s_shared_serial) {
        if (s_shared) SDL_DestroyTexture(s_shared);
        SDL_PropertiesID p = SDL_CreateProperties();
        SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, SDL_PIXELFORMAT_ARGB8888);
        SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_ACCESS_NUMBER, SDL_TEXTUREACCESS_STATIC);
        SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, w);
        SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, h);
        /* Each driver looks only at its own. */
        SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_VULKAN_TEXTURE_NUMBER, (Sint64)image);
        SDL_SetPointerProperty(p, SDL_PROP_TEXTURE_CREATE_D3D12_TEXTURE_POINTER, (void*)(uintptr_t)image);
        s_shared = SDL_CreateTextureWithProperties(s_renderer, p);
        SDL_DestroyProperties(p);
        if (!s_shared) return -1;
        SDL_SetTextureScaleMode(s_shared, s_linear ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
        SDL_SetTextureBlendMode(s_shared, SDL_BLENDMODE_NONE);
        s_shared_serial = serial;
    }
    present(s_shared);
    return 0;
}

void window_stop_sharing(void) {
    if (!s_shares) return;
    if (s_shared) SDL_DestroyTexture(s_shared);
    if (s_texture) SDL_DestroyTexture(s_texture);
    if (s_renderer) SDL_DestroyRenderer(s_renderer);
    s_shared = s_texture = s_last = NULL;
    s_renderer = NULL;
    s_shares = 0;
    plain_renderer();
    if (s_vsync_on) window_set_vsync(1);
}

void window_print_stats(void) {
    if (s_frame_stats.total)
        printf("[nativetm] pictures: %.1f a second, slowest 1%% %.1f; half within %.2f ms, 95%% %.2f, 99%% %.2f\n",
               frame_stats_average_fps(&s_frame_stats), frame_stats_low_fps(&s_frame_stats),
               frame_stats_ms(&s_frame_stats, 50), frame_stats_ms(&s_frame_stats, 95), frame_stats_ms(&s_frame_stats, 99));
    if (s_pictures_skipped) printf("[nativetm] left out %d pictures to keep the game's speed\n", s_pictures_skipped);
    if (s_audio) printf("[nativetm] sound: ran dry %d times, skipped ahead %d times, reserve %d ms\n", s_audio_gaps, s_audio_drops, s_reserve.target * 1000 / AUDIO_RATE);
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
        else if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
            switch (e.key.key) {
            case SDLK_ESCAPE: s_menu_keys |= WINDOW_KEY_MENU; break;
            case SDLK_UP: s_menu_keys |= WINDOW_KEY_UP; break;
            case SDLK_DOWN: s_menu_keys |= WINDOW_KEY_DOWN; break;
            case SDLK_LEFT: s_menu_keys |= WINDOW_KEY_LEFT; break;
            case SDLK_RIGHT: s_menu_keys |= WINDOW_KEY_RIGHT; break;
            case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: s_menu_keys |= WINDOW_KEY_CONFIRM; break;
            case SDLK_BACKSPACE: s_menu_keys |= WINDOW_KEY_BACK; break;
            default: break;
            }
        } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == SDL_GAMEPAD_BUTTON_GUIDE)
            s_menu_keys |= WINDOW_KEY_MENU;
    }
    return closed;
}

int window_screenshot(const char* bmp_path) {
    if (!s_renderer) return -1;
    draw(s_last);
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
    if (!s_bindings_set) window_set_bindings(NULL);
    for (int i = 0; i < 2; ++i) {
        WindowPad* p = &out[i];
        p->connected = 0;
        p->buttons = 0;
        p->lx = p->ly = p->rx = p->ry = 0x80;
        SDL_Gamepad* g = s_gamepads[i];
        if (g) {
            uint8_t b[PAD_GP_COUNT];
            for (int k = 0; k < PAD_GP_COUNT; ++k) b[k] = SDL_GetGamepadButton(g, (SDL_GamepadButton)k) ? 1 : 0;
            p->buttons = pad_buttons_bound_gamepad(b, SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFT_TRIGGER),
                                                   SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER), &s_bindings);
            int16_t lx = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX), ly = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY);
            int16_t rx = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHTX), ry = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHTY);
            pad_stick_deadzone(&lx, &ly, s_deadzone);
            pad_stick_deadzone(&rx, &ry, s_deadzone);
            p->lx = pad_axis_byte(lx);
            p->ly = pad_axis_byte(ly);
            p->rx = pad_axis_byte(rx);
            p->ry = pad_axis_byte(ry);
            p->connected = 1;
        }
    }
    /* The keyboard always drives port 1. */
    int n = 0;
    const bool* keys = SDL_GetKeyboardState(&n);
    uint8_t k[PAD_KEY_COUNT] = {0};
    for (int i = 0; i < n && i < PAD_KEY_COUNT; ++i) k[i] = keys[i] ? 1 : 0;
    out[0].buttons |= pad_buttons_bound_keys(k, &s_bindings);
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
    s_vsync_on = on;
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
    static uint64_t last_ns;
    static int fade = AUDIO_FADE_FRAMES;
    if (!s_audio || frames <= 0) return;
    const uint64_t now = SDL_GetTicksNS();
    int queued = SDL_GetAudioStreamQueued(s_audio) / 4;
    if (audio_sync_should_drop(queued, s_reserve.target)) {
        /* Leave this out, with a soft end before it and a soft start after. */
        if (fade >= AUDIO_FADE_FRAMES) {
            int16_t tail[AUDIO_FADE_FRAMES * 2];
            audio_fade_out(tail, s_end_l, s_end_r);
            SDL_PutAudioStreamData(s_audio, tail, (int)sizeof tail);
            fade = 0;
        }
        ++s_audio_drops;
        last_ns = now;
        return;
    }
    SDL_LockAudioStream(s_audio);
    const int dry = s_dry;
    s_dry = 0;
    s_end_l = samples[frames * 2 - 2];
    s_end_r = samples[frames * 2 - 1];
    if (dry) {
        if (s_audio_pushes) {
            ++s_audio_gaps;
            audio_reserve_ran_dry(&s_reserve, (int)((now - last_ns) / 1000000));
        }
        /* Build the reserve up again, then come back softly. */
        static const int16_t silence[AUDIO_RATE / 5 * 2];
        const int fill = s_reserve.target - queued;
        if (fill > 0) SDL_PutAudioStreamData(s_audio, silence, fill * 4);
        if (fill > 0) queued += fill;
        fade = 0;
    }
    last_ns = now;
    ++s_audio_pushes;
    audio_reserve_played(&s_reserve, frames);
    SDL_SetAudioStreamFrequencyRatio(s_audio, audio_sync_ratio(queued, s_reserve.target));
    if (fade < AUDIO_FADE_FRAMES) {
        int16_t head[AUDIO_FADE_FRAMES * 2];
        const int n = frames < AUDIO_FADE_FRAMES ? frames : AUDIO_FADE_FRAMES;
        memcpy(head, samples, (size_t)n * 4);
        fade = audio_fade_in(head, n, fade);
        SDL_PutAudioStreamData(s_audio, head, n * 4);
        samples += n * 2;
        frames -= n;
    }
    if (frames > 0) SDL_PutAudioStreamData(s_audio, samples, frames * 4);
    SDL_UnlockAudioStream(s_audio);
}

void window_close(void) {
    if (s_audio) SDL_DestroyAudioStream(s_audio);
    s_audio = NULL;
    for (int i = 0; i < 2; ++i) {
        if (s_gamepads[i]) SDL_CloseGamepad(s_gamepads[i]);
        s_gamepads[i] = NULL;
    }
    if (s_shared) SDL_DestroyTexture(s_shared);
    if (s_texture) SDL_DestroyTexture(s_texture);
    if (s_overlay) SDL_DestroyTexture(s_overlay);
    s_overlay = NULL;
    s_overlay_on = s_overlay_w = s_overlay_h = 0;
    if (s_renderer) SDL_DestroyRenderer(s_renderer);
    if (s_window) SDL_DestroyWindow(s_window);
    s_shared = s_last = NULL;
    s_shares = 0;
    s_texture = NULL;
    s_renderer = NULL;
    s_window = NULL;
    SDL_Quit();
}

void window_set_volume(int percent) {
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    s_gain = (float)percent / 100.0f;
    if (s_audio) SDL_SetAudioStreamGain(s_audio, s_gain);
}

int window_menu_keys(void) {
    const int k = s_menu_keys;
    s_menu_keys = 0;
    return k;
}

void window_set_overlay(const uint32_t* argb, int w, int h) {
    if (!argb || w <= 0 || h <= 0 || !s_renderer) {
        s_overlay_on = 0;
        return;
    }
    if (!s_overlay || w != s_overlay_w || h != s_overlay_h) {
        if (s_overlay) SDL_DestroyTexture(s_overlay);
        s_overlay = SDL_CreateTexture(s_renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
        if (!s_overlay) return;
        SDL_SetTextureBlendMode(s_overlay, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(s_overlay, SDL_SCALEMODE_LINEAR);
        s_overlay_w = w;
        s_overlay_h = h;
    }
    SDL_UpdateTexture(s_overlay, NULL, argb, w * 4);
    s_overlay_on = 1;
}

void window_redraw(void) {
    if (s_renderer) present(s_last);
}

void window_size(int* w, int* h) {
    *w = *h = 0;
    if (s_renderer) SDL_GetCurrentRenderOutputSize(s_renderer, w, h);
}

void window_set_filter(int linear) {
    s_linear = linear;
    if (s_texture) SDL_SetTextureScaleMode(s_texture, linear ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
    if (s_shared) SDL_SetTextureScaleMode(s_shared, linear ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
}

void window_set_fullscreen(int on) {
    if (s_window) SDL_SetWindowFullscreen(s_window, on ? true : false);
}


void window_set_bindings(const PadBindings* b) {
    if (b) s_bindings = *b;
    else pad_bindings_default(&s_bindings);
    s_bindings_set = 1;
}

void window_set_deadzone(int percent) { s_deadzone = percent < 0 ? 0 : percent > 90 ? 90 : percent; }

void window_rumble(int pad, int small_motor, int large_motor) {
    static int was[2][2];
    if (pad < 0 || pad > 1 || !s_gamepads[pad]) return;
    if (!small_motor && !large_motor && !was[pad][0] && !was[pad][1]) return;
    /* The large motor shakes slowly, the small one fast; each call lasts a
       little longer than a frame so the motors never stop between them. */
    SDL_RumbleGamepad(s_gamepads[pad], (Uint16)(large_motor * 257), (Uint16)(small_motor * 257), (small_motor || large_motor) ? 100 : 0);
    was[pad][0] = small_motor;
    was[pad][1] = large_motor;
}

void window_pause_sound(int paused) {
    if (!s_audio) return;
    if (paused) SDL_PauseAudioStreamDevice(s_audio);
    else SDL_ResumeAudioStreamDevice(s_audio);
}
