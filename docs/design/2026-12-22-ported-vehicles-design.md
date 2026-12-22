# Ported vehicles: a car from one Twisted Metal, playable in another

## Why

Each Twisted Metal has vehicles the others don't, and the ones they share play
differently. A ported vehicle brings one across whole: how it looks, how it
drives, how tough it is, and its special weapon. It is also the one change to
a game that is allowed online.

## Goals

- Pick a ported vehicle in the menu and play as it, in any of the five games.
- It brings its look, its stats and its special.
- It works online, for both players, without giving anyone custom numbers.
- Nothing from a disc is published: the vehicle is made on the player's PC
  from their own two discs.

## Non-goals

- Extra slots. A ported vehicle takes the place of one already in the game;
  each game's car select keeps its size.
- Changing a ported vehicle's numbers. Offline, a stats mod can do that.
- Ending movies, voices and story text. The replaced vehicle's stay.
- Custom vehicles that are in no Twisted Metal.

## What would make it a failure

- A ported vehicle that is better than anything the game has.
- Two PCs working out different numbers and drifting apart online.
- A special that only looks like the original one.

## Approaches

1. **Look only.** The replaced vehicle's stats and special stay. Fair without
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

The writer fits the vehicle to the replaced one: scaled to the original's
length on the target's scale, wheels put where the game turns them, and faces
and textures reduced until they fit the space the replaced vehicle had.

Converted files go through the file mods that exist already.

### Stats

A vehicle keeps its standing, not its raw numbers, because the scales differ.

- Each stat is the source number times the target's median, divided by the
  source's median, over playable vehicles. Bosses don't count.
- The result is held between the target's lowest and highest playable vehicle.
- Damage is taken against armor: a special that takes a tenth of a median
  car's health still does.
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

A special that doesn't fit the blocks gets code of its own. The runtime calls
ours in place of the replaced vehicle's special. The code is NativeTM's; the
configs hold only addresses, as they do for stats.

A vehicle is offered in a game only once its special works there. Until then
the menu doesn't list it.

### Menu

*Ported vehicles* under each game lists its slots, such as "Sweet Tooth", with
the vehicles that can take each one. A vehicle whose disc NativeTM hasn't seen
is listed with "needs the Twisted Metal disc". The car select shows the new
vehicle where the game draws a model there; a drawn portrait stays the old one.

### Online

- Both PCs work the vehicle out from their own discs and compare a fingerprint
  of the result before the match. If they differ, or a player lacks the disc,
  the match uses the game's own vehicles and says why.
- Both players' choices apply on both PCs. If they want the same slot, the
  higher seed's choice is used (the host's in a direct match).
- Stats, file and code mods stay off, as now. Numbers can't be edited: they
  are worked out again for the match.

## Order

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

- Holding stats within the target's own range. Without it, a vehicle at the
  edge of one game could be stronger than anything in another.
- Taking a slot instead of adding one.
- Not offering a vehicle until its special is done.

## Risks

- Specials are the bulk of the work: each is studied in one game and built
  again in others, and "plays the same" is a judgement.
- Memory. A Small Brawl car's file is about twice the size of a Twisted
  Metal 2 one, so some detail will be lost.
- The three later formats are only partly understood today.
