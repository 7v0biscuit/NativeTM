# Smooth pictures at the screen's rate, modern rendering, an in-game menu and fewer settings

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
- **Smooth pictures at the screen's rate.** Game logic stays at *Original
  pace* or *60 a second*. A new setting, **Frame blending**, fills a faster
  screen (up to 240 Hz) with pictures that blend the game's last two frames.
- **Modern rendering** on Vulkan and Direct3D 12: anti-aliasing, smooth
  texture filtering and texture replacement packs from the mods folder.
  (Done: smooth textures as the Look choice *Smooth*, and anti-aliasing by 2x
  supersampling. Multisampling is left out: the console's drawing reads back
  what it drew, which multisampled VRAM would have to resolve on every read.)
- **An in-game menu** over the game (resume, settings, quit to the menu), and
  settings grouped into fewer pages with a preview of what each one changes.

## Non-goals

- Hand-written versions of the games. The game always comes from the
  player's disc, recompiled on their machine.
- Game logic above 60. Twisted Metal, 2 and Small Brawl count time in whole
  sixtieths of a second, so 60 updates a second is the most they can do as
  built: above it, extra updates would get a time step of zero. Changing the
  games' unit of time would mean rescaling every speed, timer and table by
  hand, months per game, so the owner chose blending instead.
- Guessing ahead. Pictures are only ever drawn between two frames the game
  really made (an earlier version guessed ahead, and cars snapped back when
  they turned).

## Anti-goals

- Blending that changes the game. The game's own state must be the same, frame
  for frame, with blending on or off, at every picture rate.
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

### The runtime

The runtime can fire the console's refresh at any rate from 60 to 240, with
the remainder carried, and paces the window to it (`rt_refresh_hz()`,
`rt_original_vblanks()`). That stays as groundwork; the game program only
offers the original pace and 60.

### Frame blending

Each game frame is recorded as the shapes drawn into it, and each shape of
the newest frame is matched with the previous frame's: by the model points it
was made from where there are some, otherwise by texture and nearness (the
matching code from the earlier frame smoothing). On a screen faster than the
game, picture k of a refresh is drawn with every shape at its moment between
where it was in the previous frame and where it is in the newest, in screen
space and depth, then the real frame is put back. So the picture runs one
game update late (a sixtieth of a second at 60, more at the original pace)
and never shows a place the game did not draw. A cut, a movie or a frame that
cannot be matched shows as it is. The launcher setting is off by default,
since it adds that delay.

### Checking

The window test runs the same program with blending off and at 144 and 240
and checks its state matches frame for frame, in the same time. Unit tests
check a picture halfway between two frames, the first picture after a new
frame (the one before), and a change of course (never past the newest).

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
2. The runtime's refresh at any rate (groundwork).
3. Frame blending, for all five games at once.
4. Rendering.
5. In-game menu and settings pages.

The Android interpreter waits until this is done.
