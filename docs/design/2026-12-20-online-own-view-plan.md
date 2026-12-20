# Online Own View Implementation Plan

**Goal:** In online matches each PC shows only its own player's view, full screen, while both games stay in step.

**Architecture:** A per-game `[online]` section says how the screen is split and when. While that condition holds, the 3D maths chip halves projected heights (or widths) on both PCs; the GPU draws flat vertices inside a half-screen drawing area at half height toward the nearer edge; the launcher shows only the local player's half, stretched to the full picture.

**Tech Stack:** C17 runtime, C++17 recompiler, CMake/CTest, Python test scripts.

**Spec:** `docs/design/2026-12-20-online-own-view-design.md`

## Global Constraints

- Nothing in this feature may make the two PCs' game memory differ: the 3D maths chip change depends only on game memory and applies to both halves on both PCs; HUD and display changes stay in the renderer and launcher.
- Applies only online (`--net-host` / `--net-join`) or with `--own-view 1|2`; offline split screen is unchanged.
- Host = controller 1, joiner = controller 2. `top-bottom`: controller 1 top half; `left-right`: controller 1 left half.
- Widescreen stays off online, as today.
- Commits authored as ii7v0biscuit, no trailers, no AI names anywhere.

## Review Focus

- A 24-bit display (movies) or disabled display while the condition holds: show it uncropped, never crash.
- The condition switching on and off between frames (arena → winner screen → arena): squash, HUD and crop follow on the next frame, with no leftover state.
- Controller 2 must get the bottom (or right) half, not the top.
- `--own-view` together with `--widescreen` offline: both apply (x 3/4, height halved) without one undoing the other.
- A game without `[online]`: `--own-view` prints that the game has no split view and changes nothing.

---

### Task 1: 3D maths chip halves projections while the split view is up

**Files:**
- Modify: `src/gte/gte.h`, `src/gte/gte_ops.c`
- Test: `tests/gte/test_gte_rtp.cpp`

**Interfaces:**
- Produces: `void gte_set_split_squash(int mode)` — 0 off, 1 halve projected y around OFY, 2 halve projected x around OFX. Applies to RTPS/RTPT rounded results and to the precise (unrounded) positions alike; combines with widescreen (x × 3/4 then × 1/2 for mode 2).

- [ ] **Step 1: Write the failing test** `rtps_split_squash`: with the same inputs as the existing widescreen test, mode 1 gives SY = OFY + (normal SY − OFY)/2 (integer as the hardware path computes it) and unchanged SX; mode 2 halves SX around OFX; mode 0 restores normal output; precise y (via `gte_precise_sxy`) is halved likewise in mode 1.
- [ ] **Step 2: Run** `ctest --test-dir build -R gte_rtp` — Expected: FAIL (`gte_set_split_squash` undefined).
- [ ] **Step 3: Implement** in `rtp()`: scale `q * ir2` by 1/2 for mode 1 (and `q * ir1` for mode 2) before adding OFY/OFX, and the same factor in the precise `fy`/`fx`.
- [ ] **Step 4: Run** `ctest --test-dir build -R gte` — Expected: all pass.
- [ ] **Step 5: Commit** `git commit -m "GTE: halve projections while a split view is up"`

### Task 2: Flat drawing at half size inside a half-screen drawing area

**Files:**
- Modify: `src/gpu/gpu.h`, `src/gpu/gp0.c`
- Test: `tests/gpu/test_gp0.cpp` (or the existing GP0 vertex test file)

**Interfaces:**
- Produces: `void gpu_set_split_2d(int mode, GpuFrom3dLookup fn)` — mode 0 off, 1 top-bottom, 2 left-right. While on, a vertex not projected by the GTE (same test as widescreen: `addr == GPU_NO_ADDR || !fn(addr, xy)`), drawn while the drawing area's height (mode 1) or width (mode 2) is at most half the display's plus one, is halved around the centre of the shape's flat vertices (ruling during
execution: the first rule, halfway toward the nearer edge of the drawing
area, tore apart the stands and sprite effects in Twisted Metal).

- [ ] **Step 1: Write the failing test** `split_2d_halves_flat_vertices`: drawing area 0,0–319,119, offset 0,0, mode 1, a flat vertex at y 10 → 5, at y 110 → 115 (in pixels; 1/16 units in the check), x unchanged; a GTE-tagged vertex (lookup returns 1) unchanged; with a full-height area 0,0–319,239 nothing changes; mode 0 nothing changes.
- [ ] **Step 2: Run** the GP0 test — Expected: FAIL (undefined function).
- [ ] **Step 3: Implement** in `make_vertex()` after the widescreen step.
- [ ] **Step 4: Run** `ctest --test-dir build -R gpu` — Expected: all pass.
- [ ] **Step 5: Commit** `git commit -m "GPU: draw flat graphics at half size inside a split view"`

### Task 3: `[online]` config reaches the runtime

**Files:**
- Modify: `tools/recomp/config.{h,cpp}`, `tools/recomp/main.cpp` (`--online-split`, `--online-split-when`), `tools/recomp/emit.{h,cpp}`, `tools/recomp/recompile.{h,cpp}`, `tools/player/{build_game.cpp,player.cpp}` (pass it through; build key `nativetm-plugin-5`), `src/runtime/psx_runtime.h`, `src/plugin/{plugin_api.h,plugin_stub.c,plugin_host.{h,c}}` (API version 6), `tests/plugin/fake_game.c`
- Test: `tests/recomp/test_config.cpp`, `tests/plugin/test_plugin.cpp`

**Interfaces:**
- Produces: `typedef struct RecompOnlineView { uint32_t split, when_bytes, when_addr, when_value; } RecompOnlineView;` and `extern const RecompOnlineView recomp_online;` (split 0 none, 1 top-bottom, 2 left-right; all zero without `[online]`). Config: `OnlineView online` in `RecompConfig` with the same fields. `const RecompOnlineView* plugin_online_view(void)` on the host side.
- Config keys: `online.split = "top-bottom" | "left-right"`, `online.split_when = "u8|u16|u32 0xADDR == N"` (same address rules as `[result]`); both required together.

- [ ] **Step 1: Write the failing tests** `parses_the_online_view`: TM1's values parse to split 1, when 1/0x8017BA58/17; `left-right` gives 2; `split` alone, `split_when` alone, and `split = "diagonal"` are errors. Plugin test: the fake game's `recomp_online` comes across (split 1).
- [ ] **Step 2: Run** `ctest --test-dir build -R "recomp_config|plugin"` — Expected: FAIL to build.
- [ ] **Step 3: Implement** parsing, the generated `recomp_online` const next to `recomp_result`, the recompiler flags, and the plugin table field.
- [ ] **Step 4: Run** the full suite — Expected: all pass.
- [ ] **Step 5: Commit** `git commit -m "Config: [online] split view, through the recompiler and plugins"`

### Task 4: The launcher shows only the local player's view

**Files:**
- Create: `src/runtime/own_view.{h,c}`
- Modify: `src/runtime/CMakeLists.txt`, `src/runtime/main_game.c`, `src/gpu/frame.{h,c}`
- Test: `tests/runtime/test_own_view.cpp`, `tests/runtime/own_view.py` (e2e), `tests/CMakeLists.txt`

**Interfaces:**
- Consumes: Tasks 1–3.
- Produces:
  - `int own_view_active(const RecompOnlineView* v)` — 1 when `v->split` is set and the `split_when` value matches in memory.
  - `GpuDisplay own_view_area(GpuDisplay d, uint32_t split, int player)` — the local half (player 1 top/left, 2 bottom/right); returns `d` unchanged when `d.depth24` or `!d.enabled` or split is 0.
  - `int gpu_frame_rgb_area(GpuDisplay d, uint8_t* out, int* w, int* h)` — `gpu_frame_rgb` for a given area (`gpu_frame_rgb` calls it).
  - Launcher option `--own-view 1|2`; online sets it from `s_online`. Each frame end: `active = own_view_active(...)`; `gte_set_split_squash(active ? split : 0)`; `gpu_set_split_2d(active ? split : 0, rt_vertex_from_gte)`; window frames and `--dump` frames use `own_view_area`; dumped BMPs double each row (top-bottom) or column (left-right) so they keep the full size. Prints `[nativetm] own view: controller N` once when first active, and `[nativetm] own view: this game has no split view` once at start when `split` is 0.
- The 3D squash runs whenever own view is on in that copy; online both copies always have it on, so memory matches.

- [ ] **Step 1: Write the failing unit tests** `area_picks_each_half`: d = {0,0,320,240,0,1}: player 1 top-bottom → {0,0,320,120}, player 2 → {0,120,320,120}; left-right player 2 → {160,0,160,240}; depth24 or disabled → unchanged. `active_follows_memory`: condition u8 0x801F0000 == 1 false at 0, true after writing 1; split 0 never active.
- [ ] **Step 2: Write the failing e2e** `own_view.py`: build `launcher_duel_view` from the duel program recompiled with `--online-split top-bottom --online-split-when "u8 0x801F0000 == 1"` (the duel sets that byte at frame 300). Run `--headless --frames 400 --own-view 2 --dump D --dump-every 100`: output contains `[nativetm] own view: controller 2` exactly once; `frame_0400.bmp` has the same size as `frame_0100.bmp`, and its rows come in identical pairs. Running `launcher_duel` (no `[online]`) with `--own-view 1` prints `this game has no split view`. Both runs exit 0.
- [ ] **Step 3: Run** both — Expected: FAIL.
- [ ] **Step 4: Implement** `own_view.c`, `gpu_frame_rgb_area`, the launcher wiring (window path: pass the area to `window_frame`; the window already shows the picture at 4:3, so a half is stretched there).
- [ ] **Step 5: Run** the full suite — Expected: all pass.
- [ ] **Step 6: Commit** `git commit -m "Online: show only your own view, full screen"`

### Task 5: Twisted Metal 1 and docs

**Files:**
- Modify: `games/tm1/config.toml`, `games/*/config.toml` (commented `[online]` example), `docs/building.md`, `docs/design/2026-12-20-online-play-design.md` (point to the own-view design)

- [ ] **Step 1:** Add to TM1's config: `[online]`, `split = "top-bottom"`, `split_when = "u8 0x8017BA58 == 17"`.
- [ ] **Step 2: Check on the disc** (local only, never committed): recompile and build TM1, run the duel script with `--own-view 1` and `--own-view 2` to frame 3400 and dump; Expected: each frame shows one car's view full screen, HUD at normal size, menus before frame 2540 unchanged.
- [ ] **Step 3: Check sync:** run host and joiner on localhost with the same input script for 4,000 frames; Expected: no desync (exit 0, matching `[hash]` lines).
- [ ] **Step 4:** Document `[online]` and `--own-view` in `docs/building.md`.
- [ ] **Step 5: Run** the full suite, then commit `git commit -m "Twisted Metal: online own view"` and push.
