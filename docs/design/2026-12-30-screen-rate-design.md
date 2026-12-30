# Screen-rate game logic, modern rendering, an in-game menu and fewer settings

## Why

Players want the games to feel like modern PC games: logic that keeps up with
a 120, 144 or 240 Hz screen, a cleaner picture, settings they can change
without leaving a match, and no settings that fight each other. NativeTM keeps
building each game from the player's own disc into a native 64-bit program;
everything here goes on top of that.

## Goals

- **Fewer settings.** Frame limit and CPU speed leave the menu. True colour,
  Precise vertices and True textures become one setting, **Look**, with
  *Modern* (today's defaults) and *PlayStation* (all three off).
- **Game logic at the screen's rate.** **Game logic** offers *Original pace*
  and *Screen rate*. Screen rate follows the monitor, up to 240 Hz, and every
  game keeps cars, weapons and timers at their original speed there.
- **Modern rendering** on Vulkan and Direct3D 12: anti-aliasing, smooth
  texture filtering and texture replacement packs from the mods folder.
- **An in-game menu** over the game (resume, settings, quit to the menu), and
  settings grouped into fewer pages with a preview of what each one changes.

## Non-goals

- Hand-written versions of the games. The game always comes from the
  player's disc, recompiled on their machine.
- Screen-rate logic online. Online matches keep the original pace.
- Matching the original exactly at screen rate. As at 60, the games round
  their numbers once per update, so a faster rate can come close but never
  match exactly. Original pace stays the default and stays exact.

## Anti-goals

- A game that plays faster or slower at screen rate than at the original
  pace. The arena scans and side-by-side comparisons decide this, per game
  and per rate.
- A removed setting that changes how anyone's game looks or plays: Look
  *Modern* equals today's defaults, and without a CPU speed setting each game
  uses the same default it already did.

## Design

### Settings

The launcher drops Frame limit (the window is always paced, by vertical sync
or by the timer) and CPU speed (Game logic picks it, as it already does when
none is given). Look replaces the three picture toggles and passes the same
options to the game as today. The command-line options stay for testing and
are listed under testing in `docs/building.md`. Background motion stays: it
is the menu's reduced-motion option for people who need it.

### Screen rate in the runtime

`rt_logic_rate()` returns the chosen rate (60 to 240) instead of only 60. The
console's refresh interrupt then fires at that rate, counted in CPU cycles,
so sound, the CD drive and the timers keep real time. Each game waits one
refresh per update, as it does at 60 today.

Two shared helpers replace the per-game arithmetic that assumes 60:

- `rt_original_step()`: true on the updates where an update at the original
  pace would have happened (the original time crossed a whole update), so
  counters that step once per update step at the original pace at any rate.
- `rt_scale(int32_t d, int32_t* left)`: d times the original rate over the
  current one, with the remainder carried, for amounts added each update.

Every game's corrections move onto these helpers, so one set works at 60,
120, 144 and 240. Corrections tied to a factor of 2 or 3 (for example Twisted
Metal III's gun reload, 2N + 1) get a general form.

### Checking

For each game and each of 60, 120, 144 and 240: the arena scans (every level,
both paces, flags anything stepping at the wrong rate) and the comparisons
used at 60 (driving, turning, computer cars, weapons, turbo). Twisted Metal
first, then 2, III, 4 and Small Brawl.

### Rendering

Both GPU backends gain multisample anti-aliasing and supersampling (drawing
above the chosen resolution and scaling down), bilinear texture filtering
that respects the PlayStation's texture windows, and replacement textures
matched by the hash of the original texture, loaded from
`mods/<game>/textures/`.

### In-game menu

A key or the controller's Start-and-Select opens a menu drawn over the paused
game, in the launcher's style: resume, the settings that can change while
playing (Look, resolution, widescreen, Game logic, sound volume), and quit to
the menu. Settings that need a restart say so.

## Order

1. Settings cleanup.
2. Screen rate in the runtime and the shared helpers; Twisted Metal at
   screen rate.
3. Twisted Metal 2, III, 4 and Small Brawl at screen rate.
4. Rendering.
5. In-game menu and settings pages.

The Android interpreter waits until this is done.
