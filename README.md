<p align="center"><img src="docs/images/nativetm-banner.svg" width="900" alt="NativeTM: Twisted Metal, recompiled"></p>

<p align="center">
Play the five PlayStation Twisted Metal games as real programs on your PC.<br>
Sharper picture, true widescreen, mods, and ranked matches online.
</p>

<p align="center">
<a href="https://github.com/7v0biscuit/NativeTM/releases/download/v0.10/NativeTM-v0.10-windows-x64.zip"><img src="docs/images/download-windows.svg" width="240" alt="Download for Windows 10 and 11, 64-bit"></a>
<a href="https://github.com/7v0biscuit/NativeTM/releases/download/v0.10/NativeTM-v0.10-linux-x64.zip"><img src="docs/images/download-linux.svg" width="240" alt="Download for Linux x64"></a>
<a href="https://github.com/7v0biscuit/NativeTM/releases/download/v0.10/NativeTM-v0.10-macos-arm64.zip"><img src="docs/images/download-macos.svg" width="240" alt="Download for macOS on Apple Silicon"></a>
</p>

<p align="center">
<a href="docs/releases/v0.10.md">What's new in v0.10</a> &nbsp;·&nbsp;
<a href="#get-started">Get started</a> &nbsp;·&nbsp;
<a href="#what-you-can-do">What you can do</a> &nbsp;·&nbsp;
<a href="#roadmap">Roadmap</a> &nbsp;·&nbsp;
<a href="docs/help.md">Help</a> &nbsp;·&nbsp;
<a href="https://github.com/7v0biscuit/NativeTM/issues/new/choose">Report a problem</a>
</p>

<p align="center"><img src="docs/images/menu-games.webp" width="820" alt="NativeTM's menu: the five games in a list, with a card for Twisted Metal showing when it was last played"></p>

NativeTM reads a game from your disc, translates its code to C and compiles it on your PC. What you get is an ordinary program, with no emulator running underneath. The games keep their original speed and handling.

> [!IMPORTANT]
> **You need your own discs.** There is nothing from the games in this repository or in the downloads, and there never will be.

## The games

NativeTM is an early development build. An automated player has finished the one-player tournament in all five games, with its armor topped up so it could keep going. People have spent much less time with them, so expect a few surprises.

| Game | Disc (USA) | State |
| --- | --- | --- |
| **Twisted Metal** (1995) | SCUS-94304 | 🟢 Playable |
| **Twisted Metal 2** (1996) | SCUS-94306 | 🟢 Playable |
| **Twisted Metal III** (1998) | SCUS-94249 | 🟢 Playable |
| **Twisted Metal 4** (1999) | SCUS-94560 | 🟢 Playable |
| **Twisted Metal: Small Brawl** (2001) | SCUS-94642 | 🟢 Playable |

## Get started

1. **Download** the zip for your system with a button above and unzip it anywhere.
2. **Run NativeTM** and drop your disc image (`.cue`, `.bin` or `.iso`) onto the menu.
3. **Pick the game and press Enter.** The first launch builds it on your PC, which takes a minute or two. After that it starts straight away.

The menu works with a keyboard, a mouse or a controller, and NativeTM can keep itself up to date. If Windows or macOS won't open it, [the help page](docs/help.md#windows-or-macos-wont-open-it) has the fix.

## What you can do

### See more of the arena

<img src="docs/images/menu-picture.webp" align="right" width="440" alt="The Widescreen setting, with a drawing of the wider view">

Play at up to 8 times the original resolution in true 16:9, which shows more on both sides instead of stretching the picture. The wobble PlayStation models are known for is gone, and so are the textures that bend and swim as you drive.

Motion is smoothed up to 240 Hz without speeding up the game, at whatever rate your screen has, and your controller is read at the last moment to keep the delay low.

Direct3D 12 and Vulkan do the drawing, with a software renderer for PCs that have neither.

<br clear="all">

### Drive anything, anywhere

<p align="center"><img src="docs/images/any-game.svg" width="900" alt="Lines joining all five games: a vehicle from any of them can drive in the other four"></p>

Take Crimson Fury into Small Brawl, or Goggle Eyes back to 1995. Vehicles bring their look and their numbers, and fire the closest special the new game has. Turn on **Any rival** and the computer picks from every vehicle you have the disc for. Bosses only trade places with other bosses.

<img src="docs/images/menu-mods.webp" align="right" width="440" alt="The Mods page for Twisted Metal 2, with Any rival turned on and a list of imported vehicles">

The Mods page shows every vehicle in 3D, straight from your disc, with its stats beside it. Change them there and see the result in your next match.

You can also swap textures, sounds, music and movies for your own files, export models to Blender, or replace the game's functions with your own C code. The [modding guide](docs/modding.md) covers all of it.

<br clear="all">

### Play ranked

<img src="docs/images/menu-ranked.webp" align="right" width="440" alt="A bracket of eight players with made-up names, with the XP and promotion the last match earned">

Every ranked match is a random game on a random level. You choose the car, and that's it.

Lobbies hold 4 to 8 players of about your level and play out as a one-on-one bracket. Everyone gets the full screen to themselves. Winning moves you from Bronze towards Champion, and playing earns XP, titles and colours. Seasons last three months.

You can bring one imported vehicle, if both of you have the disc it comes from. Its numbers are worked out from the original games, and every other mod is off.

> Ranked is new. It works between copies on one machine, but hasn't been tested by real players over the internet yet.

<br clear="all">

### Bring friends

<img src="docs/images/menu-friends.webp" align="right" width="440" alt="The friends list with made-up players, and one friend's profile">

Make an account in the menu with a name and a password. There's no e-mail to confirm and no port to open.

Look people up by name, message them, and invite them to a friendly match with no rating at stake. Your profile picture can be any PNG, JPG or moving GIF up to 16 MB.

<br clear="all">

## Roadmap

There are no dates here. This is what's being worked on and what comes after it.

**Being worked on**

| | Works today | Still missing |
| --- | --- | --- |
| **The games** | All five reach matches | Long play sessions of the last four |
| **Online** | Whole lobbies, friendly matches and messages on one machine | Real matches over the internet |
| **Imported vehicles** | All five games, for you and the computer, and online | Full tournaments and long sessions |
| **Full-screen view online** | All five games | Small Brawl's HUD is spread too far apart |
| **Direct3D 12** | Passes every test on Microsoft's software device | Testing on real graphics cards |
| **macOS** | Builds and passes the tests | A signed download, and people to try it |

**Next**

- [ ] Vehicles you make yourself
- [ ] Private lobbies you share with a code
- [ ] Watching other people's matches
- [ ] Anti-aliasing, texture filtering and texture replacement

**Maybe one day:** saved garages of imports and stats, a grudge match against the same driver from every game, replays from any car, and a paint shop.

The [detailed roadmap](docs/design/roadmap.md) has the rest. Got an idea? [Suggest it](https://github.com/7v0biscuit/NativeTM/issues/new/choose).

## How it works

```mermaid
flowchart LR
    A["Your disc"] --> B["Recompiler<br>reads the game's<br>machine code"]
    B --> C["C code"]
    C --> D["C compiler<br>on your PC"]
    D --> E["A program<br>for your PC"]
```

The recompiler finds the functions in the game's PlayStation program and writes each one out as C. A runtime written for this project takes the place of the console around it: graphics, 3D maths, sound, movies, the CD drive, controllers and memory cards. All five games share that runtime, so a fix for one usually helps the rest.

More than 150 automated tests run on Windows and Linux after every change, and on macOS when GitHub has a Mac free. They use small programs written for testing, never the games.

[![Tests](https://github.com/7v0biscuit/NativeTM/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/7v0biscuit/NativeTM/actions/workflows/ci.yml)

## Get involved

The most useful thing you can do is play, then [say what broke](https://github.com/7v0biscuit/NativeTM/issues/new/choose). Include your system, the game and what NativeTM printed in its console window.

If you'd like to work on the code, start with [building NativeTM](docs/building.md) and the [contributing guide](CONTRIBUTING.md). Everything else is in the [docs](docs/README.md).

## License

NativeTM's code is under the [MIT License](LICENSE). The license doesn't cover the games, which belong to their owners. The menu's fonts, Bangers and Inter, use the [SIL Open Font License](third_party/fonts).

*Twisted Metal* is a trademark of Sony Interactive Entertainment. NativeTM is a fan project, not affiliated with or endorsed by Sony.
