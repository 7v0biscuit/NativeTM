<p align="center"><img src="docs/images/nativetm-banner.svg" width="900" alt="NativeTM: Twisted Metal, recompiled"></p>

**NativeTM turns the PlayStation Twisted Metal games into native Windows, Linux and macOS programs.** There is no emulator in between: the game's own code is read from your disc, translated to C and compiled on your PC, so it runs like any other program, with sharper graphics, true widescreen and smooth motion at your screen's refresh rate.

**[Download Pre-release v0.5](https://github.com/7v0biscuit/NativeTM/releases/tag/v0.5)** &nbsp;·&nbsp; [What's new in v0.5](docs/releases/v0.5.md) &nbsp;·&nbsp; [Features](#features) &nbsp;·&nbsp; [In progress](#in-progress) &nbsp;·&nbsp; [What's to come](#whats-to-come) &nbsp;·&nbsp; [Build it yourself](docs/building.md) &nbsp;·&nbsp; [Report a problem](https://github.com/7v0biscuit/NativeTM/issues/new)

[![Current prerelease](https://img.shields.io/github/v/release/7v0biscuit/NativeTM?include_prereleases&label=prerelease&color=d8432b)](https://github.com/7v0biscuit/NativeTM/releases)
[![Build and tests on Windows and Linux](https://github.com/7v0biscuit/NativeTM/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/7v0biscuit/NativeTM/actions/workflows/ci.yml)
[![MIT license](https://img.shields.io/badge/license-MIT-46566c)](LICENSE)
![Windows, Linux and macOS](https://img.shields.io/badge/runs%20on-Windows%20%C2%B7%20Linux%20%C2%B7%20macOS-2b1a1a)

> [!IMPORTANT]
> **Bring your own disc.** NativeTM contains no game code, data or assets, and never will. Everything made from the game is built on your machine, from a disc image you own.

<p align="center"><img src="docs/images/menu-games.webp" width="820" alt="NativeTM's menu: the five games in a list, with a card showing Twisted Metal's disc, play time and saves"></p>

## The lineup

Five games, one shared runtime. Every improvement to the runtime reaches all five.

| | Game | Disc (USA) | Where it stands |
| :---: | --- | --- | --- |
| **1** | Twisted Metal (1995) | SCUS-94304 | 🟢 **Playable.** Menus, full matches, sound and saves |
| **2** | Twisted Metal 2 (1996) | SCUS-94306 | 🟡 **Reaches matches.** Tournament and two-player Challenge |
| **III** | Twisted Metal III (1998) | SCUS-94249 | 🟡 **Reaches matches.** Tournament and two-player Deathmatch |
| **4** | Twisted Metal 4 (1999) | SCUS-94560 | 🟡 **Reaches matches.** Tournament and two-player Deathmatch |
| **SB** | Twisted Metal: Small Brawl (2001) | SCUS-94642 | 🟡 **Reaches matches.** One player and two-player Head to Head |

🟢 played through &nbsp;·&nbsp; 🟡 works in test runs, still needs long play sessions

### What each game has

| | 1 | 2 | III | 4 | Small Brawl |
| --- | :---: | :---: | :---: | :---: | :---: |
| Upscaling, true 16:9 and steady 3D | ✅ | ✅ | ✅ | ✅ | ✅ |
| Frame smoothing and low-latency input | ✅ | ✅ | ✅ | ✅ | ✅ |
| File, stats and code mods | ✅ | ✅ | ✅ | ✅ | ✅ |
| Every vehicle in 3D on the Mods page | ✅ | ✅ | ✅ | ✅ | ✅ |
| Listening to each vehicle's own sounds | – | – | ✅ | ✅ | ✅ |
| Its vehicles can drive in Twisted Metal 2 | ✅ | – | ✅ | ✅ | ✅ |
| Vehicles from other games can drive in it | 📋 | ✅ | 📋 | 📋 | 📋 |
| Ranked play, with your own full-screen view | ✅ | ✅ | ✅ | ✅ | ✅ |
| Levels in the ranked draw | 6 | 8 | 8 | 8 | 8 |

✅ in &nbsp;·&nbsp; 📋 planned &nbsp;·&nbsp; – not possible or not needed: the first two games keep all vehicle sounds in one shared bank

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

## Features

### Graphics and motion

<table>
<tr>
<td width="46%"><img src="docs/images/menu-smoothing.webp" alt="The Frame smoothing setting, with a drawing of a car moving in the game's own steps and smoothly on your screen"></td>
<td>

- **Three renderers:** Direct3D 12, Vulkan and software.
- **1× to 8× resolution** and full 8-bit colour.
- **True 16:9:** more of the arena on both sides, with the HUD in proportion.
- **Steady 3D:** corners are drawn at their exact position, so models don't wobble.
- **Frame smoothing** up to 240 Hz, at the original game speed and with no added delay.
- **Low-latency input:** the controller is read just before the game needs it.

</td>
</tr>
</table>

<details>
<summary><b>On the PlayStation, and in NativeTM</b></summary>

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

</details>

### Ranked play

<table>
<tr>
<td>

- **A random game on a random level** for every match. You pick only your car.
- **Brackets of 4 to 8 players,** one on one, each with their own full-screen view.
- **Matchmaking by skill:** the search starts near your rating and widens as you wait.
- **Elo rating** with six tiers, from Bronze to Champion, and three-month seasons.
- **XP, levels and rewards:** a title or colour at every level, and some only for reaching a tier.
- **Leaderboards** for rating and level, open to everyone.

</td>
<td width="46%"><img src="docs/images/menu-ranked.webp" alt="The ranked page: a made-up player's rank with the points to the next one, today's goals and the games that can be drawn"></td>
</tr>
<tr>
<td width="46%"><img src="docs/images/menu-searching.webp" alt="Finding players: the ratings being searched, and two other players in range"></td>
<td><img src="docs/images/menu-online.webp" alt="A bracket of eight players with made-up names, with the XP and rating the last match earned"></td>
</tr>
</table>

### Friends and profiles

<table>
<tr>
<td width="46%"><img src="docs/images/menu-friends.webp" alt="The friends list with made-up players, and one friend's profile"></td>
<td>

- **Find anyone by name** and open their profile.
- **Your own picture:** any PNG, JPG or moving GIF up to 16 MB.
- **Friends and messages,** which wait for a friend who is offline.
- **Friendly matches** by invitation, with no rating at stake.
- **Block and report** when you need to.
- **Sign up in the menu** with a name and a password (from the next release), or sign in with Discord or GitHub. There are no ports to open.

</td>
</tr>
<tr>
<td><img src="docs/images/menu-profile.webp" alt="A made-up player's profile: level, rating, wins, lobbies won and recent matches"></td>
<td><img src="docs/images/menu-messages.webp" alt="A conversation between two made-up players"></td>
</tr>
</table>

### Mods

- **Every vehicle in 3D,** drawn from your own disc, with its numbers beside it. Change them right there.
- **Vehicles from the other games in Twisted Metal 2,** as many as you like, driven by you, a friend or the computer. They bring their look, their numbers and a special like their own.
- **File mods** swap images, sounds, music, movies and level data for your own.
- **Stats mods** change armor, speed, weapon damage and more, in the menu or a text file.
- **Code mods** replace any function of the game with your own C.
- **Save a vehicle's model and textures** for Blender and other programs.
- **Online stays fair:** matches always use the original game.

The [modding guide](docs/modding.md) shows how to make each kind.

### The menu

<table>
<tr>
<td width="50%"><img src="docs/images/menu-settings.webp" alt="The Picture settings, with the choices for Widescreen on a card"><br><sub><b>Settings</b> in four tabs, each explained beside the list.</sub></td>
<td width="50%"><img src="docs/images/menu-options.webp" alt="A game's options: play, choose another disc image, show its disc in the folder, memory cards, remove"><br><sub><b>Options</b> for each game: Tab, Triangle or right-click.</sub></td>
</tr>
</table>

- Works with a keyboard, a mouse or a controller. Drop a disc image onto it to add a game.
- **Two memory cards for each game,** and a page to look after them.
- **Controls** light up as you press them, so you can test every key and button.
- **Surprise me** picks one of your games for you.
- **Updates itself,** if you want it to.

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

## In progress

These work in part, and are being worked on.

| | Works now | Still to do |
| --- | --- | --- |
| **The five games** | All reach matches; Twisted Metal is playable | Long play sessions of the other four, and fixing what they turn up |
| **Playing online** | Complete ranked lobbies, friendly matches and messages between copies on one machine | Matches between real players over the internet |
| **Imported vehicles** | Look, numbers and a special, in every game but the first | Their own sounds and car select picture |
| **Your own view online** | All five games | Small Brawl's HUD is spaced out, and Twisted Metal's a little |
| **Direct3D 12** | Passes every test on Microsoft's software device | Testing on real graphics cards |
| **macOS** | Builds and passes its tests whenever GitHub has a Mac free to run them | A signed download, and testing by people with a Mac |

## What's to come

Planned, roughly in this order. There are no dates.

**Vehicles**
- [ ] Imported vehicles in the first game
- [ ] Computer drivers that pick from every vehicle of every game
- [ ] Imported vehicles in online matches, the one kind of mod that will be allowed there
- [ ] Vehicles you make yourself

**Online**
- [ ] Lobbies you share with a code
- [ ] Watching other people's matches

**Graphics,** on Direct3D 12 and Vulkan
- [ ] Anti-aliasing
- [ ] Texture filtering
- [ ] Texture replacement

**Ideas we like,** not promised
- **Garage sets:** save a list of imports and numbers, and switch between them.
- **Grudge match:** the computer drives the same character from every game against you.
- **Replays:** save a match and watch it from any car.
- **Paint shop:** recolour a vehicle on the Mods page.

The [roadmap notes](docs/design/roadmap.md) have the details. Something missing? [Suggest it](https://github.com/7v0biscuit/NativeTM/issues/new).

## Questions

<details>
<summary><b>Do I need a disc?</b></summary>

Yes: an image (`.cue`, `.bin` or `.iso`) of the USA release of each game you want to play. NativeTM has no game data in it, and nobody here can give you any.

</details>
<details>
<summary><b>Is this an emulator?</b></summary>

No. The game's own code is translated to C and compiled for your PC. Only the console's hardware, such as its graphics and sound chips, is stood in for by NativeTM's runtime.

</details>
<details>
<summary><b>Why does the first launch take a while?</b></summary>

Your copy of the game is being built on your PC, once. Handing out built games would be handing out the games themselves.

</details>
<details>
<summary><b>Does it run the games faster?</b></summary>

No. They keep their original speed; only the picture is smoother.

</details>
<details>
<summary><b>Do I have to set anything up to play ranked?</b></summary>

No. Add your discs, sign in and choose **Find a ranked match**. A lobby starts with 4 to 8 players. The first time, some games run through all their levels once, which can take a good while.

</details>

## Rough edges

- **Twisted Metal accelerates with Up on the D-pad, not Cross.** That's the original game's layout; Cross confirms in menus.
- **Direct3D 12 has only been tested on Microsoft's software device so far.** Vulkan is the tested hardware renderer.
- **On macOS,** Vulkan needs MoltenVK installed; without it NativeTM uses the software renderer. The download isn't signed, so run `xattr -dr com.apple.quarantine` on the unzipped folder once if macOS refuses to open it.
- **On Windows,** SmartScreen may warn about an unrecognised app the first time. Choose *More info*, then *Run anyway*.
- **A console window shows while a game is built** and stays open while you play. The first Twisted Metal III launch builds the game a few times as it finds unpacked code; that's expected.
- **A game stops with `no recompiled function at XXXXXXXX`.** It called code the recompiler couldn't find on its own. Add the address to `entries` in its `config.toml` and recompile. [Details](docs/building.md#current-state)

## Documentation

| | |
| --- | --- |
| [Building NativeTM](docs/building.md) | Compiling it, every option, and how a game is configured |
| [Modding guide](docs/modding.md) | File, stats and code mods, and importing vehicles |
| [Running a server](docs/online-server.md) | Hosting ranked play, around the clock |
| [Design notes](docs/design) | How each part works and why |
| [Release notes](docs/releases) | What changed in each version |

## Reporting a problem

[Open an issue](https://github.com/7v0biscuit/NativeTM/issues/new) with your system, the game, the renderer and what you did. When a game stops, it prints what it was missing or doing; paste that output too. Changes between builds are in the [release notes](https://github.com/7v0biscuit/NativeTM/releases), and the design of each part is in [docs/design](docs/design).

## License

NativeTM's own source code is under the [MIT License](LICENSE). It covers only the code in this repository, not the original games or any of their code, data or assets, which belong to their owners. The menu's fonts, Bangers and Inter, are under the SIL Open Font License; see [third_party/fonts](third_party/fonts).

*Twisted Metal* is a trademark of Sony Interactive Entertainment. NativeTM is an independent fan project, not affiliated with or endorsed by Sony.
