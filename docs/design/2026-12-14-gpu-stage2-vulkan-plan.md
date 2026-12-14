# GPU Renderer Stage 2: Vulkan Backend — Implementation Plan

**Goal:** A hand-written Vulkan backend that draws the PlayStation GPU's
commands on the graphics card at 1×–8× internal resolution, matches the
software renderer at 1×, and can be chosen with `--renderer vulkan`.

**Architecture:** VRAM lives on the card as a 1024·S × 512·S RGBA8 image
(alpha = mask bit). The front end keeps its 1× copy for CPU-side work and
calls the backend for every draw, fill, copy and upload; the backend batches
draws, tracks which texture pages were drawn to, and copies the scaled image
back to the 1× copy only when the CPU reads VRAM or a frame is dumped.
Headless only: presenting to a window is stage 4.

**Tech stack:** C11, Vulkan 1.1 loaded through volk (no Vulkan SDK needed),
HLSL shaders compiled to SPIR-V with glslang at build time and embedded,
Mesa lavapipe for tests.

**Spec:** `docs/design/2026-12-14-gpu-renderer-design.md`

## Global constraints

- Dependencies pinned with FetchContent: Vulkan-Headers and volk at tag
  `vulkan-sdk-1.3.296.0`. glslang: the installed `glslangValidator` when
  found, otherwise FetchContent glslang at `vulkan-sdk-1.3.296.0`.
- CMake option `NATIVETM_VULKAN` (default ON). The recompiler never needs any
  of this.
- No device → `vk_renderer_create` returns NULL. Tests then exit 77 (CTest
  SKIP_RETURN_CODE) unless `NATIVETM_REQUIRE_VULKAN=1`, which CI sets on Linux.
- 1× results must match the software renderer on all but 0.5% of pixels, by at
  most 1 step (of 31) per channel; uploads, fills, copies and render-to-texture
  read-back are exact.
- Commits authored as ii7v0biscuit; no AI references anywhere.

## Decisions (left to the builder by the design)

- **Coordinates:** a native position p maps to framebuffer position p·S + 0.5,
  so Vulkan's pixel-centre sampling lands on the PlayStation's integer sample
  points (exact coverage at 1×, top-left edges preserved at any S).
- **Vertex layout:** position (float2, native pixels), colour (RGBA8),
  UV (float2), and per-primitive texpage, CLUT, texture window and flags as
  uint attributes, so batches only break on blend mode, scissor or hazards.
- **Lines:** expanded on the CPU into 1×1 rectangles with the software
  renderer's stepping, so they are exact.
- **Semi-transparency:** fixed-function blending with blend constants
  (mode 0 0.5/0.5, mode 1 add, mode 2 reverse subtract, mode 3 0.25·F + B);
  alpha is not blended. Textured semi-transparent draws run twice: opaque
  for texels without bit 15, blended for texels with it.
- **Hazards:** a second image holds the copy the shaders sample from. Draws,
  fills, copies and uploads mark the 64×256 texture pages they touch dirty;
  before a textured draw, dirty pages it reads (texture page and CLUT) are
  copied over. Draws with mask check on copy their own bounding box and are
  sent one primitive at a time; the shader discards where the copy's alpha is
  set.
- **Uploads:** the 1× pixels go to a R16_UINT 1024×512 image and a pass writes
  them scaled into VRAM. **Read-back:** the region is copied to a buffer and
  each native pixel takes the sample at (x·S, y·S).
- **Submission:** one command buffer, submitted and waited on at each flush
  (read-back, frame end, full vertex buffer).

## Review focus

1. VRAM copies that wrap at the right/bottom edge or overlap themselves.
2. A texture page drawn to and sampled in the same frame (hazard copy).
3. Scale 8 (an 8192×4096 image): creation fails cleanly where the device
   cannot hold it, instead of crashing.
4. A machine with no Vulkan driver: tests skip, the launcher says so and
   exits 1.
5. Quads and rects partly outside the draw area at 4×.

---

### Task 1: Build plumbing and device creation

**Files:** `src/gpu/vulkan/CMakeLists.txt`, `cmake/EmbedSpirv.cmake`,
`src/gpu/vulkan/vk_context.{h,c}`, `src/gpu/vulkan/vk_renderer.{h,c}`,
`tests/gpu/vk_scenes.h`, `tests/gpu/test_vk_renderer.cpp`,
`.github/workflows/ci.yml` (Linux: apt `mesa-vulkan-drivers glslang-tools`,
`NATIVETM_REQUIRE_VULKAN=1`).

**Produces:**
```c
GpuBackend* vk_renderer_create(uint16_t* vram, int scale, int true_colour); /* NULL if unavailable */
void vk_renderer_destroy(GpuBackend* b);
const char* vk_renderer_device_name(GpuBackend* b);
```
`nativetm_gpu_vulkan` library; `nativetm_embed_spirv(target hlsl stage entry)`
compiles with `glslangValidator -D -V -S <stage> -e <entry>` and writes a
`uint32_t[]` header. `vk_scenes.h`: `start_backend(GpuBackend*)`,
`compare_vram(const uint16_t* want, const uint16_t* got, int tolerance)`
returning the count of differing pixels, and a skip helper.

Tests: `device_created_or_skipped`, `scale_out_of_range_rejected` (0 and 9 →
NULL), `huge_scale_fails_cleanly` (Review Focus 3).

### Task 2: VRAM image, uploads, fills, copies and read-back

**Files:** `src/gpu/vulkan/vk_vram.c`, `src/gpu/vulkan/shaders/upload.hlsl`,
modify `vk_renderer.c`, `src/gpu/gpu.{h,c}` (`gpu_sync_vram(x, y, w, h)` →
backend `sync_read`).

Tests at S = 1 and 4: `upload_then_read_back_exact`, `fill_rect_exact`
(including a fill wrapping both edges), `copy_moves_pixels`,
`copy_wraps_and_overlaps` (Review Focus 1), `read_back_only_touches_region`.

### Task 3: Untextured drawing

**Files:** `src/gpu/vulkan/shaders/draw.hlsl`, `src/gpu/vulkan/vk_draw.c`.

Each scene is drawn through GP0 with the software renderer, then with Vulkan,
and compared at S = 1 (tolerance rule above) and S = 4 (after read-back).
Tests: `flat_and_gouraud_triangles_match`, `rects_and_sprites_match`,
`lines_match`, `dither_matches`, `draw_area_clips_at_4x` (Review Focus 5),
`quads_split_and_offset_match`.

### Task 4: Texturing and hazards

Tests: `textures_4_8_15_bit_match`, `texture_window_matches`,
`modulated_and_raw_match`, `transparent_texels_skipped`,
`render_to_texture_reads_back_exact` (draw into an offscreen page, sample it
in the same frame; Review Focus 2).

### Task 5: Semi-transparency and the mask bit

Tests: `semi_modes_match` (colours chosen so 5-bit results are exact),
`textured_semi_only_blends_bit15_texels`, `mask_set_and_check_match`,
`true_colour_skips_quantising` (S = 4, true colour on: a gouraud ramp has
more than 32 distinct levels per channel before read-back).

### Task 6: Launcher options and end-to-end run

**Files:** modify `src/runtime/main_game.c`, `tests/CMakeLists.txt`,
`docs/building.md`.

`--renderer vulkan` (exit 1 with "Vulkan is not available on this machine"
when creation fails), `--scale 1-8` (default 4), `--true-colour on|off`
(default on above 1×); frame dumps call `gpu_sync_vram` on the display area
first. CTest: the display program with `--renderer vulkan --scale 2 --frames 2
--dump`, checked with `check_bmp` at the same pixels as stage 1 (skipped when
no device); `launcher_rejects_bad_scale`.
