# Frame smoothing: predicted in-between frames

## Why

Each game keeps its original pace (Twisted Metal 1 updates at most 20 times
a second). Running the logic faster changes how the game plays, so the
picture has to be smoothed without touching the game. Modern games run their
logic at a fixed rate and draw in-between frames at the screen's refresh
rate; NativeTM does the same at the drawing level, for every game.

## What the player gets

- A **Frame smoothing** setting (`--smoothing off|predict`, default
  predict): between the game's own frames, the window shows predicted
  frames with every shape carried forward along its recent motion.
- No added delay: the newest real frame is shown as soon as it exists;
  predictions only fill the time until the next one.
- At refresh rates above 60 Hz, up to four pictures are shown per console
  refresh (120, 180 or 240 Hz).
- Dumps, screenshots and the game itself only ever see real frames.

## Approaches

1. **Predict ahead (chosen by the user):** extrapolate each shape from the
   last two frames. No added delay; a sudden turn or explosion can overshoot
   for at most one game step.
2. Blend the last two frames: smoothest, never overshoots, but shows
   everything one game step late (up to 50 ms in TM1).
3. Run the game logic faster: changes game speed (the bug just fixed).

## How

- **Frames:** a game frame is everything drawn between two changes of the
  displayed area (GP1 0x05 with a new start). The shapes drawn into the
  newly shown area are that frame. Games that never flip are left alone.
- **Recording:** a layer in front of the renderer keeps each drawing call
  (triangles, rectangles, lines, fills) of the frame being drawn. A frame
  that uploads or copies into its own display area (movies) isn't predicted.
- **Matching:** each shape of the newest frame is matched with the previous
  frame's shape of the same kind, texture page, palette, flags and texture
  coordinates, searching forward in drawing order. Unmatched shapes, and
  shapes that moved more than 48 pixels (a cut or a respawn), stay put.
- **Prediction:** at time t (in game steps since the newest frame, at most
  1), each matched corner is drawn at newest + (newest - previous) * t.
- **Drawing it:** the renderer saves the shown area, the shapes are drawn
  over it at their predicted places, the picture is read for the window, and
  the area is restored. The renderers gain `save_region` and
  `restore_region`; one without them gets no smoothing.
- **Timing:** the game step is measured as console refreshes between the
  last two frames. Each refresh shows K pictures (K = screen refresh / 60,
  1 to 4), at t = (refreshes since the frame + k / K) / step.
- Online play is unaffected: prediction happens after a frame is emulated
  and is undone before the game continues.
