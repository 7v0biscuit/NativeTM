# GPU renderer stage 4: window, presenting and settings — plan

**Goal:** every game opens a window showing the display area the game
selects, scaled to fit with a 4:3 picture, drawn by whichever renderer is in
use. `--headless` keeps today's behaviour.

**Design:** `docs/design/2026-12-14-gpu-renderer-design.md` (Settings, Build
order step 4).

**Approach:** SDL3 (pinned `release-3.4.20`, fetched by CMake, built static)
for the window and events. The finished frame reaches the window through
SDL's own renderer as a texture: hardware renderers read back the scaled
display area (`*_read_scaled`), the software renderer and 24-bit displays
(movies) use the 1x frame (`gpu_frame_rgb`). SDL's renderer itself draws with
Direct3D 12/11, Vulkan, Metal or OpenGL. This copies each frame through host
memory, which is fine at 60 Hz; a zero-copy present straight from each
backend's swap chain is part of the 240 fps project, where it is needed.

## Global constraints

- Commits authored as ii7v0biscuit, no AI references anywhere.
- `-DNATIVETM_WINDOW=OFF` builds without SDL3 (headless only); then running
  without `--headless` exits 1 with "this build has no window support (use
  --headless)".
- No window possible at run time (no display): exit 1 with
  "cannot open a window: <SDL error> (use --headless)".

## Tasks

### Task 1: SDL3 build and the picture rectangle

**Files:** `src/platform/CMakeLists.txt`, `src/platform/window.h`,
`src/platform/window.c`, root `CMakeLists.txt`, `tests/platform/test_window.cpp`.

- `WindowRect window_fit(int win_w, int win_h)` returns the largest 4:3
  rectangle centred in the window. Tests: 960x720 → {0,0,960,720};
  1920x1080 → {240,0,1440,1080}; 800x800 → {0,100,800,600}; 1x1 → w,h ≥ 1.
- SDL3 via FetchContent (`SDL_STATIC=ON`, `SDL_SHARED=OFF`, `SDL_TEST_LIBRARY=OFF`).

### Task 2: Window, presenting, events and settings

**Files:** `src/platform/window.c`, `src/runtime/main_game.c`,
`src/runtime/CMakeLists.txt`, `tests/CMakeLists.txt`,
`tests/gpu/window_frame.cmake`, `docs/building.md`.

- `int window_open(int fullscreen, int filter_linear)` (0 or -1, message
  printed); `void window_present(const uint8_t* rgb, int w, int h)` (RGB24
  frame, any size, drawn into `window_fit`); `int window_poll(void)` (1 when
  the user closed the window); `int window_screenshot(const char* bmp_path)`;
  `void window_close(void)`.
- Launcher: window unless `--headless`; `--fullscreen`;
  `--filter nearest|bilinear` (default nearest); `--screenshot FILE` saves the
  window contents when the run stops. Each VBlank: present, then poll; closing
  the window exits 0.
- The hardware frame: the display area at the renderer's scale, read in row
  chunks that fit the read-back buffers (rows = 2 MiB / (w·4 + 256)).
- Test `window_frame_shows_rectangle`: `display_test --frames 2 --screenshot`
  with `SDL_VIDEODRIVER=offscreen`, software renderer, default 960x720
  window; the shot has green at (360, 285) and (301, 241), black at (10, 10)
  and (296, 285). The same with `--renderer vulkan` where available.
- Test `launcher_rejects_bad_filter`.
