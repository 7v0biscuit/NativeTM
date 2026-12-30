# Texture packs implementation plan

> Steps use checkbox (`- [ ]`) syntax for tracking. Executed task by task.

**Goal:** Replace any texture page the games draw, matched by page and palette, from PNGs in `mods/<game>/textures/`, with a dump mode that writes those PNGs.

**Architecture:** The GPU front end names textures (hash of the page's VRAM and the palette's entries, cached until something writes over them), dumps them, and reads the pack's folder. The hardware batch gives each textured vertex the layer of its replacement in a 32-layer texture array, uploading on first use; the draw shader samples that layer instead of the page.

**Tech Stack:** C (front end, hardware batch), C++ (Direct3D 12), HLSL compiled to SPIR-V and DXBC, stb_image and stb_image_write.

**Spec:** `docs/design/2026-12-30-texture-packs-design.md`

## Global Constraints

- File names: `<page>-<palette>.png` for 4-bit and 8-bit pages, `<page>.png` for 15-bit pages, each part 16 lowercase hex digits.
- Hash: 64-bit FNV-1a over each 16-bit VRAM value's low byte, then high byte (offset 0xcbf29ce484222325, prime 0x100000001b3). Fixed: names must never change between versions.
- Dumped images: 256 x 256, colour 0x0000 fully transparent, other texels opaque, 5-bit channels widened as `(c << 3) | (c >> 2)`.
- Pack images: square, 256, 512, 1024 or 2048 pixels; alpha below 128 is transparent.
- Layers: 32, each 1024 x 1024 RGBA8.
- Without a pack, every existing test's pixels stay as they are.
- Software renderer: no replacements.
- Texture packs stay on in online matches.

## Review Focus

- A broken or wrongly sized PNG in a pack: one message, that texture draws as the original, the game goes on. (Task 3 test `bad_images_are_skipped`.)
- More than 32 different replaced textures in one frame: each still draws its own replacement, never another's. (Task 4 test `thirty_three_textures_each_draw_their_own`.)
- A page that runs past VRAM's right edge (page 13 at 15 bits) hashes the wrapped columns. (Task 1 test `a_page_past_the_right_edge_wraps`.)
- A dump folder that can't be written: one message, the game goes on. (Task 2 test `an_unwritable_dump_folder_is_reported_once`.)
- A page the game changes after it was named gets a new name and draws as the original. (Task 4 test `a_changed_page_draws_as_the_original`.)

---

### Task 1: Texture names

**Files:**
- Create: `src/gpu/texkey.h`, `src/gpu/texkey.c`
- Modify: `src/gpu/gp0.c` (fill, copy, upload end, `gpu_put` call `texkey_written`), `src/gpu/gpu.c` (`gpu_reset` calls `texkey_reset`), `src/gpu/CMakeLists.txt`
- Test: `tests/gpu/test_texkey.cpp`, `tests/CMakeLists.txt`

**Interfaces:**
- Produces: `typedef struct { uint64_t page, palette; int depth; } TexKey;` (palette 0 at depth 2), `uint64_t texkey_hash(const uint16_t* values, size_t n)`, `void texkey_reset(void)`, `void texkey_written(int x, int y, int w, int h)` (may wrap), `int texkey_of(uint16_t texpage, uint16_t clut, TexKey* out)` (1 when named; depth 3 counts as 2), `void texkey_name(const TexKey* k, char out[40])`.

- [ ] **Step 1: Write the failing tests** in `tests/gpu/test_texkey.cpp`:
  - `hash_is_fnv1a_over_low_then_high_bytes`: `texkey_hash({0x1234, 0xABCD}, 2) == 0x462038d925b18c13`, `texkey_hash(nullptr, 0) == 0xcbf29ce484222325`.
  - `names_have_page_and_palette`: a key {0x1, 0x2, 0} names `0000000000000001-0000000000000002.png`; {0x1, 0, 2} names `0000000000000001.png`.
  - `another_palette_keeps_the_page_name`: same 4-bit page with CLUTs at two rows holding different entries: equal `page`, different `palette`.
  - `writing_into_the_page_changes_its_name`: upload one word inside the page, `page` changes; upload outside the page and its palette, nothing changes.
  - `a_page_past_the_right_edge_wraps`: 15-bit page 13 (x 832, 256 wide) hashes columns 832-1023 then 0-63; changing column 10 changes `page`.
- [ ] **Step 2: Run** `ctest --test-dir build -R texkey`. Expected: fails to build (`texkey.h` missing).
- [ ] **Step 3: Implement** `texkey.c`. Page: x `(texpage & 15) * 64`, y `((texpage >> 4) & 1) * 256`, width `64 << depth` VRAM values, 256 rows, x wrapping at 1024. Palette: x `(clut & 63) * 16`, y `(clut >> 6) & 511`, 16 values at depth 0 and 256 at depth 1, x wrapping. Cache each page's and palette's hash with the write count of the VRAM it covers, so `texkey_of` only rehashes after `texkey_written` overlaps it.
- [ ] **Step 4: Run** the same. Expected: pass; the full suite still passes.
- [ ] **Step 5: Commit** "GPU: name textures by page and palette".

### Task 2: Dumping

**Files:**
- Create: `third_party/stb/stb_image_write.h` (upstream v1.16, unmodified), `src/gpu/texdump.h`, `src/gpu/texdump.c`
- Modify: `src/gpu/gp0.c` (each textured triangle, quad and sprite calls `texdump_draw(s.texpage, s.clut)` when dumping), `src/gpu/CMakeLists.txt`
- Test: `tests/gpu/test_texdump.cpp`

**Interfaces:**
- Consumes: Task 1.
- Produces: `void texdump_set_dir(const char* dir)` (NULL: off), `void texdump_decode(uint16_t texpage, uint16_t clut, uint8_t rgba[256 * 256 * 4])`, `void texdump_draw(uint16_t texpage, uint16_t clut)`, `int texdump_count(void)` (files written).

- [ ] **Step 1: Write the failing tests:**
  - `decode_reads_4_bit_texels_through_the_palette`: texel u=1 of a word 0x0021 picks entry 2; entry 0 decodes to alpha 0; entry 0x7FFF decodes to (255, 255, 255, 255).
  - `a_texture_is_dumped_once_under_its_name`: two draws of the same page and palette write one file named `texkey_name`, and its pixels read back with stb_image equal `texdump_decode`.
  - `an_unwritable_dump_folder_is_reported_once`: a folder under a file; two draws print one message and `texdump_count() == 0`.
- [ ] **Step 2: Run** `ctest --test-dir build -R texdump`. Expected: fails to build.
- [ ] **Step 3: Implement**, remembering names already written.
- [ ] **Step 4: Run.** Expected: pass.
- [ ] **Step 5: Commit** "GPU: dump textures as PNGs named for packs".

### Task 3: Packs

**Files:**
- Create: `src/gpu/texpack.h`, `src/gpu/texpack.c`
- Test: `tests/gpu/test_texpack.cpp`

**Interfaces:**
- Consumes: Task 1.
- Produces: `int texpack_open(const char* dir)` (the number of names found; files not named like a texture are left out), `void texpack_close(void)`, `int texpack_has(const TexKey* k)`, `int texpack_load(const TexKey* k, uint8_t* rgba)` into 1024 x 1024 RGBA (0, or -1 after which `texpack_has` is 0 for it).

- [ ] **Step 1: Write the failing tests:**
  - `a_pack_lists_its_texture_names`: a folder with two named PNGs and `readme.txt` opens with 2; `texpack_has` is 1 for those keys and 0 for another.
  - `smaller_images_are_scaled_up`: a 256 image loads with each pixel repeated 4 x 4.
  - `bad_images_are_skipped`: a 300 x 300 PNG and a file of junk bytes each return -1 with one message, and `texpack_has` is then 0.
- [ ] **Step 2: Run** `ctest --test-dir build -R texpack`. Expected: fails to build.
- [ ] **Step 3: Implement**: 2048 images are averaged 2 x 2 to 1024.
- [ ] **Step 4: Run.** Expected: pass.
- [ ] **Step 5: Commit** "GPU: read texture packs".

### Task 4: Drawing replacements

**Files:**
- Create: `src/gpu/hw/hw_layers.h`, `src/gpu/hw/hw_layers.c`
- Modify: `src/gpu/hw/hw_batch.h` (`HwVertex.layer`, 44 bytes; `HwBatchOps.upload_layer`), `src/gpu/hw/hw_batch.c` (textured vertices get `hw_layer_for`), `src/gpu/hw/shaders/bindings.hlsli` (`TEXTURE_T1`, `SAMPLER_S0`), `src/gpu/hw/shaders/draw.hlsl`, `src/gpu/vulkan/vk_draw.c`, `src/gpu/vulkan/vk_vram.c`, `src/gpu/vulkan/vk_internal.h`, `src/gpu/d3d12/dx_vram.cpp`, `src/gpu/d3d12/dx_internal.h`
- Test: `tests/gpu/test_hw_texture.cpp` (both renderers)

**Interfaces:**
- Consumes: Tasks 1 and 3.
- Produces: `uint32_t hw_layer_for(HwBatch* b, const GpuDrawState* st)` (0, or layer + 1), `HwBatchOps.upload_layer(void* self, int layer, const uint8_t* rgba1024)` (returns 0 on success).

- [ ] **Step 1: Write the failing tests**, each loading a 4-bit page and palette, writing a 256 x 256 PNG under that key's name into a temporary folder and `texpack_open` on it:
  - `a_pack_texture_replaces_the_page`: a sprite draws the PNG's colour (within 1 step) where the console's colour differs.
  - `another_palette_draws_as_the_original`: the same page with a second palette matches the software renderer.
  - `transparent_pack_pixels_leave_the_pixel_undrawn`: alpha 0 there keeps the background.
  - `a_changed_page_draws_as_the_original`: after an upload into the page, the sprite matches the software renderer.
  - `thirty_three_textures_each_draw_their_own`: 33 palettes, each with its own PNG colour, drawn as 33 sprites in one frame and again in reverse order: every sprite shows its own colour.
- [ ] **Step 2: Run** `ctest --test-dir build -R vk_texture`. Expected: the new tests fail.
- [ ] **Step 3: Implement.** `hw_layer_for`: for a textured primitive with `texpack_has`, the layer already holding its key, else the least recently used layer: `hw_emit` first (pending vertices are drawn before the layer changes), then `texpack_load` and `upload_layer`. Shader: with `layer != 0`, sample `replacements` at the window-applied texel position / 256 with a linear clamp sampler; alpha below 0.5 discards; the colour stands for the texel's channels; bit 15 comes from the original texel. Vulkan: bindings 1 (sampled image array) and 2 (sampler); a 4 MB staging buffer for uploads. Direct3D 12: a third root parameter, a descriptor table with one SRV at t1 (the array), set for draws, and one static linear clamp sampler at s0.
- [ ] **Step 4: Run** `ctest --test-dir build -R "vk_|hw_"`. Expected: pass, and all the old renderer tests unchanged.
- [ ] **Step 5: Commit** "Renderers: draw texture pack replacements".

### Task 5: Options, player and docs

**Files:**
- Modify: `src/runtime/main_game.c` (`--dump-textures DIR`, `--texture-pack DIR`; prints `[nativetm] texture pack: N textures from DIR` and `[nativetm] dumping textures to DIR`), `tools/player/player.cpp` (passes both with their values; adds `--texture-pack <mods>/<game>/textures` when that folder exists, online too), `docs/building.md`, `docs/modding.md` (how to make a pack), `tests/CMakeLists.txt`
- Test: `player_passes_texture_pack` (a `mods/test/textures` folder with one named PNG; regex `texture pack: 1 textures`), `player_passes_dump_textures` (regex `dumping textures to`).

- [ ] **Step 1: Write the failing tests.**
- [ ] **Step 2: Run** `ctest --test-dir build -R player_passes`. Expected: the two new ones fail.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run.** Expected: pass; full suite passes.
- [ ] **Step 5: Commit** "Texture packs from the mods folder, and --dump-textures".

### Task 6: Twisted Metal

- [ ] Dump a Twisted Metal match on Vulkan, change one dumped PNG's colours, run the match again with that pack, and check the change shows in a screenshot and nothing else differs. Record the result in the known-issues or status page.
