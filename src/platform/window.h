/* The game window (SDL3): shows each finished frame scaled to a 4:3 picture. */
#ifndef NATIVETM_WINDOW_H
#define NATIVETM_WINDOW_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { int x, y, w, h; } WindowRect;

/* Window size when it opens (a 4:3 picture, three times 320x240). */
#define WINDOW_DEFAULT_W 960
#define WINDOW_DEFAULT_H 720

/* The largest 4:3 rectangle centred in a win_w x win_h window. */
WindowRect window_fit(int win_w, int win_h);
/* The same for a picture of shape aw:ah (16:9 in widescreen). */
WindowRect window_fit_aspect(int win_w, int win_h, int aw, int ah);

/* The functions below exist when the build has window support (SDL3). */

/* A graphics device the window and the game's renderer both use, so that a
   picture can be shown without leaving the graphics card. */
enum { WINDOW_SHARES_NOTHING = 0, WINDOW_SHARES_VULKAN = 1, WINDOW_SHARES_D3D12 = 2 };
typedef struct {
    int kind;                /* WINDOW_SHARES_* */
    void *instance, *physical, *device; /* Vulkan: the renderer's; D3D12: only device, the window's */
    void* queue;             /* D3D12 */
    uint32_t queue_family;   /* Vulkan */
} WindowDevice;

/* 0, or -1 after printing why the window cannot open. `share` says which
   device to use (Vulkan) or which kind to make (D3D12), and is filled in with
   what the window ended up with: its kind is WINDOW_SHARES_NOTHING when it
   draws some other way. NULL to share nothing. */
int window_open(int fullscreen, int filter_linear, WindowDevice* share);
/* The window goes on without the shared device, which may be gone. */
void window_stop_sharing(void);
/* Shows the picture at 16:9 instead of 4:3 (call before window_open). */
void window_set_widescreen(int on);
/* Shows one frame of 8-bit RGB pixels (any size) in the picture rectangle. */
void window_present(const uint8_t* pixels, int w, int h, int bytes); /* 3: RGB, 4: BGRA (the fourth is ignored) */
/* Shows a picture that is on the shared device: a VkImage or an
   ID3D12Resource*. `serial` changes when it is another one or another size. 0 when the
   window drew it. */
int window_present_shared(uint64_t image, int w, int h, uint32_t serial);
/* Handles pending window events; 1 when the user closed the window. */
int window_poll(void);
/* Saves what the window shows as a 24-bit BMP. 0 on success. */
int window_screenshot(const char* bmp_path);
void window_close(void);

/* Waits until early_ns before the next picture's moment: a console refresh
   that shows no picture of its own is over then. */
void window_wait_until(uint64_t early_ns);

/* Waits so frames are shown at a steady period_ns apart (call once a frame). */
void window_wait_frame(uint64_t period_ns);
/* The refresh rate of the screen the window is on (60 when unknown). */
int window_refresh_hz(void);
/* Late input: call when the game is about to run a frame (just after the
   controllers were read), and again when that frame is done. Between the two
   the window learns how long the game's frames take. */
void window_frame_started(void);
void window_frame_done(void);
/* Waits until the controllers should be read: as late as lets the game's
   next frame finish just before the next picture is due. */
void window_wait_for_input(uint64_t early_ns);
/* Seconds since the window opened. */
/* Whether to leave out the next picture because this computer is behind. */
int window_skip_picture(uint64_t period_ns);
double window_seconds(void);
/* Prints how evenly pictures were shown and whether the sound ever ran dry. */
void window_print_stats(void);
/* Shows each picture as the screen starts a new one, so none is torn. */
void window_set_vsync(int on);
/* Sound volume, 0 to 100 (100: as the game made it). */
void window_set_volume(int percent);

/* The in-game menu's keys pressed since the last call (WINDOW_KEY_* bits):
   Escape or a controller's Home button for MENU, the arrows, Return or Space
   to confirm, Backspace to go back. Key repeats are left out. */
#define WINDOW_KEY_MENU 1
#define WINDOW_KEY_UP 2
#define WINDOW_KEY_DOWN 4
#define WINDOW_KEY_LEFT 8
#define WINDOW_KEY_RIGHT 16
#define WINDOW_KEY_CONFIRM 32
#define WINDOW_KEY_BACK 64
int window_menu_keys(void);
/* w x h ARGB pixels drawn over the whole window, blended by their alpha, on
   every picture until cleared with NULL. */
void window_set_overlay(const uint32_t* argb, int w, int h);
/* Shows the last picture again (with the overlay as it is now). */
void window_redraw(void);
/* The window's size in pixels (0 x 0 without a window). */
void window_size(int* w, int* h);
/* Settings changed while playing. */
void window_set_filter(int linear);
void window_set_fullscreen(int on);
/* The keys and pad inputs for each PlayStation button (NULL: the defaults). */
struct PadBindings;
void window_set_bindings(const struct PadBindings* b);
/* Stick deadzone in percent of full tilt (0: none); see pad_stick_deadzone. */
void window_set_deadzone(int percent);
/* Shakes controller 0 or 1: the small motor (0 or 255) and the large one
   (0 to 255), for about a tenth of a second unless called again. */
void window_rumble(int pad, int small_motor, int large_motor);
/* Holds the sound (paused) or lets it play again. */
void window_pause_sound(int paused);

/* Plays interleaved 44100 Hz stereo samples through the default output.
   Sound is optional: with no audio device this does nothing. Keeps about
   50 ms queued by nudging playback speed by up to half a percent; sound is
   only dropped after a long stall, so it neither lags nor clicks. */
void window_audio_push(const int16_t* samples, int frames);

/* What one controller port is doing, from the host's gamepads and keyboard
   (buttons as in pad_map.h, sticks 0x80 = centre). */
typedef struct {
    int connected;
    uint16_t buttons;
    uint8_t lx, ly, rx, ry;
} WindowPad;
/* Port 1: the keyboard and the first gamepad; port 2: the second gamepad. */
void window_pads(WindowPad out[2]);

#ifdef __cplusplus
}
#endif

#endif
