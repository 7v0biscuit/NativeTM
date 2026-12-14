# NativeTM

A native recompilation project for the PlayStation *Twisted Metal* series. The goal is to translate the original PlayStation (PS1) game code into native PC executables, without running an emulator.

## Target games

| Game | Platform | Status |
|------|----------|--------|
| Twisted Metal | PS1 | Toolchain ready (extract + recompile); runtime in progress |
| Twisted Metal 2 | PS1 | Toolchain ready (extract + recompile); runtime in progress |
| Twisted Metal III | PS1 | Toolchain ready (extract + recompile); runtime in progress |
| Twisted Metal 4 | PS1 | Toolchain ready (extract + recompile); runtime in progress |
| Twisted Metal: Small Brawl | PS1 | Toolchain ready (extract + recompile); runtime in progress |

## Repository layout

```
docs/          Build guide and design documents
games/         Per-game recompiler configs and build targets
src/runtime/   Shared runtime the recompiled code links against
tools/recomp/  nativetm-recomp: disc extraction and MIPS-to-C recompiler
tests/         Unit tests and end-to-end recompiler tests (no game data needed)
```

## Quick start

```bash
cmake -B build && cmake --build build --parallel && ctest --test-dir build
build/tools/recomp/nativetm-recomp extract "your disc.cue" extracted/tm1
build/tools/recomp/nativetm-recomp recompile games/tm1/config.toml
cmake -B build && cmake --build build --target nativetm-tm1
```

For the other games, use `tm2`, `tm3`, `tm4` or `smallbrawl` in place of `tm1` (folders, config and executable name).

See [docs/building.md](docs/building.md) for details.

## Legal

This project contains **no** copyrighted game code, data, or assets. To use it you need your own legally obtained copy of each game. Do not commit disc images, executables, or extracted assets to this repository.

*Twisted Metal* is a trademark of Sony Interactive Entertainment. This project is not affiliated with or endorsed by Sony.

## License

The NativeTM source code is released under the [MIT License](LICENSE). This license covers only the code in this repository. It does not cover the original games or any of their code, data or assets, which remain the property of their respective owners.
