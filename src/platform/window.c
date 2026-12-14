/* The game window, through SDL3: each frame arrives as RGB pixels and is drawn
   by SDL's renderer into the 4:3 picture rectangle. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "frame.h"
#include "window.h"

static SDL_Window* s_window;
static SDL_Renderer* s_renderer;
static SDL_Texture* s_texture;
static int s_tex_w, s_tex_h, s_linear;

int window_open(int fullscreen, int filter_linear) {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        printf("[nativetm] cannot open a window: %s (use --headless)\n", SDL_GetError());
        return -1;
    }
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | (fullscreen ? SDL_WINDOW_FULLSCREEN : 0);
    s_window = SDL_CreateWindow("NativeTM", WINDOW_DEFAULT_W, WINDOW_DEFAULT_H, flags);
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
    return 0;
}

/* Draws the last frame into the back buffer. */
static void draw(void) {
    int ww = 0, wh = 0;
    SDL_GetCurrentRenderOutputSize(s_renderer, &ww, &wh);
    SDL_SetRenderDrawColor(s_renderer, 0, 0, 0, 255);
    SDL_RenderClear(s_renderer);
    if (s_texture) {
        WindowRect r = window_fit(ww, wh);
        SDL_FRect dst = {(float)r.x, (float)r.y, (float)r.w, (float)r.h};
        SDL_RenderTexture(s_renderer, s_texture, NULL, &dst);
    }
}

void window_present(const uint8_t* rgb, int w, int h) {
    if (!s_renderer || w <= 0 || h <= 0) return;
    if (!s_texture || w != s_tex_w || h != s_tex_h) {
        if (s_texture) SDL_DestroyTexture(s_texture);
        s_texture = SDL_CreateTexture(s_renderer, SDL_PIXELFORMAT_RGB24, SDL_TEXTUREACCESS_STREAMING, w, h);
        if (!s_texture) return;
        SDL_SetTextureScaleMode(s_texture, s_linear ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
        s_tex_w = w;
        s_tex_h = h;
    }
    SDL_UpdateTexture(s_texture, NULL, rgb, w * 3);
    draw();
    SDL_RenderPresent(s_renderer);
}

int window_poll(void) {
    SDL_Event e;
    int closed = 0;
    while (SDL_PollEvent(&e))
        if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) closed = 1;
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

void window_close(void) {
    if (s_texture) SDL_DestroyTexture(s_texture);
    if (s_renderer) SDL_DestroyRenderer(s_renderer);
    if (s_window) SDL_DestroyWindow(s_window);
    s_texture = NULL;
    s_renderer = NULL;
    s_window = NULL;
    SDL_Quit();
}
