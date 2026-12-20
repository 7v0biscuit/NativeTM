# Online play: each player sees only their own view, full screen

## Why

The Twisted Metal games' two-player modes are split screen: one console, both
players' views on one TV. Online, each player has their own screen, so showing
the other player's half gives away where they are and wastes half the
picture. Online play must show each player only their own view, full screen.

## Goals

- During an online match, each PC shows only its own player's view, filling
  the window at the normal 4:3 shape (not a stretched or letterboxed strip).
- The other player's view never appears on screen.
- Both PCs stay in step: nothing about this may make the two games' memory
  differ.
- Menus, car select and the winner screen look as they do now (they show both
  players' choices, not their views).

## Non-goals

- Hiding the other view from someone who modifies NativeTM. Both PCs hold the
  whole match in memory, as lockstep requires.
- Offline split screen on one PC: unchanged.

## Approaches

1. **Squash each view's height in the 3D maths chip, then stretch your half
   (chosen).** The games draw each player's view into half the screen with the
   same projection. While the split view is up, the 3D maths chip projects
   heights at half scale, so each half holds a whole screen's view. Each PC
   then shows only its own half, stretched back to full height. Both PCs apply
   the same squash to both views, so their memory stays identical. Proven on
   Twisted Metal 1 with a test build: the stretched half shows the arena at
   correct proportions.
2. **Change each game's code to draw one full-screen view.** Looks the same,
   but it's deep work per game, and the drawing code would then run
   differently on each PC, breaking lockstep.
3. **Show your half as a letterboxed strip.** Simplest, but not full screen.

## Design

- **Per-game config**, new `[online]` section:
  ```toml
  [online]
  split = "top-bottom"                 # controller 1 top, controller 2 bottom
  split_when = "u8 0x8017BA58 == 17"   # Twisted Metal 1: in the arena
  ```
  `left-right` is also accepted
  for games that split the other way. A game without `[online]` shows the
  full picture online, as now.
- **When it applies:** only in online matches (`--net-host` / `--net-join`),
  checked once per frame from game memory, so both PCs switch on the same
  frame.
- **3D maths chip:** while the split view is up, projected heights (or widths
  for `left-right`) are halved around the view's centre, on both PCs, for both
  views.
- **Display:** the window, screenshots and frame dumps show only the local
  player's half, scaled to fill the 4:3 picture.
- **HUD:** things the game draws flat (gauges, text, sprite effects) would
  come out twice as tall, so on the local PC only each flat shape is drawn at
  half height around its own centre: it stays where it is and has its normal
  size once stretched. (Pulling each corner toward the nearer edge of the half
  was tried first and tore apart shapes crossing the middle.) This happens in
  the renderer and never touches game memory.
- **`--own-view 1|2`** turns this on without going online, for testing and for
  watching one player's view.

## Left to the builder

- Vertical detail: the stretched half has half the rows. At the default 4×
  scale that is still twice the console's own resolution; no extra work now.
- Widescreen stays off online, as today.
- The other games get their `[online]` values when each reaches online play.
