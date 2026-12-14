# GPU Renderer Stage 1 Implementation Plan

**Goal:** Recompiled games' GPU commands draw into an emulated VRAM through a
software reference renderer, with DMA, minimal timing and interrupts, and a
headless mode that saves frames as images.

**Architecture:** A new C library `nativetm_gpu` (`src/gpu/`) holds VRAM, GPU
state, the GP0/GP1 command parser and the software renderer behind a backend
function table. The runtime (`src/runtime/`) gains DMA, interrupt, timer and
BIOS event code and routes I/O addresses to them. The game launcher gains
`--headless --frames N --dump DIR`.

**Tech Stack:** C11, C++17 tests with `tests/testing.h`, CMake/CTest. No new
third-party code in this stage.

**Spec:** `docs/design/2026-12-14-gpu-renderer-design.md`

## Global Constraints

- No game data in the repository or tests; all tests use synthetic command lists.
- VRAM is 1024×512 16-bit pixels (bit 15 = mask bit), addresses wrap at the edges.
- GPU register addresses: GP0 0x1F801810 (write) / GPUREAD 0x1F801810 (read),
  GP1 0x1F801814 (write) / GPUSTAT 0x1F801814 (read).
- DMA: channel n registers at 0x1F801080 + n·0x10 (MADR, BCR, CHCR); DPCR
  0x1F8010F0; DICR 0x1F8010F4. Interrupts: I_STAT 0x1F801070, I_MASK 0x1F801074.
  Timers: 0x1F801100 + n·0x10 (value, mode, target), n = 0..2.
- Time is a deterministic cycle count (33 868 800 Hz); a VBlank every 564 480
  cycles (60 Hz NTSC). Safe points advance it by 2 000 cycles.
- Builds with MSVC, GCC and Clang; commits authored as `ii7v0biscuit`.

## Review Focus

1. A VRAM transfer or fill that runs past the right or bottom edge of VRAM:
   must wrap, not write outside the array (Task 2 test `fill_and_upload_wrap_at_edges`).
2. A polygon with a vertex far outside the draw area, or larger than 1023×511:
   clipped / skipped without hanging or crashing (Task 3 test `oversized_polygon_is_skipped`).
3. A DMA linked list that loops back on itself: must stop, not hang the game
   (Task 4 test `looping_linked_list_stops`).
4. A game waiting on an event with interrupts disabled: `WaitEvent` must still
   return once the VBlank happens (Task 5 test `wait_event_returns_after_vblank`).
5. A `--dump` folder that does not exist: created, frames written (Task 6 test
   `headless_creates_dump_folder`).

---

### Task 1: VRAM, GPU state, GP1 and GPUSTAT

**Files:** Create `src/gpu/gpu.h`, `src/gpu/gpu.c`, `src/gpu/CMakeLists.txt`,
`tests/gpu/test_gpu_state.cpp`; modify root and `tests/` CMake files.

**Produces:**
- `typedef struct GpuBackend GpuBackend;` (defined in Task 3)
- `void gpu_init(GpuBackend* backend)`; `void gpu_reset(void)`
- `void gpu_gp0_write(uint32_t word)`; `void gpu_gp1_write(uint32_t word)`
- `uint32_t gpu_read(void)` (GPUREAD); `uint32_t gpu_status(void)` (GPUSTAT)
- `uint16_t* gpu_vram(void)` (1×, row-major, 1024 per row)
- `typedef struct { int x, y, width, height; int depth24; int enabled; } GpuDisplay;`
  `GpuDisplay gpu_display(void)` — width from GP1(08) bits 0-1/6 (256, 320, 512,
  640, 368), height 240 or 480 (interlace + vres).

Tests: reset gives GPUSTAT 0x14802000 (bits 13, 23 display disabled, 26 and
28 ready); GP1(08) 320×240 → `gpu_display()` 320×240; GP1(05) display start
(x bits 0-9, y bits 10-18); GP1(03) enable; E1 draw mode bits reflected in
GPUSTAT bits 0-10 and 15.

### Task 2: GP0 command parser, fills and VRAM transfers

**Files:** `src/gpu/gp0.c`, `tests/gpu/test_gp0.cpp`.

Packet lengths: polygons by bits 0x10/0x08/0x04; lines by 0x10/0x08 (polylines
end at a word matching 0x5xxx5xxx); rects by size bits 3-4 and 0x04; 0x02 fill
(3 words); 0x80 copy (4); 0xA0 CPU→VRAM (3 + data); 0xC0 VRAM→CPU (3, then
GPUREAD); 0xE1–0xE6 environment. Fill: x rounded down to 16, width rounded up
to 16, ignores draw area and mask. Transfers honour the mask settings (E6).

Tests: `fill_rect_rounds_to_16`, `cpu_to_vram_then_read_back`,
`vram_copy_moves_pixels`, `fill_and_upload_wrap_at_edges` (Review Focus 1),
`environment_commands_set_state` (E2 window, E3/E4 area, E5 signed offset,
E6 mask), `polyline_terminator_ends_packet`.

### Task 3: Backend interface and software renderer

**Files:** `src/gpu/backend.h`, `src/gpu/soft/soft_renderer.c`,
`tests/gpu/test_soft_renderer.cpp`.

**Produces:**
```c
typedef struct { int32_t x, y; /* 1/16 pixel units */ uint8_t r, g, b, u, v; } GpuVertex;
typedef struct {
  uint16_t texpage, clut; uint32_t texwindow;      /* raw E1/CLUT/E2 bits */
  int16_t clip_x0, clip_y0, clip_x1, clip_y1;      /* inclusive */
  uint8_t flags;  /* GPU_TEXTURED, GPU_RAW, GPU_GOURAUD, GPU_SEMI, GPU_DITHER,
                     GPU_SET_MASK, GPU_CHECK_MASK */
  uint8_t semi_mode;
} GpuDrawState;
struct GpuBackend {
  void* self;
  void (*triangle)(void*, const GpuDrawState*, const GpuVertex[3]);
  void (*rect)(void*, const GpuDrawState*, int x, int y, int w, int h, const GpuVertex* tl);
  void (*line)(void*, const GpuDrawState*, const GpuVertex[2]);
  void (*vram_changed)(void*, int x, int y, int w, int h); /* CPU-side writes */
};
GpuBackend* soft_renderer_create(uint16_t* vram);
```
The front end sends quads as two triangles (v0v1v2, v1v2v3), adds the draw
offset, skips polygons wider than 1023 or taller than 511.

Rules (from the GPU's documented behaviour): integer pixel sampling with a
top-left fill rule; barycentric colour/UV interpolation; texel 0x0000 is
transparent; modulation `c = min(31, t5 * c8 / 128)` unless raw; semi modes
B/2+F/2, B+F, B−F, B+F/4 per 5-bit channel, applied to textured pixels only
when texel bit 15 is set; dither matrix rows (−4 0 −3 1)(2 −2 3 −1)(−3 1 −4 0)
(3 −1 2 −2) on shaded/modulated polygons and lines when dithering is on;
mask check/set; texture window; 4/8/15-bit textures with CLUT.

Tests (each draws into a cleared VRAM and checks exact pixels):
`flat_triangle_fills_expected_pixels` (top-left rule: a right triangle
(0,0)(4,0)(0,4) covers exactly 10 pixels), `gouraud_interpolates_colour`,
`textured_4bit_uses_clut`, `textured_8bit_and_15bit`, `transparent_texel_skipped`,
`semi_transparency_modes` (all four), `mask_check_and_set`, `dither_matrix_applied`,
`rect_and_sprite_sizes`, `texture_window_wraps`, `line_endpoints_inclusive`,
`draw_area_clips`, `oversized_polygon_is_skipped` (Review Focus 2).

### Task 4: DMA channels 2 and 6

**Files:** `src/runtime/dma.c`, `src/runtime/io.c` (address routing pulled out
of `memory.c`), `tests/runtime/test_dma.cpp`.

**Produces:** `uint32_t dma_read(uint32_t addr)`, `void dma_write(uint32_t addr, uint32_t v)`.
Channel 2 sync mode 2 (linked list: header bits 0-23 next, 24-31 count, end at
bit 23 set) and mode 1 (block: BCR = blocks<<16 | words) to GP0, and mode 0/1
from VRAM (GPUREAD) to RAM. Channel 6 (ordering-table clear): writes BCR words
from MADR downwards, each pointing at the previous word, last = 0x00FFFFFF.
Transfers complete at once, clear CHCR bit 24, set DICR flags and raise IRQ 3.
A linked list stops after 0x40000 headers (loop guard).

Tests: `ordering_table_clear_builds_reverse_list`, `linked_list_feeds_gp0`
(a 2-packet list fills two rects), `block_upload_to_vram`,
`dma_completion_sets_dicr_and_irq`, `looping_linked_list_stops` (Review Focus 3).

### Task 5: Timing, interrupts, timers and BIOS events

**Files:** `src/runtime/timing.c`, `src/runtime/irq.c`, modify `bios.c`,
`dispatch.c`, `psx_runtime.h`; `tests/runtime/test_timing.cpp`.

**Produces:**
- `void rt_set_context(CPUContext*)` — the context interrupts run on.
- `uint64_t rt_cycles(void)`; `void rt_safe_point(void)` — advances 2 000
  cycles, raises VBlank (I_STAT bit 0) when a 564 480-cycle frame passes, calls
  `rt_frame_hook` (set by the launcher) on each VBlank, and delivers pending
  interrupts.
- `void (*rt_frame_hook)(void)`.
- Interrupt delivery: when `I_STAT & I_MASK` and COP0 SR bits 0 and 10 are set,
  save the whole context, run the SysEnqIntRP handlers (priority 0 first; each
  queue element is {next, func2, func1, pad}: call func1, and func2 if func1
  returned non-zero), mark VBlank events (class 0xF2000003) and root-counter
  events ready, restore the context.
- BIOS: B0:08 OpenEvent, 09 CloseEvent, 0A WaitEvent, 0B TestEvent, 0C
  EnableEvent, 0D DisableEvent; C0:02 SysEnqIntRP, C0:03 SysDeqIntRP.
  `WaitEvent` advances time to the next VBlank until the event is ready.
- Timers: counter = cycles / source divisor (system clock, ÷8, or hblank =
  cycles / 2 146), wrapping at the target when mode bit 3 is set.
- Safe points: reads of I_STAT, GPUSTAT, timer counters, and every BIOS call.

Tests: `vblank_raised_every_frame`, `irq_ack_clears_bits`,
`handler_runs_on_vblank_and_context_restored` (synthetic handler in a test
program increments a RAM counter), `test_event_reports_vblank`,
`wait_event_returns_after_vblank` (Review Focus 4), `timer_counts_and_wraps`.

### Task 6: Headless mode and frame dumps

**Files:** `src/gpu/frame.c` (display area → RGB image, 15- and 24-bit modes),
`src/gpu/bmp.c`, modify `src/runtime/main_game.c`; tests in
`tests/gpu/test_frame.cpp` and CTest entries running `launcher_test`.

**Produces:** `int gpu_frame_rgb(uint8_t* out, int* w, int* h)`,
`int bmp_write(const char* path, const uint8_t* rgb, int w, int h)`.
Launcher options: `--headless`, `--frames N` (exit 0 after N VBlanks),
`--dump DIR` (writes `frame_0001.bmp`…), `--renderer software` (only choice
this stage; others print "not available yet" and exit 2).

Tests: `frame_rgb_converts_15bit`, `frame_rgb_24bit_mode`, `bmp_header_and_size`,
`headless_creates_dump_folder` (Review Focus 5), and an end-to-end CTest: a
synthetic program that sets up display mode, draws a rectangle through a DMA
linked list in a VSync loop; `--headless --frames 2 --dump` produces
`frame_0002.bmp` whose pixel at the rectangle centre has the expected colour.
