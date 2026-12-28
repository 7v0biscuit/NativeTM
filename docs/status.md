# Development status

NativeTM builds all five PlayStation Twisted Metal games from the player's own
USA discs and runs them as native programs on Windows, Linux and macOS. All five
reach matches, and an automated player has finished the one-player tournament
in each of them. People have played them much less.
[Known issues and workarounds](known-issues.md) · [Roadmap](design/roadmap.md)

## Current priorities

1. Game logic at 60: computer cars in Small Brawl that fight each other too
   often, and turning in Twisted Metal 4. Then special weapons, pickups and
   other arenas at 60 in every game.
2. Online play between real people over the internet.
3. Longer play sessions of every game, and full tournaments with imported
   vehicles.

## The games

| Game | State | Game logic at 60 |
| --- | --- | --- |
| **Twisted Metal** | Playable: menus, matches, sound, saves | Handling, computer cars, weapons and crash damage checked against the original pace |
| **Twisted Metal 2** | Playable in testing | Straight driving, steering and computer car speeds checked |
| **Twisted Metal III** | Playable in testing | Driving and computer cars checked; still being tuned |
| **Twisted Metal 4** | Playable in testing | Driving and computer drivers checked; cars turn a little too far |
| **Twisted Metal: Small Brawl** | Playable in testing | Handling, gun and hazards checked; computer cars fight each other too often |

## Recompiler and runtime

The recompiler reads each game's PlayStation program, finds its functions and
writes each one out as C. Code a game loads or unpacks while it runs is captured
on the player's PC the first time it appears, and the game is built again with
it. The player's own C compiler (Zig, shipped in each download) builds the
result into a program.

A runtime written for NativeTM stands in for the console: the graphics chip, the
3D maths chip, sound, movies and streamed audio from the CD drive, controllers
and memory cards. All five games share it.

- **Graphics:** Direct3D 12, Vulkan and a software renderer, up to 8 times the
  original resolution, true 16:9, steady models and textures drawn in
  perspective.
- **Timing:** each game runs at its original speed. Frame smoothing draws
  pictures between updates up to 240 Hz, and the Game logic setting can run the
  game's own updates 60 times a second, with a file of corrections per game
  (`games/<game>/logic.c`).
- **Mods:** stats, file and code mods, and vehicles from any of the five games
  in any other. [Modding guide](modding.md)
- **Online:** lockstep matches with each player's own full-screen view, ranked
  8-player lobbies, friends and messages, on a server that runs on its own.
  [Running a server](online-server.md)

## Testing

More than 150 automated tests run on Windows and Linux after every change, and
on macOS when GitHub has a Mac free. They use small programs and disc images
built by the test suite, never the games. Game behaviour is checked on real
discs on a development machine, by comparing the same moment of a match at the
original pace and at 60.
