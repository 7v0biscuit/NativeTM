# In-game menu

## Why

Changing a setting or leaving a game today means closing the window. Players
want a menu inside the game, in the launcher's look, to tune the picture and
sound and to get back to the launcher. The last part of the screen rate design
the owner approved (resume, settings that change while playing, quit).

## Approaches

- **Drawn by the window over the game picture (chosen).** Every picture, from
  any renderer, goes through one drawing step in the window (window.c), and
  the game runs inside the player, which already has the launcher's drawing
  code and fonts. The menu is drawn into an RGBA image with that code and
  shown on top.
- Drawn by each renderer into the game picture. Three renderers to change,
  and the menu would be scaled and filtered with the game.
- A separate window. Breaks full screen and controllers.

## What players see and do

- **Opening:** Escape, the PS or Home button, or Start and Select pressed
  together (owner's choice: all five games use Start for their own pause).
  The same again, or Back, closes it.
- **Offline** the game pauses, sound included, while the menu is open.
  **Online** the match keeps going; the menu says so, and the game gets no
  buttons from that player while it is open.
- A short list in the launcher's style over the dimmed game: Resume, Picture,
  Sound, Controls, Quit to launcher.
  - Picture: Resolution, Anti-aliasing, Look, Widescreen, Window filter, Full
    screen, Vertical sync, Frame blending. The names, choices and one-line
    descriptions are the launcher's own.
  - Sound: Volume, 0 to 100% in tens. New, in the launcher too.
  - Controls: what the keyboard keys and controller buttons do (read only).
  - Quit to launcher asks once; in an online match the question says the
    match counts as left.
- A change takes effect at once. Resolution, Anti-aliasing and Look remake
  the renderer, which shows a moment of black. Changes are saved to the
  launcher's settings when the game ends, so the next game starts with them.
- Game logic, input timing and online options stay in the launcher: changing
  them mid-match changes how the game plays.
- Start and Select pressed together never reach the game, so its own pause
  does not open as well.

## Constraints

- Nothing changes for a player who never opens the menu: no picture, timing or
  input difference.
- Works in a window and full screen, with Direct3D 12, Vulkan and software.
- Player-facing text follows the project's writing rules (plain, no dashes).

## Left to the builder

How settings travel back to the launcher (the plan uses a file of changed
keys that the launcher applies), the menu's exact layout and animation within
the launcher's look, and how the window keeps the menu sharp at any size.
