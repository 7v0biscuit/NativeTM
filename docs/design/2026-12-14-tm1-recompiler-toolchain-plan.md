# TM1 Recompiler Toolchain Implementation Plan

**Goal:** Tools that extract a user's Twisted Metal disc, recompile its PS-X EXE
into C, and link that C against a NativeTM runtime, all verified without the game.

**Architecture:** A C++17 command-line tool (`nativetm-recomp`) with `extract` and
`recompile` subcommands; a C11 runtime library (`nativetm_runtime`) that the
generated code links against; a reference MIPS interpreter used only by tests.
CMake builds everything; CTest runs unit tests and end-to-end comparisons.

**Tech Stack:** C++17, C11, CMake ≥ 3.16, CTest, GitHub Actions. No third-party
libraries.

**Spec:** `docs/design/2026-12-14-tm1-recompiler-toolchain.md`

## Global Constraints

- No copyrighted game data in the repo: no disc images, executables, extracted
  files, or code copied from the game. `extracted/` and `generated/` are ignored.
- Builds on Windows (MSVC), Linux (GCC/Clang) and macOS (Clang); no third-party
  dependencies.
- Guest: MIPS R3000A, little-endian, 2 MB RAM, 1 KB scratchpad at 0x1F800000,
  I/O at 0x1F801000–0x1F802FFF, BIOS ROM at 0x1FC00000 (512 KB). Host assumed
  little-endian.
- Commits are authored as `ii7v0biscuit`.

## Review Focus

1. A disc image whose first track is Mode 1 instead of Mode 2, or a plain
   `.iso`: extraction must still work (disc test covers 2352 Mode 2 and 2048).
2. A directory spanning more than one sector on the disc: all entries must be
   listed (disc test builds a multi-sector directory).
3. A delay-slot instruction that overwrites the register the branch tests: the
   branch must use the value from before the delay slot (branches program).
4. Division by zero and `0x80000000 / -1`: results must match R3000 behaviour,
   not crash the host (ALU program + runtime unit tests).
5. A function reached only through a function pointer: it must still be
   recompiled, by the prologue heuristic or a config entry (indirect program).

---

### Task 1: Build skeleton, test helper, game-data check, CI

**Files:** Create `CMakeLists.txt`, `tests/CMakeLists.txt`, `tests/testing.h`,
`tools/check_no_game_data.py`, `.github/workflows/ci.yml`; modify `.gitignore`
(add `generated/`).

- `tests/testing.h`: `CHECK(cond)`, `CHECK_EQ(a,b)`, `TEST(name)` registration and
  `int run_all_tests()` returning the failure count.
- `check_no_game_data.py`: fails if any git-tracked file has a disc/game
  extension from `.gitignore`, starts with `PS-X EXE`, has `CD001` at byte
  0x8001, or starts with the CD sync pattern `00 FF×10 00`.
- CI: build + `ctest` on ubuntu/windows/macos; separate job runs the check.

Verify: `cmake -B build && cmake --build build && ctest --test-dir build` succeeds
with zero tests; the check script exits 0.

### Task 2: PS-X EXE parser and MIPS decoder

**Files:** `tools/recomp/exe.{h,cpp}`, `tools/recomp/mips.{h,cpp}`,
`tests/recomp/test_exe.cpp`, `tests/recomp/test_mips.cpp`.

**Produces:**
- `struct PsxExe { uint32_t pc0, gp0, t_addr, t_size, b_addr, b_size, s_addr; std::vector<uint8_t> text; uint32_t word_at(uint32_t addr) const; bool contains(uint32_t addr) const; }`
- `bool parse_psx_exe(const std::vector<uint8_t>& file, PsxExe& out, std::string& err)`
- `enum class Op { ... }` covering every R3000A op; `struct Insn { uint32_t raw; Op op; uint8_t rs, rt, rd, sa; int32_t simm; uint32_t uimm; uint32_t target; }`
- `Insn decode(uint32_t raw, uint32_t pc)` with `target` = absolute branch/jump target
- `bool is_branch(Op)`, `bool is_jump(Op)`, `bool has_delay_slot(Op)`

Tests: bad magic and truncated text are rejected; header fields round-trip;
`decode(0x0C004000, 0x80010000)` is `JAL` to `0x80010000`; `beq` with offset -1
targets `pc`; `lwc2`/`cop2` imm25 decode as GTE ops.

### Task 3: Disc extraction

**Files:** `tools/recomp/disc.{h,cpp}`, `tests/recomp/test_disc.cpp`.

**Produces:**
- `class DiscImage { static std::unique_ptr<DiscImage> open(const std::string& path, std::string& err); bool read_sector(uint32_t lba, uint8_t out[2048], bool* form2); bool read_raw(uint32_t lba, uint8_t out[2352]); bool raw() const; }`
- `struct DiscFile { std::string path; uint32_t lba, size; }`
- `bool list_files(DiscImage&, std::vector<DiscFile>&, std::string& err)`
- `std::string boot_exe_from_system_cnf(const std::string& text)` → e.g. `SCUS_000.00`
- `int extract_disc(const std::string& image, const std::string& out_dir)` (exit code)

Rules: `.cue` → first `FILE` + `TRACK 01` mode; `.bin` → raw if size % 2352 == 0;
`.iso` → 2048. Raw sector data offset: 16 for mode 1, 24 for mode 2.
Mode 2 Form 2 file → write raw 2352-byte sectors and print a note.

Tests: build an in-memory ISO with `SYSTEM.CNF`, a subdirectory, and a root
directory spanning 2 sectors; write as both 2048 and raw Mode 2/2352 (+ `.cue`);
extract each and compare bytes; `boot_exe_from_system_cnf("BOOT = cdrom:\\ABC_123.45;1\r\n")` == `ABC_123.45`.

### Task 4: Runtime library

**Files:** `src/runtime/psx_runtime.h`, `src/runtime/psx_cpu_ops.h`,
`src/runtime/{memory,bios,cop,dispatch,log}.c`, `src/runtime/CMakeLists.txt`,
`tests/runtime/test_runtime.cpp`.

**Produces (C, `extern "C"`-safe):**
- `typedef struct CPUContext { uint32_t r[32], hi, lo, pc; uint32_t cop0[32]; uint32_t gte_data[32], gte_ctrl[32]; } CPUContext;`
- `typedef void (*RecompFunc)(CPUContext*);` and, provided by generated code:
  `RecompFunc recomp_lookup(uint32_t addr);`, `extern const uint32_t recomp_entry_pc;`
- Memory: `void mem_reset(void)`, `mem_read8/16/32(uint32_t)`, `mem_write8/16/32(uint32_t, value)`,
  `uint8_t* mem_ram(void)`, `int mem_load_exe(const uint8_t* data, size_t size, CPUContext* ctx)`
  (copies text, zeroes BSS, sets pc/gp/sp; sp defaults to 0x801FFFF0).
- Ops (static inline): `rt_div`, `rt_divu`, `rt_lwl`, `rt_lwr`, `rt_swl`, `rt_swr`.
- Hooks: `rt_call_indirect(ctx, target)`, `rt_bios_call(ctx, table)`,
  `rt_syscall`, `rt_break`, `rt_mfc0`, `rt_mtc0`, `rt_rfe`, `rt_gte_command`,
  `rt_mfc2`, `rt_mtc2`, `rt_cfc2`, `rt_ctc2`, `rt_invalid(ctx, pc, raw)` (aborts).
- `void rt_log_once(const char* key_fmt, uint32_t value)` used by I/O and BIOS stubs.

Values pinned: div by 0 → LO = (rs<0 ? 1 : 0xFFFFFFFF), HI = rs; divu by 0 →
LO = 0xFFFFFFFF, HI = rs; 0x80000000/-1 → LO = 0x80000000, HI = 0. GPUSTAT
(0x1F801814) reads 0x1C000000. BIOS A0: 0x17 strcmp, 0x19 strcpy, 0x1B strlen,
0x28 bzero, 0x2A memcpy, 0x2B memset, 0x3C putchar, 0x3F printf; B0: 0x3D putchar,
0x3F puts. Others log once and return 0 in `v0`.

Tests: division edge values; lwl/lwr/swl/swr at each alignment; RAM mirrors
(0x00000000, 0x80000000, 0xA0000000, 0x00200000 alias); scratchpad; printf `%d %5x %s %c %%`.

### Task 5: Reference interpreter

**Files:** `tests/ref_interp/interp.{h,c}`.

**Produces:** `int interp_run(CPUContext* ctx, uint32_t exit_pc, uint64_t max_steps)`
— executes from `ctx->pc` until `pc == exit_pc` (returns 0) or step limit (returns -1).
Uses the runtime's memory, ops and hooks; pc 0xA0/0xB0/0xC0 → `rt_bios_call`, then `pc = ra`.
Branch delay slots executed exactly; loads visible immediately.

### Task 6: Config parser and function discovery

**Files:** `tools/recomp/config.{h,cpp}`, `tools/recomp/analysis.{h,cpp}`,
`tests/recomp/test_config.cpp`, `tests/recomp/test_analysis.cpp`, `games/tm1/config.toml`.

**Produces:**
- `struct RecompConfig { std::string exe_path, extracted_dir, output_dir; std::vector<uint32_t> entries, skip; }`
- `bool load_config(const std::string& path, RecompConfig&, std::string& err)` — TOML subset:
  `[section]`, `key = "string" | int | 0xhex | [list]`, `#` comments; paths resolved relative to the file.
- `struct Function { uint32_t start, end; }` (end exclusive)
- `std::vector<Function> discover_functions(const PsxExe&, const std::vector<uint32_t>& extra_entries)`

Algorithm: worklist of entries (pc0 + extras); trace each function following
branches and intra-function `j` (target > start and not a known function start);
`jal` targets and other `j` targets become functions; stop paths at `jr`.
Function end = max traced address + 4, clipped at the next function start.
Then scan gaps: after `jr ra` + delay slot, an `addiu sp, sp, -N` starts a new
function; repeat until no new functions.

Tests: two functions linked by `jal` → 2 functions with exact bounds; loop with
backwards `j` stays one function; prologue after `jr ra` found; config
parses hex lists and relative paths; missing file gives an error.

### Task 7: C emitter and `recompile` command

**Files:** `tools/recomp/emit.{h,cpp}`, `tools/recomp/main.cpp`,
`tools/recomp/CMakeLists.txt`.

**Produces:** `bool emit_c(const PsxExe&, const std::vector<Function>&, const std::string& out_dir, std::string& err)`
writing `recomp.h`, `recomp_funcs.c` (sorted table + `recomp_lookup` binary search +
`recomp_entry_pc`), `recomp_code_NNN.c` (≤ 200 functions each) and `recomp_all.c`
(includes all others; used by tests). Function names `f_%08X`.

Emission rules: label `L_%08X` only where used; branch → `{ int c = cond; <delay>; if (c) goto L; }`;
target outside function → call `f_target` (or `rt_call_indirect`) then `return`;
`jal` → `ra = pc+8; <delay>; f_target(ctx);`; `jr ra` → `<delay>; return;`;
`jr rX` → `{ uint32_t t = rX; <delay>; switch (t) { case <every non-delay-slot address>: goto ...; } rt_call_indirect(ctx, t); return; }`;
writes to `r0` dropped (loads still performed); falling off the function end →
tail call to the next function. A label on a delay slot gets a separate copy
reached through `goto`.

CLI: `nativetm-recomp extract <image> <out>`; `nativetm-recomp recompile <config.toml>`;
`nativetm-recomp recompile --exe <file> --out <dir> [--entry 0xADDR]...`.

### Task 8: End-to-end comparison tests

**Files:** `tests/programs/asm.h`, `tests/programs/programs.cpp`,
`tests/programs/make_test_exes.cpp`, `tests/e2e/compare_main.c`, CMake wiring.

Programs (each ends with `jr ra` to exit pc 0xFFFFFFF0): `alu`, `branches`,
`memory`, `calls` (recursion, tail `j`, `bltzal`), `indirect` (`jalr` to a function
found only by the prologue heuristic, and a `jr` jump table), `bios`
(strlen + memcpy through an A0 stub).
`compare_main <exe>`: run the interpreter, snapshot regs + RAM, reset, run the
recompiled entry, compare; print the first mismatch. Each is a CTest test.

### Task 9: TM1 game target and docs

**Files:** `games/tm1/CMakeLists.txt`, `src/runtime/main_game.c`, `README.md`,
`docs/building.md`.

`nativetm-tm1 <extracted-dir|exe>` loads the exe, runs `recomp_entry_pc`.
Built only when `generated/tm1/recomp_funcs.c` exists (otherwise a CMake message
explains the steps). Docs: build, extract, recompile, rebuild.
