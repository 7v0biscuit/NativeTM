<h1 align="center"><img src="docs/assets/nativetm-banner.svg" width="900" alt="NativeTM"></h1>

<p align="center">
  <strong>The PlayStation Twisted Metal series, recompiled to run natively on PC</strong><br>
  An independent fan project. No emulator: the original game code is translated to C and built for Windows, Linux and macOS.
</p>

<p align="center">
  <a href="https://github.com/7v0biscuit/NativeTM/releases"><img src="https://img.shields.io/badge/Download%20NativeTM-D8432B?style=for-the-badge&amp;logo=github&amp;logoColor=white" alt="Download NativeTM"></a>
</p>

<p align="center">
  <a href="#quick-start">Quick start</a> ·
  <a href="#inside-nativetm">Features</a> ·
  <a href="#experimental-features">Experimental</a> ·
  <a href="#known-issues-and-workarounds">Known issues</a> ·
  <a href="#roadmap">Roadmap</a> ·
  <a href="#support">Support</a>
</p>

<p align="center">
  <a href="https://github.com/7v0biscuit/NativeTM/releases"><img src="https://img.shields.io/github/v/release/7v0biscuit/NativeTM?include_prereleases&amp;label=prerelease&amp;color=b5391f" alt="Current prerelease"></a>
  <a href="https://github.com/7v0biscuit/NativeTM/actions/workflows/ci.yml"><img src="https://github.com/7v0biscuit/NativeTM/actions/workflows/ci.yml/badge.svg?branch=main" alt="Build and test status"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-46566c" alt="MIT license"></a>
</p>

> [!NOTE]
> **Early development prerelease.** [Pre-release v0.1.4](https://github.com/7v0biscuit/NativeTM/releases/tag/v0.1.4) is one-click: download, run NativeTM and pick your own disc image from its menu. It builds a playable **Twisted Metal** that boots through the menus into full matches with sound, controllers, memory cards, upscaled Direct3D 12 or Vulkan graphics and true 16:9 widescreen, with the game logic running at a steady 60 updates a second (the original runs at 20). **Twisted Metal 2** plays its intro movie and reaches matches too, and **Twisted Metal III** boots to its title screen and attract mode. It has a menu for your games, settings, controls and saves, and a Twisted Metal III controller fix that is still untested in the game; v0.1.4 stops the mouse from scrolling that menu unless you use the scroll wheel. Twisted Metal 4 and Small Brawl are next. [Release notes](docs/releases/v0.1.4.md)

## Quick start

**Requires Windows 10 or 11 (64-bit), Linux (x64) or an Apple Silicon Mac, and your own copy of the game.** NativeTM never includes game data: everything that touches the game is built on your machine, from your disc image.

1. Download the zip for your system from the [latest release](https://github.com/7v0biscuit/NativeTM/releases) and unzip it anywhere.
2. Run **NativeTM** (`NativeTM.exe` on Windows). Its menu opens: choose **Add a disc image** under Games and pick your disc image (`.cue`, `.bin` or `.iso`).
3. Pick the game and press Enter or Cross. The first launch of each game recompiles it and compiles it on your PC, which takes a minute or two. After that it starts straight away.

NativeTM recognises the game from the disc and remembers each game's disc. The menu also holds the graphics and game settings, the controls and the memory card folder; it works with a keyboard, a mouse or a controller. Your saves and the built game are kept in your user data folder (`%APPDATA%\NativeTM` on Windows, `~/.local/share/NativeTM` on Linux, `~/Library/Application Support/NativeTM` on macOS).

Given a disc image, NativeTM skips the menu and starts the game. Options go before the disc image, for example `NativeTM --scale 4 --widescreen on "your disc.cue"`. The [full guide](docs/building.md) lists every option and how to build NativeTM from source.

| Download | What it contains |
| --- | --- |
| **NativeTM-v0.1.5-windows-x64.zip** | The NativeTM player for Windows, the C compiler it builds games with (Zig), and the recompiler. |
| **NativeTM-v0.1.5-linux-x64.zip** | The same for Linux. |
| **NativeTM-v0.1.5-macos-arm64.zip** | The same for Apple Silicon Macs. |

The downloads contain the tools only, never a game. The playable game is always built on your machine from your own disc.

## Inside NativeTM

### Native recompilation

`nativetm-recomp` reads the game's PlayStation executable from your disc, finds every function and translates the MIPS machine code to C, which your compiler builds into a native program. Per-game configs add entry points, skip functions or patch individual instructions, which is how Twisted Metal's 20 fps cap is lifted to 60. [How games are configured](docs/building.md#adding-another-game)

### Graphics

Choose **Direct3D 12** (Windows), **Vulkan** (Windows and Linux) or the **software** renderer. The hardware renderers draw at 1× to 8× the original resolution (4× by default), keep full 8-bit colour instead of the console's 5 bits, and draw 3D at the unrounded positions the console threw away, which stops polygons wobbling as they move. The software renderer draws pixel-exact at the console's resolution. [Graphics options](docs/building.md#options)

**Widescreen** shows the 3D view at a true 16:9 with more of the arena on both sides, not a stretched picture. The HUD and menus keep their proportions in the middle of the screen.

### Gameplay and timing

The game logic runs at **60 updates a second** in Twisted Metal, up from the original's 20, with game speed unchanged. `--cpu-speed` (default 4×) runs the game's code faster than the console's CPU so busy scenes keep up, while the game's waits keep their original timing.

### Sound, controllers and saves

- **Sound:** the console's sound chip, CD audio and streamed music and voices play through your default audio device. `--dump-audio` also saves them to a WAV file.
- **Movies:** the full-motion videos decode natively.
- **Controllers:** any gamepad SDL recognises, for two players, plus the keyboard. Buttons are matched by position. [Controls](docs/building.md#controls)
- **Memory cards:** two card slots saved as files next to the game, created and formatted on first use. Games can reach them through the card port directly, as Twisted Metal does, or through the console's own memory card system calls and save files, as most later games do.

### Testing and tools

Over 70 automated tests check the recompiler, the hardware emulation and every renderer against each other, using small test programs written for this project, so no game data is ever needed. Headless mode, frame dumps and scripted controller input (`--input`) make unattended test runs of the real game possible.

## Experimental features

- **Direct3D 12.** Built and tested on Windows with Microsoft's software device in CI, but not yet tried with a real game on a real graphics card. Vulkan is the tested hardware renderer. [Renderer options](docs/building.md#options)
- **Twisted Metal 2.** Plays its intro movie and goes through the menus and car selection into a match, with driving, the radar and the HUD, from your own disc. Tested with scripted input so far. [Supported games](docs/building.md#supported-games)
- **Twisted Metal III** boots through its logos to the title screen and attract mode. It unpacks part of its code while it runs; NativeTM captures that code on your machine and recompiles it automatically.
- **Twisted Metal 4 and Small Brawl.** Their discs extract and recompile. Getting each one through its first boot comes next.

## Known issues and workarounds

- **macOS draws with the software renderer only.** There is no Metal renderer yet, so the picture stays at the console's resolution.
- **The game logic runs at 60 updates a second, not 240.** The original games count time in whole 1/60ths of a second. Raising that to 240 is planned for every game once they all run. [Roadmap](#roadmap)
- **Twisted Metal accelerates with Up on the D-pad, not Cross.** That's the original game's default control layout; Cross confirms in menus.
- **A game stops with `no recompiled function at XXXXXXXX`.** The game called code the recompiler couldn't find on its own. Add the address to `entries` in its `config.toml` and recompile. [Details](docs/building.md#current-state)

## Roadmap

| Project | Direction |
| --- | --- |
| **Twisted Metal** | **Playable in testing.** Boots from your own disc through the menus into matches, with driving, combat, the HUD, sound, controllers and memory cards, at 60 updates a second, upscaled and in 16:9. Next: testing with real controllers and graphics cards on Windows. |
| **Twisted Metal 2** | **Playable in early testing.** Boots from your own disc, plays its intro movie, and goes through the menus and car selection into a Tournament match with driving, the radar and the HUD. Next: longer play-testing, sound and the game's frame rate. |
| **Twisted Metal III** | **In development.** Boots to the title screen and attract mode; code it unpacks at run time is captured and recompiled automatically. Menus and matches come next. |
| **Twisted Metal 4** | **Planned.** The toolchain is ready for it; work starts after Twisted Metal III. |
| **Twisted Metal: Small Brawl** | **Planned.** The toolchain is ready for it; work starts after Twisted Metal 4. |
| **240 updates a second** | **Planned, for every game.** Game logic, not just drawing, running at 240 updates a second: movement, physics, weapons, AI, timers and animation all stepped 4× finer, checked against the original at 60 so each game plays at the same speed. |
| **Mod support** | **Planned, for every game.** Replacement textures, sounds, music and movies dropped into a mods folder; gameplay data changes to vehicles, weapons and levels; and code mods that patch the game itself. |
| **Online play** | **Planned, for every game.** Direct connect between friends first (host, or join by address or invite code), then public matchmaking on top. |
| **Graphics enhancements** | **Planned.** Anti-aliasing, texture filtering and texture replacement on Direct3D 12 and Vulkan. |

## Support

- Read the [release notes](https://github.com/7v0biscuit/NativeTM/releases) for changes between builds.
- When you [report an issue](https://github.com/7v0biscuit/NativeTM/issues/new), include your operating system, the game, the renderer and what you did. The game prints what it was missing or doing when it stopped; paste that output too.
- Find the [build guide](docs/building.md), the [design documents](docs/design) and the [roadmap notes](docs/design/roadmap.md).

## License

NativeTM's source code is licensed under the [MIT License](LICENSE). It covers only the code in this repository, not the original games or any of their code, data or assets, which belong to their respective owners. This repository contains no game code, data or assets, and never will: you need your own legally obtained copy of each game.

*Twisted Metal* is a trademark of Sony Interactive Entertainment. NativeTM is an independent fan project, not affiliated with or endorsed by Sony.
