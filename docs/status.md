# Development status

NativeTM builds all five PlayStation Twisted Metal games from the player's own
USA discs and runs them as native programs on Windows and Linux. All five
reach matches, and an automated player has finished the one-player tournament
in each of them. People have played them much less.
[Known issues and workarounds](known-issues.md) · [Roadmap](design/roadmap.md)

## Current priorities

1. Game logic at 60: the last differences in Small Brawl's computer cars. Then special weapons, pickups and
   other arenas at 60 in every game.
2. Online play between real people over the internet.
3. Longer play sessions of every game, and full tournaments with imported
   vehicles.

## The games

| Game | State | Game logic at 60 |
| --- | --- | --- |
| **Twisted Metal** | Playable: menus, matches, sound, saves | Handling, computer cars, weapons, turbo and crash damage checked against the original pace |
| **Twisted Metal 2** | Playable in testing | Driving, steering, computer car speeds, computer car top speed, the gun, missiles, specials and turbo checked |
| **Twisted Metal III** | Playable in testing | Driving, computer cars, turbo, button codes and special weapon countdowns checked; still being tuned |
| **Twisted Metal 4** | Playable in testing | Driving, steering, computer cars, button codes and the special weapon icon checked |
| **Twisted Metal: Small Brawl** | Playable in testing | Handling, gun, hazards, computer car steering and attacks, specials, arena effects, button codes and the random arena event checked; computer cars still go after you a little less |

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
- **Vibration:** the controllers shake the way a DualShock did, in the games
  that use it. Checked in matches of Twisted Metal III, 4 and Small Brawl: each
  sets up its motors and runs them. Settings, Play, Vibration turns it off.
- **Music and effects volumes:** Settings, Play, Sound, and the in-game Sound
  page, both live. Music is the disc's own audio (CD tracks and XA), so it
  also covers the film scenes; Effects is everything the sound chip plays.
- **Button remapping:** on the launcher's Keyboard and Gamepad pages (Settings,
  Play), pick a button and press Enter or Cross, then the new key or button.
  Taking one another button uses swaps the two; Reset puts the usual ones back.
  Escape and the Home button stay with the menus. The in-game Controls page
  shows your keys.
- **Stick deadzone:** Settings, Play, Stick deadzone (5% to 25%) makes a
  drifting stick read as centred, keeping full tilt and direction.
- **In-game menu:** Escape, a controller's Home button, or Start and Select
  together open it over the game. Offline the game and its sound wait. Online
  the match goes on. It changes picture settings and the volume while you play
  and keeps the changes for next time; Resolution, Anti-aliasing and Look's
  colour depth change from the next start.
- **Texture packs:** `--dump-textures` saves every texture a game draws, and
  PNGs in `mods/<game>/textures/` replace them, at up to 8 times their size, in
  Direct3D 12 and Vulkan. Checked in a Twisted Metal match: a pack of the
  dumped pages as they are draws the same picture pixel for pixel, and one
  changed page shows only where that page is drawn.
- **Timing:** each game runs at its original speed, and every picture shown is
  one the game drew. The Game logic setting can run the game's own updates 60
  times a second, with a file of corrections per game
  (`games/<game>/logic.c`).
- **Mods:** stats, file and code mods, and vehicles from any of the five games
  in any other. [Modding guide](modding.md)
- **Online:** lockstep matches with each player's own full-screen view, ranked
  8-player lobbies, friends and messages, on a server that runs on its own.
  [Running a server](online-server.md)

## Testing

More than 150 automated tests run on Windows and Linux after every change. They
use small programs and disc images
built by the test suite, never the games. Game behaviour is checked on real
discs on a development machine, by comparing the same moment of a match at the
original pace and at 60.
