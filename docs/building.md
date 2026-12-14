# Building NativeTM

NativeTM never ships game data. You need your own copy of the game, and every
step that touches it runs on your machine. The `extracted/` and `generated/`
folders are ignored by git, and CI fails if a disc image or game executable is
ever committed.

## Requirements

- CMake 3.16 or newer
- A C11/C++17 compiler: GCC, Clang, or Visual Studio 2019+
- Python 3 (only for the repository checks in the test suite)

## 1. Build the tools

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build
```

This builds `nativetm-recomp` (in `build/tools/recomp/`) and runs the tests. The
tests use small synthetic MIPS programs, so they need no game files.

## Supported games

| Game | Folder name (`<game>`) | Config | Executable |
|------|------------------------|--------|------------|
| Twisted Metal | `tm1` | `games/tm1/config.toml` | `nativetm-tm1` |
| Twisted Metal 2 | `tm2` | `games/tm2/config.toml` | `nativetm-tm2` |
| Twisted Metal III | `tm3` | `games/tm3/config.toml` | `nativetm-tm3` |
| Twisted Metal 4 | `tm4` | `games/tm4/config.toml` | `nativetm-tm4` |
| Twisted Metal: Small Brawl | `smallbrawl` | `games/smallbrawl/config.toml` | `nativetm-smallbrawl` |

The steps below use Twisted Metal (`tm1`). For another game, swap in its folder
name everywhere.

## 2. Extract your disc

Point the extractor at your disc image. It accepts a `.cue` (with its `.bin`), a
raw `.bin`, or a 2048-byte `.iso`:

```bash
build/tools/recomp/nativetm-recomp extract "path/to/Twisted Metal.cue" extracted/tm1
```

It copies every file on the disc into `extracted/tm1` and prints the boot
executable named in `SYSTEM.CNF`. Streamed video and audio files (Mode 2 Form 2)
are written as raw 2352-byte sectors and listed in the output.

## 3. Recompile

```bash
build/tools/recomp/nativetm-recomp recompile games/tm1/config.toml
```

This reads the boot executable, finds its functions, and writes C code to
`generated/tm1`. Settings live in `games/tm1/config.toml`.

## 4. Build the game

Run CMake again so it picks up the generated code, then build:

```bash
cmake -B build
cmake --build build --parallel --target nativetm-tm1
build/games/tm1/nativetm-tm1 extracted/tm1
```

## Current state

The toolchain is complete: extraction, recompilation, and a runtime the
generated code links against. **The game does not run yet.** Graphics (GPU),
sound (SPU), CD streaming, controllers and the GTE (3D maths) are stubs that log
what the game asks for, the first time it asks. Those logs show what to build
next.

When the runtime reports `no recompiled function at XXXXXXXX`, the game called
code the recompiler could not find on its own (usually a function only reached
through a pointer). Add that address to `entries` in the game's
`games/<game>/config.toml` and recompile.

## Adding another game

Each game needs a folder under `games/` with a `config.toml` (copy one and change
the folder names in it) and a one-line `CMakeLists.txt` calling
`nativetm_add_game(<game> "<title>")`, plus an `add_subdirectory` line in the
top-level `CMakeLists.txt`.
