# Enhanced GPU renderer: design

## Intent

NativeTM's recompiled games currently throw away everything they send to the
PlayStation GPU. This work makes them draw: the GPU's commands are turned into
frames on a PC graphics card, at a higher internal resolution than the original
hardware, through **Direct3D 12** (Windows) or **Vulkan** (Windows, Linux).

The goal is games that **look better than on the PlayStation** while staying
faithful to how they draw. The runtime is shared, so every game (TM1, TM2, TM3,
TM4, Small Brawl) gets the renderer; Twisted Metal 1 is the first game it is
tried on.

## Goals

- Emulate the GPU's command interface (GP0/GP1 ports), its 1 MB of VRAM, and
  DMA channel 2 (linked-list draw packets and block transfers of image data).
- Render every primitive the GPU supports: flat/shaded/textured triangles and
  quads, rectangles/sprites, lines and polylines, fills, VRAM uploads,
  downloads and copies, with 4/8/15-bit textures, palettes (CLUTs),
  semi-transparency modes, mask bit, dithering, draw area and offset.
- Render at an internal resolution scale of 1× to 8× (default 4×), with optional bilinear texture filtering and dithering
  turned off above 1× ("true colour").
- Two hand-written GPU backends behind one interface: **Vulkan** and
  **Direct3D 12**. Selectable with `--renderer vulkan|dx12|software`.
- A **software reference renderer** at 1×, pixel-exact to the GPU's documented
  rasterization rules. Tests compare against it; it is also a renderer choice.
- A window (SDL3) showing the display area the game selects, scaled to fit,
  with aspect ratio kept.
- Minimal timing so games advance frame to frame: vertical blank interrupts,
  the root counters (timers), and the BIOS event/interrupt-hook calls games use
  to wait for them.
- A headless mode (`--headless --frames N --dump DIR`) that runs without a
  window and saves frames as image files, for tests and debugging.

## Non-goals (for this project)

- Widescreen (needs per-game changes to the game's own camera code).
- Fixing polygon wobble / texture swim (PGXP-style precision): done in the
  GTE project that follows this one. The renderer's vertex format carries
  positions with sub-pixel precision from the start so that fix can feed it.
- GTE maths, sound, CD streaming, controllers: separate projects.
- OpenGL, Metal.

## Anti-goals

- No game data in the repository or test suite; all tests use synthetic
  command lists.
- No rendering that is "prettier but wrong": at 1× the GPU backends must match
  the software reference closely (see Testing), and VRAM effects games rely on
  (render-to-texture, framebuffer copies, palette tricks) must keep working at
  every scale.

## Constraints

- Direct3D 12 exists only on Windows; Vulkan runs on Windows and Linux
  (macOS only through MoltenVK, not a target here).
- Development happens on Linux without a graphics card: Vulkan is built and
  tested here on a software Vulkan driver (Mesa lavapipe). Direct3D 12 is built
  and tested only in CI on Windows runners, using the WARP software adapter.
- Recompiled code runs on the host thread and cannot be interrupted: interrupts
  are delivered at safe points (see Timing).
- Third-party code is fetched at configure time by CMake (FetchContent), pinned
  to exact versions: SDL3 (window, input), Vulkan-Headers and volk (Vulkan
  loading without the Vulkan SDK), glslang (HLSL → SPIR-V). Direct3D 12 uses
  the Windows SDK only. The recompiler and its tests keep building without any
  of these (`NATIVETM_RENDERER=OFF`).

## Approaches

1. **Two hand-written backends behind a NativeTM interface (chosen).** Full
   control over the hard part, VRAM effects at high resolution; nothing between
   the renderer and the driver. Costs roughly twice the backend code.
2. **One backend on SDL3's GPU layer** (which runs on D3D12, Vulkan and Metal).
   About half the code and macOS for free, but less control over render-to-
   texture, copies and readback, and an extra layer to work around if it lacks
   something.
3. **Software rendering plus an upscaling filter.** Simplest, but it cannot
   render at a higher internal resolution, so it does not deliver "looks better".

The user chose approach 1.

## Design

### Layers

```
recompiled game code
   │  mem_write32(0x1F801810 GP0 / 0x1F801814 GP1), DMA registers
   ▼
src/gpu/      GPU front end (C): ports, DMA2, command parser, GPU state,
              VRAM shadow, display state. Produces a backend-neutral
              command stream.
   ▼
RendererBackend interface (C function table)
   ├── src/gpu/soft/    software reference rasterizer (1×, CPU)
   ├── src/gpu/vulkan/  Vulkan backend
   └── src/gpu/d3d12/   Direct3D 12 backend
src/platform/ SDL3 window, frame pacing, presenting the backend's output
src/runtime/  timing: VBlank, root counters, interrupt delivery, BIOS hooks
```

### Front end

- GP0/GP1 writes and DMA2 transfers go through one command parser that
  accumulates command words and decodes GP0 packets (with their variable
  lengths for polylines and VRAM transfers) and GP1 control commands.
- The front end keeps all GPU state (texpage, texture window, draw area, draw
  offset, mask settings, display area/mode) and a **1× shadow copy of VRAM** in
  host memory. The shadow is the source of truth for VRAM reads by the game
  (GPUREAD, VRAM→CPU), which happen rarely; it is synchronised from the backend
  only when the game reads.
- Drawing is batched: consecutive primitives with the same state become one
  batch of vertices (position, colour, texture coordinate, texpage/CLUT/mode
  flags per vertex) handed to the backend at state changes, VRAM transfers,
  or end of frame.
- DMA channel 2 supports linked-list mode (ordering tables, as produced by the
  PsyQ `DrawOTag`) and block mode (image uploads). DMA completes immediately;
  its interrupt flag is raised for the game to see.

### Backend interface

One table of functions, implemented three times:

```
init(scale, filter, true_colour), shutdown()
draw_batch(vertices, count, state)
fill_rect(rect, colour)
vram_write(rect, pixels)      // CPU → VRAM, 1× pixels
vram_read(rect, pixels_out)   // VRAM → CPU, downscaled to 1×
vram_copy(src_rect, dst_rect)
present(display_area, display_mode) / read_back_frame(image_out)
```

### GPU backends (Vulkan, D3D12)

- VRAM lives on the graphics card as a **1024·S × 512·S** render target
  (S = scale), 16-bit content stored in RGBA8 plus the mask bit, so the game's
  framebuffers, textures and palettes all live in it, exactly like on the
  console.
- Textured primitives sample the scaled VRAM in the pixel shader: 4/8-bit
  texels are fetched as palette indices and looked up in the CLUT, also in VRAM.
  Index fetches use native texel positions so palette lookups stay exact at any
  scale.
- Before drawing with a texture page that overlaps the current draw target, the
  overlapping region is copied to a separate texture (read-after-write hazard).
- Semi-transparency modes and the mask bit map to blend state where possible
  and to shader logic where not (mode 2, "B − F", uses reverse subtract).
- One shader source in HLSL: D3D12 compiles it at build time with the Windows
  SDK's `fxc` (shader model 5.1, no extra download); Vulkan gets SPIR-V from the same file through glslang at
  build time. Both are embedded in the executable.
- Presenting copies the display area from VRAM (scaled) into the swapchain,
  keeping aspect ratio, with 24-bit display mode (movies) handled by a dedicated
  shader.

### Software reference renderer

- Draws directly into the 1× VRAM following the documented GPU rules: top-left
  fill convention, no sub-pixel precision, colour interpolation and dithering
  matrix, texture window, all semi-transparency modes, mask bit.
- Used by tests as the expected output, and available as `--renderer software`.

### Timing (minimal)

- VBlank is generated from host time at 60 Hz (NTSC) and the root counters run
  from a cycle estimate based on host time.
- Interrupts are delivered at safe points: whenever the game reads the
  interrupt status register, a timer, GPUSTAT, or calls a BIOS function. The
  runtime then calls the handlers the game registered through the BIOS
  (`SysEnqIntRP`, events/`OpenEvent`/`TestEvent`/`WaitEvent`, `HookEntryInt`).
- This is enough for VSync waits and frame loops, not for cycle-exact timing.

### Settings

Command-line options on every game executable:
`--renderer vulkan|dx12|software` (default: dx12 on Windows, vulkan elsewhere),
`--scale 1-8` (default 4), `--filter nearest|bilinear` (default nearest),
`--true-colour on|off` (default on above 1×),
`--fullscreen`, `--headless --frames N --dump DIR`.

### Testing

- **Front end:** unit tests feeding command words and DMA lists, checking the
  decoded batches and state.
- **Software renderer:** pixel-exact tests per primitive and feature against
  hand-computed expected images (small, generated in the test code).
- **GPU backends:** the same synthetic scenes rendered headless at 1× and
  compared to the software renderer: fewer than 0.5% of pixels may differ, by
  at most 1 step per channel. At 4× the same scenes are downscaled and checked
  the same way, plus VRAM read-back of render-to-texture results must be exact.
- Vulkan tests run here and in CI (Linux, Mesa lavapipe). D3D12 tests run in CI
  on Windows with WARP. A backend test is skipped, not failed, when no device
  is available, and CI checks that it did run.

### Build order

1. Front end, DMA2, software renderer, timing, headless mode.
2. Vulkan backend.
3. Direct3D 12 backend.
4. SDL3 window, presenting and settings.

Each stage is usable on its own and passes its tests before the next starts.

### Calls made while writing this up

Default scale 4×; D3D12 shaders compiled with the Windows SDK's `fxc`
(shader model 5.1) so no extra compiler is needed; true colour on by default
above 1×.

### Left to the builder

Vertex layout and batch sizes; descriptor/root-signature layout; how hazards
are tracked (per texture page or per rectangle); the image format for dumped
frames (PNG via a small built-in encoder, or BMP); exact pinned versions of
third-party code.
