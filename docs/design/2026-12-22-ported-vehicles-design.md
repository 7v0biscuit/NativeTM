# Ported vehicles: a car from one Twisted Metal, playable in another

## Why

Each Twisted Metal has vehicles the others don't, and the ones they share play
differently. A ported vehicle brings one across whole: how it looks, how it
drives, how tough it is, and its special weapon. It is also the one change to
a game that is allowed online.

## Goals

- Pick a ported vehicle in the menu and play as it, in any of the five games.
- It brings its look, its stats and its special.
- It gets a slot of its own. Every vehicle the game came with stays.
- Any number of vehicles can be imported, and offline nothing about them is
  held back: any stat, any size of model, vehicles people made themselves.
- It works online, for both players, without giving anyone custom numbers.
- Nothing from a disc is published: the vehicle is made on the player's PC
  from their own two discs.

## Non-goals

- Ending movies. An imported vehicle uses its host's (see Extra slots). Its
  driver's bio and its own sounds do come along, where its disc has them.

## What would make it a failure

- Online, a ported vehicle that is better than anything the game has.
- An extra slot that breaks the vehicles or levels the game came with.
- Two PCs working out different numbers and drifting apart online.
- A special that only looks like the original one.

## Approaches

1. **Look only.** Another vehicle's stats and special are used. Fair without
   any rules, and the least work. Not chosen: the vehicle would only be a skin.
2. **Look, stats and special, rebuilt in the target game (chosen).** The model
   and numbers are converted; the special is written again on top of the
   target game's own projectiles, explosions and effects.
3. **Run the source game's own code for the special.** Closest to the
   original, but that code expects its own game's memory, physics and drawing
   around it. Not workable between different engines.

## What the discs hold

- Twisted Metal and Twisted Metal 2 share a family of model files (`DMD`) and
  texture files (`TMS`): lists of corners and normals, faces that point into
  them, and a tree of parts. Twisted Metal 2 uses a smaller scale and one file
  per vehicle. Twisted Metal keeps all its cars together, and its levels are
  expected to hold copies.
- Twisted Metal III (`CARS/*.CAR`), 4 (`DATA/*.MR`) and Small Brawl
  (`CAR/*.PSX`, with ghosts in `CRG/`) each have a format of their own.

## Design

### One vehicle in the middle

Each game gets a reader (its files to a common vehicle) and a writer (a common
vehicle to its files). Five of each cover every pair. The common vehicle has:

- parts: body, wheels and moving pieces, with corners, normals and faces
- textures and their palettes
- its stats, and the median of its game's playable vehicles for each one
- the id of its special

The writer scales the vehicle by the ratio of the two games' median vehicle
lengths and puts its wheels where the target turns them. Nothing is reduced:
the extra memory below holds the whole model.

### Extra slots

The games were built for a fixed number of vehicles, checked in many places,
so an imported vehicle doesn't widen those tables. It gets an id past the
game's last one, which only NativeTM's own code sees, and names a **host**: a
vehicle of the game whose set-up code runs first. NativeTM then changes that
one car, not the host's kind: its model, textures, stats and special. The
real host can be in the same match, unchanged.

- **Car select:** the imported vehicles follow the last original one. The game
  sees the host's id and NativeTM remembers which imported one was meant, for
  each player.
- **Computer drivers** can be given imported vehicles, chosen in the menu.
- **Memory:** models go in 6 MB where the console has nothing (`mem_use_imports`). The
  game's own memory use doesn't change.
- **How the files get in (built):** the game loads every car's model and
  textures through one function. NativeTM answers it for a driver with an
  imported vehicle, so the disc and the game's tables stay as they are. The
  vehicle is built ahead of time on each of the game's own cars, because the
  game's code expects that car's wreck, lights and parts.
- **Textures (not needed so far):** the GPU emulation gets a second 1 MB of video memory, reached
  with a texture page bit the games don't use.
- **Vehicle packs:** a folder in `mods/<game>/vehicles/` with a model, images
  and a text file of stats and special, for vehicles people make themselves.
  Imported ones are the same thing, made by NativeTM from a disc.

### Stats

A vehicle keeps its standing, not its raw numbers, because the scales differ.

- Each stat is the source number times the target's median, divided by the
  source's median, over playable vehicles. Bosses don't count.
- Online, the result is held between the target's lowest and highest playable
  vehicle. Offline it isn't, and any number can be edited.
- A special's damage keeps its standing among its own game's specials, within
  half to one and a half times what the special it uses does in the target
  game. Taking it against armor made every one too weak: the games count shots
  differently.
- Where the games measure a thing differently, the nearest pair is used:
  Twisted Metal III and 4 have engine power and drag, the others have top speed
  and acceleration. A stat the source doesn't have gets the target's median.
- Everything is whole-number arithmetic, so every PC gets the same result.

### Specials

A special is described once, from its own game: how many shots, how they are
aimed, speed, damage, timing, and what a hit does. Each target game then has a
small set of building blocks written on its own functions:

| Block | Used for |
|---|---|
| Shot | Straight, homing, lobbed or dropped projectiles, one or several |
| Stream | Flames and beams held for a time |
| Blast | A shockwave or explosion around the car |
| Charge | Ramming and grabbing |
| State | Freezing, burning, slowing the car that was hit |

In Twisted Metal 2 the blocks are, for now, eleven of its own specials: each
vehicle fires the nearest, and the player can pick another. Slowing, freezing
and shapes of their own come later.

A special that doesn't fit the blocks gets code of its own. The runtime calls
ours in place of the host's special, for that car only. The code is NativeTM's; the
configs hold only addresses, as they do for stats.

A vehicle is offered in a game only once its special works there. Until then
the menu doesn't list it.

### Menu

*Imported vehicles* under each game lists the ones available, each on or off.
A vehicle whose disc NativeTM hasn't seen is listed with "needs the Twisted
Metal disc". The car select shows the imported vehicle where the game draws a
model there; a drawn portrait is the host's.

### Online

- Both PCs work the vehicle out from their own discs and compare a fingerprint
  of the result before the match. If they differ, or a player lacks the disc,
  the match uses the game's own vehicles and says why.
- Both players' choices apply on both PCs. Slots can't clash.
- Vehicle packs people made, and edited numbers, stay off online.
- Stats, file and code mods stay off, as now. Numbers can't be edited: they
  are worked out again for the match.

## Order

0. Lift the limits mods have today: memory, how many stats, mods that change
   the same function.
1. Twisted Metal cars in Twisted Metal 2. First car: Crimson Fury, the whole
   way through, then the rest that Twisted Metal 2 doesn't have.
2. The menu and online parts, on that pair.
3. Twisted Metal 2 as a source; then III, 4 and Small Brawl, each as source
   and target.
4. Twisted Metal as a target, last: its levels have to be rewritten.

Each step is usable on its own and is pushed when it's done.

## Testing

- Readers and writers: made-up vehicles in each format, read back equal.
  No game data in the tests.
- Stats: fixed examples, including the limits and missing stats.
- In the real games, on the maintainer's discs: the vehicle is drawn whole,
  drives at its converted speed, and its special does its converted damage.
- Online: two copies play a match with a ported vehicle and stay in step, and
  a mismatch falls back to the original vehicles.
- A game with no ported vehicle draws the same frames as before.

## Decided here

- Holding stats within the target's own range online. Without it, a vehicle at
  the edge of one game could be stronger than anything in another.
- Extra slots that borrow a host instead of longer tables in each game.
- Not offering a vehicle until its special is done.

## Risks

- Specials are the bulk of the work: each is studied in one game and built
  again in others, and "plays the same" is a judgement.
- Room for shapes: each game has a fixed amount of memory for the shapes of
  one frame. Several very detailed vehicles at once could fill it, so that
  buffer may have to move to the extra memory too.
- The three later formats are only partly understood today.

## Seeing vehicles, bios and voices (added on request)

- **Mods page:** in the menu, a tab per game; each vehicle turns on the spot with its
  numbers beside it. It follows the player's mods while they edit them. An
  imported vehicle shows here the same way, with its converted numbers.
- **Bios:** an imported vehicle brings its driver's bio pages. This replaces
  the earlier call that the game's text stays the host vehicle's. The pages are
  pictures on the disc: `UABIOS/SCNDBnn` (Twisted Metal, two each),
  `BIOS/xxINFO.TIM` (2), `MENU/I<NAME>.TIM` (III), `DATA/MENU/CHAR.MR` (4),
  `SHL/CARI/xxINFO.TIM` (Small Brawl). A game that shows a picture of the same
  size gets it as it is; otherwise it is scaled.
- **Voice lines:** brought along where the source game has any, replacing the
  host's. Where it has none, the vehicle stays silent and does not borrow the
  host's voice.
- As with everything else, these come from the player's own discs and are never
  shared.
