# Twisted Metal 1 recompiler toolchain: design

## Intent

NativeTM aims to produce native PC builds of the PlayStation *Twisted Metal*
games, built from the player's own disc. This first step sets up the toolchain
for *Twisted Metal* (1): the tools that turn the game's MIPS executable into C
code that compiles into a native program.

**Done means:** a user points the extract tool at their own disc image, runs the
recompiler on the extracted executable, and gets C sources that compile and link
against the NativeTM runtime. The game does not need to boot yet.

## Goals

- Extract the main executable and data files from a user-supplied BIN/CUE image.
- Recompile a PS-X EXE (MIPS R3000A) into C, one C function per discovered
  guest function.
- Provide a runtime library that the generated code links against: guest memory,
  CPU state, BIOS calls, and logging stubs for hardware.
- Prove correctness without the game, using hand-built test programs checked
  against a reference interpreter.
- Build on Windows, Linux and macOS.

## Non-goals (for this step)

- Booting or playing the game.
- A GPU renderer, SPU audio, CD streaming, or controller input beyond stubs.
- Support for TM2, TM3, TM4 or Small Brawl (the design should not prevent it).

## Anti-goals

- Any copyrighted game data in the repository: disc images, executables,
  extracted files, or code copied from the game. A CI check enforces this.

## Constraints

- No game disc is available while developing this step, so all automated tests
  use synthetic programs. The first real run on TM1 happens on the user's machine.
- Guest is a MIPS R3000A: branch delay slots, load delay slots, COP0 and the
  GTE (COP2) coprocessor, 2 MB RAM, 1 KB scratchpad, memory-mapped I/O.

## Approaches

1. **Static recompiler written for this project (chosen).** A C++ tool that
   decodes the executable, discovers functions, and emits C. Full control over
   output, fits the multi-game goal, and needs no external project.
2. **Build on an existing PS1 recompiler.** Less code to write, but the available
   projects are experimental, and their output format and runtime would constrain
   all five games.
3. **Embed an emulator CPU core.** Fastest to "run" something, but it is
   emulation, not native recompilation, so it works against the project's purpose.

The user approved approach 1.

## Design

### Repository layout

```
tools/recomp/      Recompiler (C++17): ISO/CUE extraction, EXE parser,
                   decoder, function discovery, C emitter
src/runtime/       Runtime library (C): memory, CPU context, BIOS, HW stubs
games/tm1/         config.toml and game-specific runtime glue
tests/             Synthetic MIPS programs, reference interpreter, test runner
.github/workflows/ CI: build + tests on Linux/Windows/macOS, disc-file check
docs/design/       Design documents
```

### Command line

```
nativetm-recomp extract <disc.cue> <out-dir>    # pulls files out of the disc
nativetm-recomp recompile <config.toml>         # writes generated C sources
```

`extract` reads BIN/CUE (Mode 2/2352 and Mode 1/2048) and ISO 9660, copies every
file to `<out-dir>`, and prints the boot executable named in `SYSTEM.CNF`.

### Per-game config (`games/tm1/config.toml`)

Path to the extracted executable, output directory, optional expected SHA-1 of
the executable (warn on mismatch), and manual hints: extra function entry points,
functions to skip or replace with runtime code, and jump-table locations.

### Recompiler

- Parse the PS-X EXE header (entry PC, initial GP/SP, load address, text size).
- Decode every R3000A instruction (base ISA, COP0, COP2/GTE, LWC2/SWC2).
- Discover functions: start from the entry point and config hints, follow `jal`
  targets, and split at function boundaries.
- Emit C: one function per guest function taking a `CPUContext*`. Branch delay
  slots are emitted in order. Load delay slots use the common
  "result visible after the next instruction" approximation. Indirect jumps
  (`jr` other than `$ra`, `jalr`) go through a runtime dispatch table built from
  every discovered function. Memory access calls runtime read/write helpers.
  COP0, GTE, `syscall` and `break` call into the runtime.
- Write a function table (`recomp_funcs.c`) mapping guest addresses to C functions.

### Runtime

- Guest memory: 2 MB RAM (mirrored), 1 KB scratchpad, BIOS area, and an I/O
  dispatcher that logs unhandled hardware register access once per address.
- CPU context: 32 GPRs, HI/LO, PC, COP0 registers, GTE data/control registers.
- BIOS: high-level implementations of the A0/B0/C0 calls the game uses most
  (memory, string, printf). Unimplemented calls log their number.
- GTE: register file plus stubs that log each opcode. Real GTE math comes later.
- Entry point: `main` loads the executable's data into guest RAM, sets up
  registers from the EXE header, and calls the recompiled entry function.

### Testing

- A reference MIPS interpreter in `tests/` runs the same program as the
  recompiled code. Both must end with identical registers and memory.
- Test programs are built in C++ from instruction encodings (no MIPS toolchain
  needed) and cover ALU ops, branches and delay slots, loads/stores, jumps,
  calls, and indirect jumps.
- An extract test builds a tiny ISO 9660 image in memory and extracts it.

### Builder's calls

Left to the builder: the TOML parser (a small vendored header-only library is
fine), exact C code style of the output, and which BIOS calls to implement first.
