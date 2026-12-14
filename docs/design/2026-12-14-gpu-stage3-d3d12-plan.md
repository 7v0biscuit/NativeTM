# GPU Renderer Stage 3: Direct3D 12 Backend — Implementation Plan

**Goal:** A hand-written Direct3D 12 backend that draws exactly what the
Vulkan backend draws (same scenes, same tests, same 1×–8× scale and true
colour), chosen with `--renderer dx12` and the default on Windows.

**Architecture:** First the backend-neutral half of `src/gpu/vulkan`
(vertex building, page hazards, semi-transparency passes, line stepping,
copy splitting) moves into `src/gpu/hw/`, and the Vulkan tests become shared
test sources built once per backend. The D3D12 backend then only supplies
what is API-specific: device, textures, uploads, copies, read-back, pipeline
state and submission. Both compile the same HLSL: glslang for Vulkan, the
Windows SDK's `fxc` (shader model 5.1) for D3D12.

**Tech stack:** C++17 for the D3D12 files (COM from C is fragile), C11
elsewhere; `d3d12.lib`, `dxgi.lib` and `fxc.exe` from the Windows SDK; WARP
for tests.

**Spec:** `docs/design/2026-12-14-gpu-renderer-design.md`

## Global constraints

- D3D12 builds only on Windows: CMake option `NATIVETM_D3D12` (default ON
  when `WIN32`, OFF elsewhere). Nothing beyond the Windows SDK is needed.
- Same contract as Vulkan: `dx_renderer_create` returns NULL when no device or
  scale outside 1–8; tests exit 77 (skipped) unless `NATIVETM_REQUIRE_D3D12=1`.
- Hardware adapters only, unless `NATIVETM_D3D12_WARP=1` allows Microsoft's
  software adapter (set by the tests and CI, never by the launcher).
- 1× output must match the software renderer under the same rule as Vulkan
  (all but 0.5% of pixels, at most 1 step); uploads, fills, copies,
  render-to-texture read-back and semi-transparency exact.
- Commits authored as ii7v0biscuit; no AI references anywhere.

## Decisions

- **Shared layer** `src/gpu/hw/`: `HwVertex` (today's `VkVertex`), the batch
  (`put`, `draw_prim`, `quad`, triangle/rect/line), dirty-page tracking and
  `hw_split`. A backend gives it two callbacks: draw a vertex range with a
  scissor, and copy native rectangles from VRAM to the sample texture.
- **Shader bindings:** `draw.hlsl`, `upload.hlsl`, `downscale.hlsl` use
  macros from a new `shaders/bindings.hlsli`: `[[vk::binding]]` /
  `[[vk::push_constant]]` under `NATIVETM_SPIRV` (passed to glslang),
  `register(t0)` / `register(b0)` otherwise.
- **Root signature:** 2 root constants at b0 (scale, true_colour; the blit
  passes use the first), one SRV table at t0. Shader-visible descriptor heap
  of 4 SRVs (sample, native, vram, spare).
- **Formats:** VRAM and sample `DXGI_FORMAT_B5G5R5A1_UNORM` for console colour
  when the device reports render-target and shader-load support, otherwise
  `R10G10B10A2_UNORM` (true colour always). Bit layout matches Vulkan's
  A1R5G5B5, so read-back unpacking is shared.
- **State tracking:** each texture records its current `D3D12_RESOURCE_STATES`;
  one helper transitions on demand (render target ↔ copy source/dest ↔ pixel
  shader resource).
- **Read-back and uploads** go through buffers with row pitch rounded up to
  256 bytes (`D3D12_TEXTURE_DATA_PITCH_ALIGNMENT`).
- **Submission:** one command list and allocator, executed and fence-waited at
  each flush, like Vulkan.
- **Launcher default** without `--renderer`: dx12, then vulkan, then software
  on Windows; vulkan then software elsewhere.

## Review focus

1. Read-back of widths whose byte size is not a multiple of 256 (pitch
   padding) — `read_scaled_odd_width` in Task 3.
2. A fill or copy right after a semi-transparent draw (texture left in the
   wrong state) — covered by the shared blend scenes, which mix them.
3. No hardware D3D12 device: launcher falls back instead of exiting —
   `launcher_falls_back` in Task 5.
4. Scale 8 on WARP (512 MB-class allocations) fails cleanly or works —
   `huge_scale_fails_cleanly` shared test.
5. Shaders still pass `spirv-val` after the binding macros — existing
   `vk_shaders_valid`.

---

### Task 1: Shared hardware layer and shared tests (Vulkan only)

**Files:** create `src/gpu/hw/hw_batch.{h,c}`, `src/gpu/hw/CMakeLists.txt`,
`src/gpu/vulkan/shaders/bindings.hlsli`; move the shaders to
`src/gpu/hw/shaders/`; slim `src/gpu/vulkan/vk_draw.c`; rename
`tests/gpu/vk_scenes.h` → `hw_scenes.h` and `test_vk_{vram,draw,texture,blend}.cpp`
→ `test_hw_*.cpp`.

**Produces:**
```c
typedef struct HwBatchOps {
    void* self;
    void (*draw)(void* self, uint32_t first, uint32_t count, const HwRect* clip); /* native clip */
    void (*copy_to_sample)(void* self, const HwRect* rects, uint32_t n);          /* emitted first */
} HwBatchOps;
void hw_batch_init(HwBatch* b, HwVertex* storage, uint32_t capacity, HwBatchOps ops);
void hw_triangle(HwBatch*, const GpuDrawState*, const GpuVertex v[3]);  /* + hw_rect, hw_line */
void hw_emit(HwBatch*);                     /* draw pending vertices */
void hw_mark_dirty(HwBatch*, int x, int y, int w, int h);
int hw_split(int x, int y, int w, int h, HwRect out[4]);
```
`hw_scenes.h` takes the backend from the build: `HW_CREATE(scale, tc)`,
`HW_DESTROY(b)`, `HW_READ_SCALED(...)`, `HW_REQUIRE_ENV` — CMake compiles each
`test_hw_X.cpp` as `test_vk_X` (and later `test_dx_X`).

- [ ] Move code without behaviour changes; the glslang call gains `-DNATIVETM_SPIRV`.
- [ ] Run: `NATIVETM_REQUIRE_VULKAN=1 ctest --test-dir build` — Expected: same 39 tests pass, same names.
- [ ] Commit "Share the hardware renderer's batching and tests between backends".

### Task 2: D3D12 build plumbing and device

**Files:** `src/gpu/d3d12/CMakeLists.txt`, `cmake/EmbedDxbc.cmake`,
`src/gpu/d3d12/dx_context.{h,cpp}`, `dx_renderer.{h,cpp}`,
`tests/gpu/test_dx_renderer.cpp`, `.github/workflows/ci.yml` (Windows:
`NATIVETM_REQUIRE_D3D12=1`, `NATIVETM_D3D12_WARP=1`).

**Produces:**
```c
GpuBackend* dx_renderer_create(uint16_t* vram, int scale, int true_colour); /* NULL if unavailable */
void dx_renderer_destroy(GpuBackend* b);
const char* dx_renderer_device_name(GpuBackend* b);                         /* UTF-8 adapter name */
int dx_renderer_read_scaled(GpuBackend* b, int x, int y, int w, int h, uint8_t* rgba);
```
`nativetm_embed_dxbc(var hlsl profile entry name)` runs
`fxc /nologo /T <profile> /E <entry> /Fh <name>.h /Vn <name> /DNATIVETM_DXBC`.
Device: `D3D12CreateDevice` on the first DXGI hardware adapter at
`D3D_FEATURE_LEVEL_11_0`; WARP adapter only with `NATIVETM_D3D12_WARP=1`.

Tests: `device_created_or_skipped`, `scale_out_of_range_rejected`,
`huge_scale_fails_cleanly`.
Expected in CI (Windows): pass on WARP. Locally: Linux skips the target.

### Task 3: VRAM textures, uploads, fills, copies and read-back

**Files:** `src/gpu/d3d12/dx_vram.cpp`. Tests: shared `test_hw_vram.cpp` as
`test_dx_vram` (scales 1 and 4), plus `read_scaled_odd_width` (w = 48 and
w = 1000 at 4×, compared against a full-width read) added to the shared file
so Vulkan runs it too.

### Task 4: Drawing, texturing, semi-transparency and mask

**Files:** `src/gpu/d3d12/dx_draw.cpp` (PSO, vertex buffer ring of 65535
`HwVertex`, the two `HwBatchOps` callbacks). Tests: shared draw, texture and
blend sources as `test_dx_draw`, `test_dx_texture`, `test_dx_blend`.

### Task 5: Launcher and end-to-end run

**Files:** `src/runtime/main_game.c`, `src/runtime/CMakeLists.txt`,
`tests/CMakeLists.txt`, `tests/gpu/vulkan_frame.cmake` → `backend_frame.cmake`
(takes the renderer name), `docs/building.md`.

`--renderer dx12|vulkan|software`; default order from Decisions; explicit
`dx12` without a device exits 1 with "Direct3D 12 is not available on this
machine". `--scale`/`--true-colour` apply to both hardware renderers.
Tests: `dx12_frame_shows_rectangle` (Windows, WARP via the environment),
`launcher_falls_back` (Windows; the test's ENVIRONMENT clears
`NATIVETM_D3D12_WARP`, so on a runner without a GPU it prints "using the
software renderer" and runs).
