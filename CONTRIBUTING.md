# Contributing to NativeTM

Thanks for helping. Bug reports, testing on your own discs and pull requests are all welcome. Check the [development status](docs/status.md) and [known issues](docs/known-issues.md) before starting on something.

## The one hard rule: no game data

NativeTM never contains anything from the games. Do not commit, attach or link:

- disc images (`.bin`, `.cue`, `.iso`, `.chd`, ...) or files extracted from them
- the games' executables, or code recompiled or captured from them (`generated/`, `extracted/`, `captures/`)
- memory card files from a real console

`tools/check_no_game_data.py` runs on every push and fails the build if any of these slip in. Game-specific settings in `games/*/config.toml` may hold addresses and short replacement instructions you wrote yourself, never the game's own code.

## Building and testing

See [docs/building.md](docs/building.md). In short:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build
```

New behaviour comes with a test that fails without it. Tests use small synthetic programs and disc images built by the test suite, so they never need a real game.

## Pull requests

- Keep each pull request to one change, with a clear description and the games it affects.
- Make sure `ctest` passes and CI is green on Windows, macOS and Linux.
- Match the style of the surrounding code: C for the runtime, C++17 for the tools, `clang-format`-style formatting with 4-space indents.

## Reporting bugs

Use the bug report form in [Issues](https://github.com/7v0biscuit/NativeTM/issues/new/choose). Include your NativeTM version, system, game and disc serial, renderer and the console log.

By contributing you agree that your contribution is licensed under the [MIT License](LICENSE).
