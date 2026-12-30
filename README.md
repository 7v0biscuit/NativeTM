<h1 align="center"><img src="docs/images/nativetm-banner.svg" width="900" alt="NativeTM: Twisted Metal, recompiled"></h1>

<p align="center">
  <strong>The five PlayStation Twisted Metal games on Windows, Linux and macOS</strong><br>
  An independent fan project that recompiles each game from your own disc into a native program.
</p>

<p align="center">
  <a href="https://github.com/7v0biscuit/NativeTM/releases/download/v0.13/NativeTM-v0.13-windows-x64.zip"><img src="https://img.shields.io/badge/Download%20for%20Windows-B3261E?style=for-the-badge&amp;logo=windows11&amp;logoColor=white" alt="Download for Windows"></a>
  <a href="https://github.com/7v0biscuit/NativeTM/releases/download/v0.13/NativeTM-v0.13-linux-x64.zip"><img src="https://img.shields.io/badge/Download%20for%20Linux-B3261E?style=for-the-badge&amp;logo=linux&amp;logoColor=white" alt="Download for Linux"></a>
  <a href="https://github.com/7v0biscuit/NativeTM/releases/download/v0.12/NativeTM-v0.12-macos-arm64.zip"><img src="https://img.shields.io/badge/Download%20for%20macOS-B3261E?style=for-the-badge&amp;logo=apple&amp;logoColor=white" alt="Download for macOS"></a>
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
  <a href="https://github.com/7v0biscuit/NativeTM/releases"><img src="https://img.shields.io/github/v/release/7v0biscuit/NativeTM?include_prereleases&amp;label=prerelease&amp;color=8a1c14" alt="Current prerelease"></a>
  <a href="https://github.com/7v0biscuit/NativeTM/actions/workflows/ci.yml"><img src="https://github.com/7v0biscuit/NativeTM/actions/workflows/ci.yml/badge.svg?branch=main" alt="Test status"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-46566c" alt="MIT license"></a>
</p>

<p align="center"><img src="docs/images/menu-games.webp" width="820" alt="NativeTM's menu: the five games in a list, with a card for Twisted Metal showing when it was last played"></p>

> [!NOTE]
> **Early development prerelease.** [v0.13](docs/releases/v0.13.md) checks every arena in all five games with the game logic at 60 and fixes what ran too fast: arena animations, two-player matches and several timers. An iPhone and Android version is in the works. All five games reach matches, and an automated player has finished the one-player tournament in each of them. People have played them much less, so expect a few surprises.

> [!IMPORTANT]
> **You need your own discs.** Nothing from the games is in this repository or in the downloads, and nothing ever will be.

## Quick start

**Requires Windows 10 or 11 (x64), Linux (x64) or macOS on Apple Silicon, and your own USA disc image of at least one of the games.** NativeTM accepts `.cue`, `.bin` and `.iso` files.

1. Download the zip for your system from the buttons above or the [releases](https://github.com/7v0biscuit/NativeTM/releases), and unzip it anywhere.
2. Run **NativeTM** (`NativeTM.exe` on Windows) and drop your disc image onto the menu, or choose **Add a disc image** under Games.
3. Pick the game and press **Enter** or **Cross**. The first launch builds the game on your PC, which takes a minute or two. After that it starts straight away.

| Download | System |
| --- | --- |
| **NativeTM-v0.13-windows-x64.zip** | Windows 10 and 11, 64-bit |
| **NativeTM-v0.13-linux-x64.zip** | Linux, 64-bit |
| **NativeTM-v0.12-macos-arm64.zip** | macOS on Apple Silicon (v0.13 for macOS is still being built) |

The menu works with a keyboard, a mouse or a controller, and NativeTM keeps itself up to date. The downloads are unsigned: if Windows or macOS won't open NativeTM, [the help page](docs/help.md#windows-or-macos-wont-open-it) has the fix.

## Inside NativeTM

### The games

| Game | Disc (USA) | State |
| --- | --- | --- |
| **Twisted Metal** (1995) | SCUS-94304 | Playable |
| **Twisted Metal 2** (1996) | SCUS-94306 | Playable |
| **Twisted Metal III** (1998) | SCUS-94249 | Playable |
| **Twisted Metal 4** (1999) | SCUS-94560 | Playable |
| **Twisted Metal: Small Brawl** (2001) | SCUS-94642 | Playable |

NativeTM recognises which game is on each disc and remembers it. [Before you play](docs/help.md#before-you-play) · [While you play](docs/help.md#while-you-play)

### Graphics and performance

Play at up to 8 times the original resolution in true 16:9, which shows more on both sides instead of stretching the picture. The wobble PlayStation models are known for is gone, and textures are drawn in perspective, so they no longer bend and swim as you drive. Direct3D 12 and Vulkan do the drawing, with a software renderer for PCs that have neither.

Every picture you see is one the game really drew, at its original speed. Your controller is read at the last moment to keep the delay low, and **Game logic** at 60 makes each game update on every refresh.

### Mods and imported vehicles

Take Crimson Fury into Small Brawl, or Goggle Eyes back to 1995. Vehicles from any of the five games can drive in the other four, with their look, their numbers, the closest special the new game has and their engine sounds. Turn on **Any rival** and the computer picks from every vehicle you have the disc for. Bosses only trade places with other bosses.

The **Mods** page shows every vehicle in 3D, straight from your disc, with its stats beside it. Change them there and see the result in your next match. You can also swap textures, sounds, music and movies for your own files, export models to Blender, or replace the game's functions with your own C code. [Modding guide](docs/modding.md)

### How it works

```mermaid
flowchart LR
    A["Your disc"] --> B["Recompiler<br>reads the game's<br>machine code"]
    B --> C["C code"]
    C --> D["C compiler<br>on your PC"]
    D --> E["A program<br>for your PC"]
```

The recompiler finds the functions in the game's PlayStation program and writes each one out as C. A runtime written for this project takes the place of the console around it: graphics, 3D maths, sound, movies, the CD drive, controllers and memory cards. The downloads include a C compiler ([Zig](https://ziglang.org), MIT-licensed), so everything made from your disc stays on your PC. All five games share the runtime, so a fix for one usually helps the rest.

More than 150 automated tests run on Windows and Linux after every change, and on macOS when GitHub has a Mac free. They use small programs written for testing, never the games.

## Experimental features

- **Game logic at 60.** In Settings, under Response, set **Game logic** to *60 a second* and each game works out what happens on every screen refresh instead of every second or third one, so cars and controls respond sooner. Cars, weapons and timers keep the original speed. It is still being tuned in every game: in Small Brawl computer cars drive a little further and fight a little less than at the original pace. In Twisted Metal 4, computer cars drive exactly as on the console because they move only on its own updates, 30 times a second. Online matches always use the original pace.
- **Ranked online.** Every ranked match is a random game on a random level, and you only choose the car. Lobbies hold 4 to 8 players of about your level and play out as a one-on-one bracket, with everyone on the full screen. Winning moves you from Bronze towards Champion, and playing earns XP, titles and colours over three-month seasons. Ranked works between copies on one machine but hasn't been played by real people over the internet yet. [Playing online](docs/help.md#playing-online)
- **Friends and messages.** Make an account in the menu with a name and a password, with no e-mail to confirm and no port to open. Look people up by name, message them, and invite them to a friendly match with no rating at stake. Your profile picture can be any PNG, JPG or moving GIF up to 16 MB.
- **Imported vehicles online.** Each player can bring one imported vehicle, if both have the disc it comes from. Its numbers are worked out from the original games, and every other mod is off online.
- **Direct3D 12** has only been tested on Microsoft's software device so far.

## Known issues and workarounds

- **A game feels wrong at Game logic 60.** Set **Game logic** back to *Original pace*. Every arena has been checked at 60, but a few values in some of them still change at a different rate, and pickups have only been checked in Twisted Metal 2.
- **A thin dark line can flicker on the road** in Twisted Metal III.
- **In the online view,** Small Brawl's HUD keeps its size but is spaced out, so the radar shows in two pieces.
- **macOS won't open NativeTM or its compiler.** The download isn't signed: run `xattr -dr com.apple.quarantine` on the unzipped folder once. Vulkan needs MoltenVK installed; without it NativeTM uses its software renderer.
- **Windows SmartScreen warns about an unrecognised app.** Choose *More info*, then *Run anyway*.
- **Twisted Metal III rebuilds on its first launch** as it finds code the game unpacks while running. This is expected.

[Full known-issues guide](docs/known-issues.md) · [Help page](docs/help.md)

## Roadmap

| Project | Direction |
| --- | --- |
| **Twisted Metal** | **Playable.** Menus, matches, sound and saves, with the one-player tournament finished by an automated player. Game logic at 60 is the furthest along of the five. Every arena checked at 60, and two-player matches keep both cars at the original pace. Next: longer play by people. |
| **Twisted Metal 2** | **Playable in testing.** The one-player tournament finishes. Game logic at 60 matches the original in straight driving, steering, computer car speeds, the gun's rate of fire, how fast missiles fly, turbo, particle effects and the arena's moving objects. Computer cars reach their original top speed and hit you as often as at the original pace, and two-player matches are corrected for both players. Next: Holland's windmills at 60, and pickups. |
| **Twisted Metal III** | **Playable in testing.** The one-player tournament finishes. Game logic at 60 is in: driving, computer cars, turbo, the timed top-up, special weapon countdowns, button codes and arena animations match the original pace. Next: the last few values in four arenas, and pickups. |
| **Twisted Metal 4** | **Playable in testing.** The one-player tournament finishes. Game logic at 60 is in: your car steers as on the console, computer cars move on the console's own updates, and every arena has been checked. Next: turbo and a few unexplained counters. |
| **Twisted Metal: Small Brawl** | **Playable in testing.** The one-player tournament finishes. Game logic at 60 is in, with handling, the gun, hazards, computer car steering, the time you have to enter button codes, the random arena event, computer car attacks and every arena's animations at the original pace. Next: the last differences in computer cars at 60, two arenas still to check, and the online HUD. |
| **Online** | **In testing.** Ranked lobbies, friendly matches, friends and messages work between copies on one machine, on a server that runs around the clock. Next: real matches over the internet, private lobbies shared with a code, and watching matches. |
| **iPhone and Android** | **Designed.** One app that plays your own disc image through an interpreter built on the same runtime, with every feature, plus an optional native build made on your PC. First step: the interpreter on PC, matched picture for picture against the native build. [Design](docs/design/2026-12-29-mobile-design.md) |
| **Mods** | **Working.** Stats, file and code mods, and imported vehicles in all five games. Next: vehicles you make yourself, full tournaments with imports, anti-aliasing, texture filtering and texture replacement. |

The [detailed roadmap](docs/design/roadmap.md) has the rest. Got an idea? [Suggest it](https://github.com/7v0biscuit/NativeTM/issues/new/choose).

## Support

- Read the [release notes](docs/releases/v0.13.md) for what changed in each build, and the [known issues](docs/known-issues.md) for workarounds.
- When you [report a problem](https://github.com/7v0biscuit/NativeTM/issues/new/choose), include your system, the game, what you were doing, and `nativetm.log` from your user data folder: `%APPDATA%\NativeTM` on Windows, `~/.local/share/NativeTM` on Linux, or `~/Library/Application Support/NativeTM` on macOS. [Where your files are](docs/help.md#where-your-files-are)
- Find [build instructions](docs/building.md), [development status](docs/status.md), the [modding guide](docs/modding.md), the [online server guide](docs/online-server.md), [contribution guidelines](CONTRIBUTING.md) and the rest of the [docs](docs/README.md).

## License

NativeTM's code is under the [MIT License](LICENSE). The license doesn't cover the games, which belong to their owners. Third-party credits are in [NOTICE](NOTICE).

*Twisted Metal* is a trademark of Sony Interactive Entertainment. NativeTM is a fan project, not affiliated with or endorsed by Sony.
