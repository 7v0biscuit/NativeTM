<p align="center"><img src="docs/images/nativetm-banner.svg" width="900" alt="NativeTM: Twisted Metal, recompiled"></p>

**NativeTM turns the PlayStation Twisted Metal games into native Windows, Linux and macOS programs.** There is no emulator in between: the game's own code is read from your disc, translated to C and compiled on your PC, so it runs like any other program, with sharper graphics, true widescreen and smooth motion at your screen's refresh rate.

**[Download Pre-release v0.5](https://github.com/7v0biscuit/NativeTM/releases/tag/v0.5)** &nbsp;·&nbsp; [What's new in v0.5](docs/releases/v0.5.md) &nbsp;·&nbsp; [Road ahead](#road-ahead) &nbsp;·&nbsp; [Build it yourself](docs/building.md) &nbsp;·&nbsp; [Report a problem](https://github.com/7v0biscuit/NativeTM/issues/new)

[![Current prerelease](https://img.shields.io/github/v/release/7v0biscuit/NativeTM?include_prereleases&label=prerelease&color=d8432b)](https://github.com/7v0biscuit/NativeTM/releases)
[![Build and test status](https://github.com/7v0biscuit/NativeTM/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/7v0biscuit/NativeTM/actions/workflows/ci.yml)
[![MIT license](https://img.shields.io/badge/license-MIT-46566c)](LICENSE)
![Windows, Linux and macOS](https://img.shields.io/badge/runs%20on-Windows%20%C2%B7%20Linux%20%C2%B7%20macOS-2b1a1a)

> [!IMPORTANT]
> **Bring your own disc.** NativeTM contains no game code, data or assets, and never will. Everything made from the game is built on your machine, from a disc image you own.

## The lineup

Five games, one shared runtime. Every improvement to the runtime reaches all five.

| | Game | Disc (USA) | Where it stands |
| :---: | --- | --- | --- |
| **1** | Twisted Metal (1995) | SCUS-94304 | **Playable.** Menus, full matches, sound, controllers and memory cards, at the original game speed, upscaled and in 16:9. |
| **2** | Twisted Metal 2 (1996) | SCUS-94306 | **Reaches matches.** Intro movie, menus, car selection, Tournament and two-player Challenge matches with driving, the radar and the HUD. Ranked online play (own view, result reader). Early testing. |
| **III** | Twisted Metal III (1998) | SCUS-94249 | **Reaches matches.** Boots through its menus and car select into Tournament and two-player Deathmatch matches; can be ranked (two-player Deathmatch). Runs its code at 8× by default (see its config). |
| **4** | Twisted Metal 4 (1999) | SCUS-94560 | **Reaches matches.** Boots through its menus into Tournament and two-player Deathmatch matches; can be ranked (two-player Deathmatch). Early testing. |
| **SB** | Twisted Metal: Small Brawl (2001) | SCUS-94642 | **Reaches matches.** Boots past its memory card check through the menus and car select into one-player and two-player Head to Head matches, with driving, enemies, the radar and the HUD; can be ranked (Head to Head). Early testing. |

## New in v0.5

- **Matchmaking by skill:** ranked lobbies are made of players with ratings close to yours, and the search widens while you wait.
- **More to play for:** ranks with divisions, XP for milestones, and titles and colours that only a rank gives.
- **Friends:** find players by name, see their profiles, write to them and invite them to a friendly match.
- **Your own profile picture,** a PNG, JPG or moving GIF, for everyone to see.
- **A redesigned menu** with new icons, layouts and animations, and small pictures of the real vehicles from your disc on the Mods page.
- **Vehicles drawn properly** in the preview, and a road that turns with them.

## Get in

**You need** Windows 10 or 11 (64-bit), Linux (x64) or an Apple Silicon Mac, and your own disc image (`.cue`, `.bin` or `.iso`).

1. Download the zip for your system from [Pre-release v0.5](https://github.com/7v0biscuit/NativeTM/releases/tag/v0.5) and unzip it anywhere.
2. Run **NativeTM** (`NativeTM.exe` on Windows), then choose **Add a disc image** under Games, or drag the disc image onto the menu.
3. Pick the game and press **Enter** or **Cross**. The first launch builds that game on your PC, which takes a minute or two. After that it starts straight away.

| Download | For |
| --- | --- |
| `NativeTM-v0.5-windows-x64.zip` | Windows 10 and 11, 64-bit |
| `NativeTM-v0.5-linux-x64.zip` | Linux, x64 |
| `NativeTM-v0.5-macos-arm64.zip` | Macs with Apple Silicon |

Each zip holds the menu and player, the recompiler and the C compiler that builds your games ([Zig](https://ziglang.org) 0.13.0). Your saves, settings and built games live in your user data folder: `%APPDATA%\NativeTM` on Windows, `~/.local/share/NativeTM` on Linux, `~/Library/Application Support/NativeTM` on macOS.

NativeTM keeps itself up to date. Each time the menu opens it checks for a newer release; **Update** under System downloads it, checks it against GitHub's checksum, installs it over your copy and restarts. Your games, saves and settings stay as they are. Under System, **Updates** can install new releases automatically instead, or stop checking.

Prefer the command line? Give NativeTM a disc image and it skips the menu: `NativeTM --scale 4 --widescreen on "your disc.cue"`. Options go before the disc image; [every option is listed here](docs/building.md#options).

## The menu

NativeTM opens on its own menu, made for a keyboard, a mouse or a controller.

<table>
  <tr>
    <td width="50%"><img src="docs/images/menu-games.webp" alt="The games list, with a card showing Twisted Metal's disc, play time and saves"><br><sub><b>Games:</b> all five, with your play time and saves.</sub></td>
    <td width="50%"><img src="docs/images/menu-options.webp" alt="A game's options: play, choose another disc image, show its disc in the folder, memory cards, remove"><br><sub><b>Options</b> for each game: Tab, Triangle or right-click.</sub></td>
  </tr>
  <tr>
    <td width="50%"><img src="docs/images/menu-settings.webp" alt="The Picture settings, with the choices for Widescreen on a card"><br><sub><b>Settings</b> in four tabs, each explained beside the list.</sub></td>
    <td width="50%"><img src="docs/images/menu-online.webp" alt="A ranked bracket of eight players with made-up names, with the XP and rating the last match earned"><br><sub><b>Online:</b> ranked lobbies, your profile and leaderboards.</sub></td>
  </tr>
  <tr>
    <td width="50%"><img src="docs/images/menu-ranked.webp" alt="The ranked page: a made-up player's rank with the points to the next one, today's goals and the games that can be drawn"><br><sub><b>Ranked:</b> your rank, today's goals and the games you can draw.</sub></td>
    <td width="50%"><img src="docs/images/menu-friends.webp" alt="The friends list with made-up players, and one friend's profile"><br><sub><b>Friends:</b> profiles, messages and invitations.</sub></td>
  </tr>
</table>

- **Mods** has a tab per game, with every vehicle, its numbers and your mods.
- **Surprise me** picks one of your ready games for you.
- **Controls** pages light up each key and button as you press it, so you can test them.
- **Saves** shows each game's two memory cards.
- **Drop a disc image** straight onto the menu to add it.

## The PlayStation, then and now

| | On the PlayStation | In NativeTM |
| --- | --- | --- |
| **Resolution** | The console's own | 1× to 8× on Direct3D 12 or Vulkan (4× by default), or pixel-exact in software |
| **Colour** | 5 bits per channel | Full 8-bit colour |
| **3D models** | Polygons wobble, because positions are rounded | Drawn at their exact positions, so they hold still |
| **Screen shape** | 4:3 | True 16:9 with more of the arena on both sides; the HUD keeps its proportions |
| **Motion** | The game's own 20 to 60 pictures a second | In-between frames up to 240 Hz, at the original game speed |
| **Busy scenes** | Limited by the console's CPU | `--cpu-speed` (4× by default) lets them keep up, while the game's own waits keep their timing |
| **Controllers** | Two pads | Any gamepad SDL recognises, for two players, plus the keyboard |
| **Memory cards** | Two card slots | Two card files per game, made on first use |
| **Movies and sound** | The console's decoders and sound chip | Decoded natively and played through your default audio device |

## How it works

```mermaid
flowchart LR
    A["Your disc image"] --> B["nativetm-recomp<br>reads the game's<br>MIPS code"]
    B --> C["C source"]
    C --> D["Zig C compiler<br>on your PC"]
    D --> E["A native game,<br>with the NativeTM runtime"]
```

`nativetm-recomp` finds every function in the game's PlayStation executable and translates its MIPS machine code to C. The NativeTM runtime stands in for the console's hardware: the graphics chip, the 3D maths chip, the CD drive, sound, movies, controllers and memory cards. Each game has a small config that adds entry points, skips functions or patches single instructions. Twisted Metal III and 4 unpack some of their code while they run, so NativeTM captures that code on your machine and recompiles it automatically. [How a game is configured](docs/building.md#adding-another-game)

More than 140 automated tests check the recompiler, the hardware and every renderer against each other on Windows, Linux and macOS, using small test programs written for this project, so no game data is ever needed. Headless mode, frame dumps and scripted controller input (`--input`) let the real games be tested unattended.

## Road ahead

1. **Every game running:** all five reach matches; next is longer play-testing of each.
2. **Smooth, low-latency play at high frame rates** for every game, without changing game speed: each game keeps its original pace while the picture is shown at your screen's refresh rate, with input read as late as possible. *In: frame smoothing (predicted in-between frames, up to 240 Hz) and low-latency input (controller read just before the game needs it).*
3. **Mods:** three kinds work now ([guide](docs/modding.md)). File mods swap images, sounds, music, movies and level data on the disc with your own files, in all five games. Code mods replace any recompiled function with your own C. Stats mods change vehicle and weapon numbers in a text file, in all five games. The menu's Mods page shows every vehicle and edits its numbers. Any vehicle from the other games can drive in Twisted Metal 2, with its look, its numbers and a special like its own. *Next: its sounds, then the other four games.* Mods are off online, where matches use the original game; ported vehicles will be the exception.
4. **Online play:** matches stay in step frame by frame, each player sees only their own view, and ranked 8-player lobbies with matchmaking by skill, ranks, rewards and leaderboards work from the menu's Online section. Players can find each other by name, become friends, write to each other, use their own profile pictures and invite someone to a friendly match. Every ranked match is a random game on a random level, and players choose only their car. *Next: playing it with real opponents, invite codes and imported vehicles online.*
5. **Graphics:** anti-aliasing, texture filtering and texture replacement on Direct3D 12 and Vulkan.

The full plan is in the [roadmap notes](docs/design/roadmap.md).

## Rough edges

- **Twisted Metal accelerates with Up on the D-pad, not Cross.** That's the original game's layout; Cross confirms in menus.
- **Direct3D 12 has only been tested on Microsoft's software device so far.** Vulkan is the tested hardware renderer.
- **On macOS,** Vulkan needs MoltenVK installed; without it NativeTM uses the software renderer. The download isn't signed, so run `xattr -dr com.apple.quarantine` on the unzipped folder once if macOS refuses to open it.
- **On Windows,** SmartScreen may warn about an unrecognised app the first time. Choose *More info*, then *Run anyway*.
- **A console window shows while a game is built** and stays open while you play. The first Twisted Metal III launch builds the game a few times as it finds unpacked code; that's expected.
- **A game stops with `no recompiled function at XXXXXXXX`.** It called code the recompiler couldn't find on its own. Add the address to `entries` in its `config.toml` and recompile. [Details](docs/building.md#current-state)

## Reporting a problem

[Open an issue](https://github.com/7v0biscuit/NativeTM/issues/new) with your system, the game, the renderer and what you did. When a game stops, it prints what it was missing or doing; paste that output too. Changes between builds are in the [release notes](https://github.com/7v0biscuit/NativeTM/releases), and the design of each part is in [docs/design](docs/design).

## License

NativeTM's own source code is under the [MIT License](LICENSE). It covers only the code in this repository, not the original games or any of their code, data or assets, which belong to their owners. The menu's fonts, Bangers and Inter, are under the SIL Open Font License; see [third_party/fonts](third_party/fonts).

*Twisted Metal* is a trademark of Sony Interactive Entertainment. NativeTM is an independent fan project, not affiliated with or endorsed by Sony.
