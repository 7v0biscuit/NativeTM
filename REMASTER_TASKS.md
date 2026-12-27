# Remaster tasks

A running list of what each game needs, what has been proved and what comes
next. It is kept up to date as work lands, so a later session can pick up
where the last one stopped.

## Status labels

| Label | Meaning |
| --- | --- |
| VERIFIED | Seen working in the real game, with the evidence named |
| IMPLEMENTED_UNVERIFIED | Built and reachable, but not yet seen working where it matters (for example on a real graphics card) |
| PARTIAL | Some of it works, or it works in some games |
| BLOCKED | Cannot go further without something outside this project |
| NOT_APPLICABLE | Does not apply to these games |
| NOT_STARTED | Nothing built yet |

Evidence comes from runs with the user's own discs on a machine with no
graphics card: the software renderer, Vulkan through Mesa's software driver
(lavapipe), and Direct3D 12 only on GitHub's Windows machines through
Microsoft's software device. Nothing below has been checked on a real graphics
card, a 144 or 240 Hz screen or real speakers.

## Games and discs

Each game's settings are made for one program on one disc, checked by its
SHA-256 when the game is built.

| Game | Disc | Boot program SHA-256 | Game updates a second in a match |
| --- | --- | --- | --- |
| Twisted Metal | USA | `e806e22cb8103f56cccad1819623c563fff1ce76523e42ec78c5d57375fd13e4` | 20 |
| Twisted Metal 2 | USA | `12864f090a02c94b8b6e6d21d40119c12e59fd5a7327db4f80052c7e674e1bac` | 20 |
| Twisted Metal III | USA, Rev 1 | `c3318fde2878ff86f91030f99a2c89119f35c538c90e2e0694460380fd04a29f` | 30 |
| Twisted Metal 4 | USA, Rev 1 | `a449ad01f9a4b1fe3d0a9182cd63dc3a174fcb63971e5e73e7412e34c6532be5` | 30 |
| Twisted Metal: Small Brawl | USA | `6019ff738c916081f75e49844cca72b9ce67b22b40e02c6bc2a9fabfd1274ce1` | 20 |

All five are static recompilations: the disc's MIPS code is translated to C
and compiled for the PC. The console hardware the games talk to (graphics,
3D maths chip, sound, CD, controllers, memory cards, timers) is reimplemented
in `src/`. Other releases and regions are not supported yet.

## Reference projects

| Project | What it is | Licence | What it does that matters here | How it is used |
| --- | --- | --- | --- | --- |
| [Takedawn](https://github.com/xenophobentx/takedawn) | Burnout 3 (Xbox) recompiled | MIT, per its SourceForge mirror | Keeps the game's own 60 steps a second; on faster screens it draws in-between pictures and says so | Same approach as NativeTM's frame smoothing. No code taken |
| [TwistedMetal1234Recomp](https://github.com/jcoker85/TwistedMetal1234Recomp) | Twisted Metal 1 to 4 (PS1) recompiled with psxrecomp | PolyForm Noncommercial 1.0.0 | 30 and 60 updates a second in Twisted Metal 1 and 2, with corrections that keep handling, steering, smoothing and weapon timing the same per second; extra terrain drawn for 21:9 in III and 4 | Shows that 60 is reachable in the first two games. Its licence does not fit this MIT project, so none of its code is read or used; the same results are worked out independently |
| [sp00nznet/twistedmetal](https://github.com/sp00nznet/twistedmetal) | Twisted Metal (2012, PS3) recompiled | MIT | Different console and game | Not applicable |

No project called "Twisted Metal Ultimate" was found.

## Feature status

| Area | TM1 | TM2 | TM3 | TM4 | Small Brawl | Evidence and notes |
| --- | --- | --- | --- | --- | --- | --- |
| Game logic faster than the original | PARTIAL | NOT_STARTED | NOT_STARTED | NOT_STARTED | NOT_STARTED | See "Game logic timing" below |
| Original timing mode | VERIFIED | VERIFIED | VERIFIED | VERIFIED | VERIFIED | Same game state at 30, 60, 120, 144, 165 and 240 pictures a second, and after stalls (`docs/compatibility.json`) |
| In-between pictures (frame smoothing) | VERIFIED | VERIFIED | VERIFIED | VERIFIED | VERIFIED | Software and lavapipe; labelled as smoothing, not as game updates |
| Textures in perspective | VERIFIED | VERIFIED | VERIFIED | VERIFIED | VERIFIED | 98 to 100% of the textured screen; before and after frames on software and lavapipe |
| Precise vertices | VERIFIED | VERIFIED | VERIFIED | VERIFIED | VERIFIED | Unrounded positions from the 3D maths chip |
| Higher resolution (up to 8x) | VERIFIED | VERIFIED | VERIFIED | VERIFIED | VERIFIED | Lavapipe |
| 16:9 widescreen | VERIFIED | VERIFIED | VERIFIED | VERIFIED | VERIFIED | Matches and menus in every game |
| 21:9 ultrawide | NOT_STARTED | NOT_STARTED | NOT_STARTED | NOT_STARTED | NOT_STARTED | III and 4 need extra terrain drawn at the edges |
| Vulkan | VERIFIED | VERIFIED | VERIFIED | VERIFIED | VERIFIED | Lavapipe only |
| Direct3D 12 | IMPLEMENTED_UNVERIFIED | IMPLEMENTED_UNVERIFIED | IMPLEMENTED_UNVERIFIED | IMPLEMENTED_UNVERIFIED | IMPLEMENTED_UNVERIFIED | Tests pass on Microsoft's software device; no game run |
| Anti-aliasing (MSAA, SMAA, TAA) | NOT_STARTED | NOT_STARTED | NOT_STARTED | NOT_STARTED | NOT_STARTED | |
| HDR output | NOT_STARTED | NOT_STARTED | NOT_STARTED | NOT_STARTED | NOT_STARTED | Needs a real HDR display path |
| Upscalers and frame generation | NOT_STARTED | NOT_STARTED | NOT_STARTED | NOT_STARTED | NOT_STARTED | Vendor SDKs and their licences not yet looked at |
| Ray tracing | NOT_APPLICABLE | NOT_APPLICABLE | NOT_APPLICABLE | NOT_APPLICABLE | NOT_APPLICABLE | The games send screen-space triangles; there is no scene geometry to trace without rebuilding it |
| HD texture replacement packs | NOT_STARTED | NOT_STARTED | NOT_STARTED | NOT_STARTED | NOT_STARTED | File replacement mods exist; texture-by-hash replacement does not |
| Imported vehicles from other games | VERIFIED | VERIFIED | VERIFIED | VERIFIED | VERIFIED | Short matches with every vehicle; full tournaments with imports untested |
| Sound without gaps at any picture rate | VERIFIED | VERIFIED | VERIFIED | VERIFIED | VERIFIED | Gap counter in the log; real speakers untested |
| Separate music, effects and voice volume | NOT_STARTED | NOT_STARTED | NOT_STARTED | NOT_STARTED | NOT_STARTED | |
| One-click build before launch | VERIFIED | VERIFIED | VERIFIED | VERIFIED | VERIFIED | Cached, cancellable, a failed build never replaces a working one |
| Memory cards written safely | VERIFIED | VERIFIED | VERIFIED | VERIFIED | VERIFIED | Backup kept and restored if a card is damaged (tests) |
| Online ranked play | IMPLEMENTED_UNVERIFIED | IMPLEMENTED_UNVERIFIED | IMPLEMENTED_UNVERIFIED | IMPLEMENTED_UNVERIFIED | IMPLEMENTED_UNVERIFIED | Two copies on one machine stay in step; never played between two real PCs. The server is down until its owner starts it |
| Tournament played to the end | VERIFIED | VERIFIED | VERIFIED | VERIFIED | VERIFIED | Automated player with armour help |
| Two hours of play without a crash | VERIFIED | VERIFIED | VERIFIED | VERIFIED | VERIFIED | Sped up, without a window; two hours at normal speed in a window not done |

## Game logic timing

### Twisted Metal

What is known:

- The main loop caps the game at 20 updates a second. The cap is a value in
  memory (`0x8018E82C`, 20 on the disc), so a setting can change it while the
  game runs, without rebuilding.
- Each update reads how many 60 Hz ticks have passed since the last one (a
  halfword at `0x8018E890`: 3 at the original pace, 1 at 60 updates a second),
  and adds it to the game clock (`0x8018E830`). 75 calls in 35 functions read it
  through a small helper.
- Time is counted in whole 60ths of a second, so 60 updates a second is the
  most the game can do as built. Going past 60 means changing that unit
  everywhere it is used.

Measured from one moment of a match, with the same inputs, at the original cap
and with the cap set to 60 (harness: `lt.py` in the scratch folder, described
below):

| What | Original (20) | Cap 60 | Verdict |
| --- | --- | --- | --- |
| Distance driven per second, flat out | about 1,010 units | about 980 units | Close: driving speed already follows the tick count |
| Speed value | 1,632 | 544 | Stored per update, so a third at 60 is right |
| Turn per second, steering right | about 620 | about 360 | Wrong: steering does not follow the tick count |
| Player armour after 1.5 s parked | 113 | 97 | Wrong: damage taken grows with the update rate, most likely the computer cars' attacks |

Steering, found with a watchpoint on the heading (offset `0x230` of the player's
car record at `0x801A1914`):

- `0x80113A78` moves each car once per update: position plus velocity, angles
  plus turn rate, without looking at the step. Both rates are amounts per
  update. That is right for speed, which the game already scales by the step.
- The turn rate is worked out in `0x80112208` (the car update, called from
  `0x80151318`), which reads the step twice. At 60 updates a second the turn
  rate per 60 Hz tick is about half the original, and it builds up about six
  times more slowly. Most likely the turn rate is smoothed towards a target by
  a fixed amount each update, but this is not confirmed yet.
- The camera update for each player view (`0x8014408C`) also writes a heading,
  of the camera.

Handling values, found with a watchpoint on the car record:

- `0x80125710` refills about 20 handling values of each car every update.
  Five base values are multiplied by 60 divided by the rate the game measured
  (a halfword at `0x8018E892`: 20 or 60), so they come out 3 times larger at
  the original pace. Other values are derived from those five, among them the
  steering lock (offset 212 of the handling block).
- That is right for amounts per update, such as how much speed or steering
  changes in one update. It is wrong for limits: at 60 updates a second the
  steering lock is a third of the original, which is the main reason the car
  turns weakly.
- Acceleration and braking are amounts per update applied to a speed that is
  itself per update, so in true units they would need the factor twice. As
  built they get it once, so speeding up is quicker at 60 and braking measured
  weaker.
- The player's car record starts at `0x801A179C` (computer cars at
  `0x801A2104`, `0x5DC` apart). From `+0x380`: steering angle (halfword), speed
  per update at `+0x398`, heading at `+0x3A8`, turn rate at `+0x3B4`. The
  handling block is at `+0x138`.
- A scratch correction (one of NativeTM's code mods around `0x80125710`, local
  only) multiplies chosen handling values by a power of the tick count after
  the game fills them, and carries the rounding leftover from one update to
  the next. The game keeps whole numbers, and at 60 updates a second a drag of
  1.67 per update otherwise becomes 1.
- With the steering lock (offset 212) put back to its original size and the
  acceleration, braking and drag values (160, 164, 188) and the two derived
  from the steering rate (236, 240) divided by 3, short tests from the same
  moment, lined up on game time, give at 60 updates a second against the
  original:

  | Test (0.6 s) | Start 400 | Start 548 (top speed) |
  | --- | --- | --- |
  | Accelerate | 520 against 511 | 546 against 544 |
  | Brake | 220, same | 368, same |
  | Coast | 340, same | 488, same |
  | Turbo | 781 against 780 | 806 against 803 |
  | Steer: turned | 389 against 413 | 303 against 386 |
  | Steer: speed after | 451 against 511 | 519 against 544 |

- What is left is speed scrub in turns. `0x8011406C` takes the drag value off
  the speed while the wheels are turned past a grip limit, after the top speed
  limit has been applied. Divided by 3 that is right for coasting but too
  strong here, so the car slows in turns and turns less, most at top speed.
- Switching to 60 mid-match applies the old tick count once more, so game time
  jumps 2 ticks (33 ms) ahead once. Harmless, but tests must line up on game
  time.

Next actions:

1. Give the turn scrub in `0x8011406C` its own correction, so the drag value
   it uses keeps the original amount per second at the top speed limit, then
   repeat the steering tests at several speeds and with the wheels straight.
2. Turn the scratch correction into a proper setting: the list of values and
   powers in `games/tm1/config.toml`, applied by the runtime (not a mod), on
   for every car, off in online matches unless both players use it.
3. Find the code that decides when computer cars fire and how much damage hits
   do, with the same watchpoint method on the player's armour.
4. For each, scale what it does by the tick count, or run it only once every 3
   ticks where the original rhythm must stay.
5. Repeat the comparison for weapons, pickups, damage, AI, timers and the
   camera until every measure matches per second within a stated tolerance.
6. Then offer it as a setting with the original pace kept as the default.

### Twisted Metal 2, III, 4 and Small Brawl

Not started. Twisted Metal 2 is likely close to the first game. III and 4
already run 30 updates a second and use different engines.

## How the timing comparison works

`lt.py` drives a test build of a game through a socket (the scratch "bot"
build): it starts a match, forks the running game twice at the same moment,
then gives both copies the same buttons, one at the original cap and one with
the cap at 60. It reads the player's car once a second (position, speed,
heading, armour) and the computer cars' armour. `who.py` attaches a debugger to
the forked game and records which recompiled functions write a chosen
address while buttons are held. `m.py` compares turning, distance and braking
per second, and takes a list of handling values to correct, which a scratch
code mod applies after `0x80125710`. All are scratch tooling for now and will
move into `tools/` once they cover more than the first game.
