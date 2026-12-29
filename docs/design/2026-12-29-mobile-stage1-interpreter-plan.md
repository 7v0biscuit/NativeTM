# Mobile stage 1: the interpreter on PC

**Goal:** a MIPS interpreter that plays all five games from the disc alone,
with every correction and mod working, and that matches the native build
picture for picture.

**Architecture:** `src/interp` runs game code on the same `CPUContext` and
runtime calls as the generated C, with the same timing rules. The recompiler
gets an `interp-logic` command that builds a game's corrections, mods and
config hooks into a module for the interpreter, and its analysis runs at load
time on the code in RAM. A new program, `nativetm-interp`, plays any of the
five games through it.

**Tech stack:** C11 for the interpreter and runtime, C++20 for the recompiler
and tests, CMake, the existing `tests/testing.h` harness.

**Spec:** `docs/design/2026-12-29-mobile-design.md`

## Global constraints

- No game data in the repository: no disc files, no recompiled or captured
  code, no disassembly. Generated interpreter modules hold only NativeTM's
  own C and addresses from the configs, and are built into `generated/` like
  today (git-ignored).
- The interpreter's behaviour is the recompiler's, not the console's: where
  the two differ (loads take effect at once, no load delay), the interpreter
  does what the generated C does. Matching native is the requirement.
- The same runtime helpers for the same instructions: `rt_mult`, `rt_multu`,
  `rt_div`, `rt_divu`, `rt_lwl`, `rt_lwr`, `rt_swl`, `rt_swr`, `rt_lwc2`,
  `rt_swc2`, `rt_mfc2`, `rt_mtc2`, `rt_cfc2`, `rt_ctc2`, `rt_gte_command`,
  `rt_mfc0`, `rt_mtc0`, `rt_rfe`, `rt_syscall`, `rt_break`, `rt_invalid`,
  `rt_bios_call`, `rt_push`, `rt_pop`, `rt_return`.
- The same timing: on entering a function, `rt_loop_tick(min(items, 64))`;
  on a taken backward branch or jump inside the function,
  `(pc - target) / 4 + 2` cycles, charged with `rt_loop_tick` if
  `[target, pc + 4]` stores to memory other than through `sp`, otherwise
  with `rt_wait_tick` (as in `tools/recomp/emit.cpp`, `close_loop` and
  `go_charged`).
- Player-facing text and docs follow the project's writing rules: no em
  dashes, plain words. Commits are authored as ii7v0biscuit with no trailers.

## Review focus

1. Code that changes in RAM after it first ran (overlays loaded over older
   ones): the interpreter must run the new code, never a stale decode.
2. A `jr` into the middle of a function through a jump table: runs from that
   address with no entry charge, as the generated `goto` does.
3. A correction (C) that calls its `original_`, which calls another
   corrected routine: nested interpreter and C frames return in order.
4. An unknown instruction or a branch in a delay slot: reported through
   `rt_invalid` at the same address as native.
5. A call to an address no analysis covers (code built at run time): the
   analysis runs on that address first, then the call proceeds.

---

### Task 1: The call target reaches the callee

**Files:**
- Modify: `src/runtime/dispatch.c`, `src/runtime/main_game.c`, `src/runtime/psx_runtime.h`
- Test: `tests/runtime/test_runtime.cpp`

**Interfaces:**
- Produces: before any `RecompFunc` is called by `rt_call_indirect`,
  `rt_jr_external` or the game's entry, `ctx->pc` holds the address being
  called. `extern uint32_t rt_entry_pc;` (set from the loaded program's
  header; the native build sets it to `recomp_entry_pc`).

- [ ] **Step 1: Write the failing tests** `dispatch_sets_pc_for_indirect_call`
  and `dispatch_sets_pc_for_external_jr`: a stub `RecompFunc` records
  `ctx->pc`; calling `rt_call_indirect(ctx, 0x80012340)` records
  `0x80012340`, and the same for `rt_jr_external`.
- [ ] **Step 2: Run** `ctest --test-dir build -R '^runtime$'`. Expected: FAIL
  on both.
- [ ] **Step 3: Implement:** set `ctx->pc = target` before each call in
  `dispatch.c`; in `main_game.c` start from `rt_entry_pc`, which
  `mem_load_exe` fills in from the program header.
- [ ] **Step 4: Run** the full suite. Expected: all pass (the native build
  ignores `ctx->pc` on entry).
- [ ] **Step 5: Commit.**

### Task 2: The interpreter core

**Files:**
- Create: `src/interp/interp.h`, `src/interp/interp.c`, `src/interp/CMakeLists.txt`
- Modify: `CMakeLists.txt`, `tests/CMakeLists.txt` (the `ref_interp` users
  link `nativetm_interp` instead; `tests/ref_interp/` is removed)
- Test: `tests/interp/test_interp.cpp` (starts from the old
  `tests/ref_interp/test_interp.cpp` cases)

**Interfaces:**
- Consumes: Task 1's `ctx->pc` on entry.
- Produces:
  ```c
  typedef struct InterpFunc { uint32_t start, end, items; } InterpFunc;
  void interp_set_functions(const InterpFunc* f, size_t n); /* sorted by start */
  void interp_call(CPUContext* ctx, uint32_t addr);         /* runs addr until it returns */
  void interp_enter(CPUContext* ctx);                       /* interp_call(ctx, ctx->pc) */
  int interp_run(CPUContext* ctx, uint32_t exit_pc, uint64_t max_steps); /* kept for the e2e tests */
  ```
  `interp_call` returns when the function returns to the `ra` it was entered
  with. Inside a function, branches and jumps whose target lies inside
  `[start, end)` are taken in place; others are tail calls. `jal`/`jalr`
  push the link with `rt_push` and run the callee as a call.

- [ ] **Step 1: Write the failing tests**, one per behaviour, each a short
  program built with `tests/programs/asm.h` and run with `interp_call`:
  `alu_and_shifts`, `mult_div_use_runtime_helpers`, `unaligned_loads_stores`,
  `branch_delay_slot_runs`, `branch_likely_absent` (the R3000A has none:
  their encodings go to `rt_invalid`), `jal_jr_return`, `jump_table_jr`,
  `entry_charge_is_items_capped_at_64` (reads `rt_cycles()` around a call to
  a 70-item function: 64 more), `loop_charge_work_vs_wait` (a loop with a
  global store charges `rt_loop_tick`, one with only a stack store charges
  `rt_wait_tick`), `code_rewritten_in_ram_runs_new_code`,
  `branch_in_delay_slot_is_invalid`.
- [ ] **Step 2: Run** `ctest --test-dir build -R '^interp$'`. Expected: FAIL
  (no `nativetm_interp`).
- [ ] **Step 3: Implement** in `src/interp/interp.c`: fetch with
  `mem_read32` on every instruction (no decode cache in this stage), decode
  with the field layout in `tools/recomp/mips.h`, and execute with the
  runtime helpers listed in Global Constraints.
- [ ] **Step 4: Run** the interp tests and every `e2e_*` test (now on
  `nativetm_interp`). Expected: all pass.
- [ ] **Step 5: Commit.**

### Task 3: Analysis on the code in RAM

**Files:**
- Create: `src/interp/analyze.cpp`, `src/interp/analyze.h`
- Modify: `src/interp/CMakeLists.txt` (links `nativetm_recomp_lib`)
- Test: `tests/interp/test_analyze.cpp`

**Interfaces:**
- Consumes: the recompiler's function finding in `tools/recomp/analysis.cpp`.
- Produces:
  ```c
  /* Finds the functions reachable from the given entries in the code now in
     RAM, with the same bounds and item counts the recompiler would give. */
  size_t interp_analyze(const uint32_t* entries, size_t n_entries, InterpFunc* out, size_t cap);
  void interp_set_analyzer(size_t (*analyze)(uint32_t addr, InterpFunc* out, size_t cap));
  ```
  When `interp_call` is given an address no known function covers, it asks
  the analyzer for the functions from there and adds them.

- [ ] **Step 1: Write the failing tests** `analyze_matches_recompiler` (for
  each program in `tests/programs`, the bounds and item counts equal the
  ones `nativetm-recomp` emits for it) and `unknown_call_is_analyzed_first`.
- [ ] **Step 2: Run** them. Expected: FAIL.
- [ ] **Step 3: Implement** by running the recompiler's analysis over a view
  of emulated RAM; item counts follow `emit.cpp`'s rule (an instruction with
  a delay slot and its slot are one item).
- [ ] **Step 4: Run** them. Expected: PASS.
- [ ] **Step 5: Commit.**

### Task 4: Corrections, mods and config hooks under the interpreter

**Files:**
- Modify: `tools/recomp/main.cpp`, `tools/recomp/recompile.cpp`, `tools/recomp/emit.cpp`
- Create: `src/interp/hooks.h`
- Test: `tests/recomp/test_recomp_interp_logic.cpp`, `tests/e2e/` (a new
  `e2e_interp_mod` beside `e2e_calls_mod`)

**Interfaces:**
- Consumes: Task 2's `interp_call`.
- Produces: `nativetm-recomp interp-logic CONFIG --out DIR [--mods DIR]`
  writes `DIR/interp_logic.c`, holding:
  - the game's `logic.c` and the player's code mods, renamed and chained
    exactly as for the native build, with each first `original_func_X`
    defined as `interp_call(ctx, 0xX)`;
  - the config's entry hooks (imports, `recomp_linking`, `recomp_placed`)
    as wrappers on their functions;
  - `const InterpOverride interp_overrides[]` and its count, where
    `typedef struct InterpOverride { uint32_t addr; RecompFunc fn; } InterpOverride;`
  - `const InterpStatSite interp_stat_sites[]` (instruction address and stat
    index, for stats set by an instruction) and `const uint32_t
    interp_code_patches[]` (address and replacement pairs);
  - the data tables the native build already generates (`recomp_result`,
    `recomp_online`, `recomp_show`, the stats list, `recomp_cpu_speed`).

  The interpreter calls an override instead of interpreting its address,
  runs `rt_stat` at a stat site as the generated code does, and applies code
  patches whenever the patched address is (re)loaded (after the program
  loads and in `recomp_placed`).

- [ ] **Step 1: Write the failing tests:** `interp_logic_has_no_game_code`
  (the output for every game's config contains no instruction words from the
  program: only names, addresses and NativeTM's C), `override_replaces_call`,
  `original_runs_interpreted`, `nested_override_calls_return_in_order`,
  `stat_site_uses_rt_stat`, `patch_applies_after_reload`.
- [ ] **Step 2: Run** them. Expected: FAIL.
- [ ] **Step 3: Implement** the command by reusing the renaming in
  `recompile.cpp` and the hook emission in `emit.cpp`.
- [ ] **Step 4: Run** the full suite. Expected: all pass.
- [ ] **Step 5: Commit.**

### Task 5: `nativetm-interp`, one program for all five games

**Files:**
- Create: `src/runtime/main_interp.c`, `games/interp/CMakeLists.txt`
- Modify: `CMakeLists.txt`, `tools/player/build_game.cpp` (a `--interpreter`
  choice that runs `nativetm-interp` instead of building)
- Test: `tests/e2e/` (`e2e_interp_program` runs a test disc through it)

**Interfaces:**
- Consumes: Tasks 1 to 4.
- Produces: `nativetm-interp [the same options as nativetm-<game>] DISC`
  identifies the game by the program's SHA-256 (the config's `program`),
  installs that game's overrides, stat sites, patches, tables and analysis,
  and runs it. In this build `recomp_lookup` returns `interp_enter` for every
  address (or the override), and `rt_entry_pc` comes from the program header.

- [ ] **Step 1: Write the failing test** `e2e_interp_program`: a test disc
  made by `tests/programs/make_test_exes.cpp` runs to its end screen and its
  final `rt_state_hash()` equals the native run's.
- [ ] **Step 2: Run** it. Expected: FAIL.
- [ ] **Step 3: Implement** `main_interp.c` around the existing
  `main_game.c` loop, with the game chosen at start.
- [ ] **Step 4: Run** the full suite. Expected: all pass.
- [ ] **Step 5: Commit.**

### Task 6: Picture-for-picture matching on all five games

**Files:**
- Create: `tools/check_interp_match.py`
- Modify: `docs/building.md`, `docs/status.md`, `docs/known-issues.md`
- Test: the script itself, run locally with the discs (they never go in CI)

**Interfaces:**
- Consumes: `nativetm-<game>` and `nativetm-interp` with `--headless
  --input SCRIPT --frames N --hash-every 1`.
- Produces: `check_interp_match.py GAME DISC [--logic 60]` runs both with the
  same input script (the ranked menu route into a match, then fixed driving)
  and reports the first frame whose state hash differs, or "match".

- [ ] **Step 1: Write the script** and run it for TM1. Expected: it reports
  a frame number or "match".
- [ ] **Step 2: Fix every difference** it finds in the interpreter until all
  five games report "match" for 3 600 frames at the original pace and at 60.
  Each fix gets a failing test in `tests/interp/` first.
- [ ] **Step 3: Update the docs:** how to run `nativetm-interp`, and the
  status of the phone work.
- [ ] **Step 4: Run** the full suite. Expected: all pass.
- [ ] **Step 5: Commit.**
