# NativeTM

A native recompilation project for the PlayStation *Twisted Metal* series. The goal is to translate the original PlayStation (PS1) game code into native PC executables, without running an emulator.

## Target games

| Game | Platform | Status |
|------|----------|--------|
| Twisted Metal | PS1 | Not started |
| Twisted Metal 2 | PS1 | Not started |
| Twisted Metal III | PS1 | Not started |
| Twisted Metal 4 | PS1 | Not started |
| Twisted Metal: Small Brawl | PS1 | Not started |

## Repository layout

```
docs/     Research notes, file-format docs, memory maps
games/    Per-game recompilation configs and game-specific code
src/      Shared runtime (graphics, audio, input, hardware shims)
tools/    Disc extraction and analysis helpers
```

## Legal

This project contains **no** copyrighted game code, data, or assets. To use it you need your own legally obtained copy of each game. Do not commit disc images, executables, or extracted assets to this repository.

*Twisted Metal* is a trademark of Sony Interactive Entertainment. This project is not affiliated with or endorsed by Sony.

## License

The NativeTM source code is released under the [MIT License](LICENSE). This license covers only the code in this repository. It does not cover the original games or any of their code, data or assets, which remain the property of their respective owners.
