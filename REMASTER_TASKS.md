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
| Game logic faster than the original | IMPLEMENTED_UNVERIFIED | NOT_STARTED | NOT_STARTED | NOT_STARTED | NOT_STARTED | Game logic setting, 60 a second, off by default; see "Game logic timing" below |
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

- The turn rate is worked out from the speed and the wheel angle each update,
  and its rounding loses up to a whole unit. At the original pace that loss
  happens once every 3 ticks, at 60 every tick, so the car turned less. The
  scratch correction works out what the original would turn over 3 ticks,
  with its rounding, and spreads it over the 3 updates. Speed scrub in turns
  (`0x8011406C`) turned out to be right without its own correction.
- Steering after these changes, against the original:

  | Test | Original | At 60 |
  | --- | --- | --- |
  | 0.6 s from speed 400: turned | 413 | 420 |
  | 0.6 s from top speed: turned | 386 | 326 |
  | 1.5 s from top speed: turned | 1,922 | 1,830 |
  | 1.5 s from top speed: speed after | 490 | 499 |

  At top speed the wheel reaches full lock a few ticks later at 60, which
  accounts for most of the short test's gap. Not solved yet.
- Hitting a wall at turbo speed costs the same armour at both paces (7, then
  4), at the same moment.

#### Weapons and shots (`IMPLEMENTED_UNVERIFIED`, scratch only)

- Each car's weapon cooldown is a halfword at `+1112` (player) or `+1300`
  (computer) from the car record, counted down once per update by
  `0x80132B78`; a second timer sits 54 bytes on. Shots are made by
  `0x8010D6DC` into a table of 40 slots, 60 bytes each, at `0x8019B584`:
  position at `+0`, velocity at `+24`, updates left at `+40`. `0x8010DDF0`
  moves every shot by its velocity once per update.
- So at 60 the computer cars fired about 3.5 times as often (81 shots against
  22 over the same game time) and shots flew 3 times as fast.
- With new cooldowns made 3 times as long and new shots given a third of the
  velocity and 3 times the updates, shots fly at the original speed per tick
  (about 85 to 117 units against 88 to 117) and the shot count fell to 32
  against 22. The rest of that gap comes from the computer cars driving
  differently, below.

#### Computer cars and shots (`IMPLEMENTED_UNVERIFIED`, scratch only)

- The first level has one computer car, at `0x801A2104`: handling block at
  `+524`, physics at `+1084`, world x and z at `+0x444` and `+0x448`, heading
  at `+0x464` (4096 to a turn). Its controls are 16 bytes at `+78`, cleared
  and set again on every update. `+0x34` and `+0x38` follow the player: they
  look like the point it is heading for, not its own position. Earlier
  versions of these notes measured distance from that point and from
  `+1084+56`; those distance numbers were wrong and are gone.
- Its update, `0x8011A3A8`, runs its driving choices and its movement
  together: the movement is called from inside the choice routines, so the
  choices cannot be run less often on their own.
- Test method matters here. Most tests switch a copy of the match to 60
  partway through. Anything moving at that moment keeps its speed in the old
  3-tick size, which made the computer car look as if it turned 2.5 times too
  fast and slid 2.7 times as far. Those results, and the reaction numbers
  built on them, were artefacts and are gone. The comparisons below use a
  copy that has run at 60 from its first match update (`prep60.py`).
- From that clean start, with every correction applied to the computer car
  exactly as to the player's (handling values, turn rate, weapon cooldowns,
  shot speed), averages over 10 seconds with the player driving 6 different
  patterns (parked, straight, circling left and right, zigzag, firing):

  | Measure (mean of 6) | Original | 60 |
  | --- | --- | --- |
  | Computer car distance per second | 498 | 642 |
  | Computer car turning per second | 541 | 593 |
  | Shots per second | 1.98 | 1.55 |
  | Player armour lost per second | 2.38 | 1.97 |

  Each pattern varies a lot (distance 371 to 656 at the original pace), so
  turning, shots and damage are within the spread. Distance is about 1.4
  spreads higher at 60, which is the one to watch. Leaving the turn-rate
  correction off for the computer car was worse: 2.8 times the damage.
- Holding its controls fixed from a clean start (throttle is control byte 4)
  gives the same distance per second at both paces (209 against 237). Held
  steering is harder to compare, because other parts of its driving reset
  the wheel and set its speed directly whatever the controls say.

Where it stands (27 December 2026):

- The corrections are now a real setting: **Game logic** in the launcher
  (`--game-logic original|60`), off by default, always off in online matches.
  They live in `games/tm1/logic.c`, named by `[logic] source` in the game's
  settings, and are built in under any code mods. The file does nothing at
  the original pace.
- It also keeps three update counters at the original pace: the player's and
  the computer car's "updates since a reset" (offsets `0x26E` and `0x15E` of
  their records, checked against 3) and a player timer set in updates (offset
  `0x490`), plus the game-wide update counter its readers see.
- Holding the computer car's throttle for 6 seconds from two starts gives
  the same ground per second at both paces (2,388 against 2,122 and 1,864
  against 1,911 over the whole run), so its physics match; the extra
  distance below comes from where its driving takes it.
- With the setting built in from the disc, the 6 driving patterns give the
  same numbers as the scratch version, so nothing was lost moving it:

  | Measure (mean of 6) | Original | 60 |
  | --- | --- | --- |
  | Computer car distance per second | 498 | 627 |
  | Computer car turning per second | 541 | 579 |
  | Shots per second | 1.98 | 1.60 |
  | Player armour lost per second | 2.38 | 2.75 |

  All four are within the spread between patterns. Distance is still the
  highest at about 1.3 times.
- Two game-wide counters also counted updates: a repeating count at
  `0x8018E9A8` and a countdown of about 2 seconds at `0x8019C730` that starts
  when something happens in the match. Both ran 3 times as fast at 60; both
  now move at the original rate (10 per half second at each pace). What
  reads them is not found yet.
- With those added, the 6 patterns give distance 522 against 498, turning
  578 against 541, shots 1.85 against 1.98 and armour lost 3.87 against
  2.38. One pattern (circling right) lost 11.2 armour a second at 60 and
  sets most of that average; the others are inside the original's spread of
  1.2 to 5.3. The "firing" pattern turned out identical to "straight" at
  both paces, so there are really 5 different patterns.
- The camera, with the computer car held still, keeps the same distance and
  angle at both paces; in turns its angle trails by about 0.1 to 0.2 seconds
  at 60. No threefold effect.

Next actions:

1. Find why the computer car covers more ground at 60, and why the player's
   wheel reaches full lock later at top speed.
2. Levels with more than one computer car: the counter fix now follows each
   computer car's own update (`0x8011A3A8`, called once per update with its
   record), so it covers every car. Still to check on a level with several.
3. Pickups, fire and other damage over time, the countdown and respawns.
4. A whole tournament played at 60 with the automated player, compared with
   the original pace for time taken and damage.
5. Then Twisted Metal 2 the same way.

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
