# Frame smoothing: predicted in-between frames

> Taken out after v0.11. Wrong guesses about where computer cars were going
> made them jump, so NativeTM now shows only the pictures each game draws.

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
  Uploads of a few pixels, such as a gauge the game redraws, don't count.
- **Known points:** the runtime remembers which model point each screen
  corner is, how far away it is and where it is before rounding, through
  memory and, by value, through copies the games make. A corner drawn at the
  limit of what the GTE can say keeps its real place further out. One too
  near the eye, where the GTE's division gives up, counts as unknown.
- **Ground:** the first game works out its ground tiles itself. When most
  known corners of a texture lie in one plane, the others get their depth
  from it.
- **The camera:** corners that are surely the same in both frames give the
  camera's movement, as one 3x4 matrix. Each 32-pixel patch of the screen
  has the same say, so the player's car doesn't outvote the scenery.
- **Matching:** each shape is matched with one of the same look and points
  that is nearest to where the camera, its own earlier movement or standing
  still would put it. Pieces joined to one that was found are looked up by
  the corner they share. A solid piece whose size changed was matched
  wrongly and is dropped.
- **Prediction:** at time t (in game steps since the newest frame, at most
  1), a corner with a known depth goes straight on through space, not
  across the screen. Corners that meet stay together. New corners go with
  the thing they are part of, or with the scenery. Things that turn by more
  than about 30 degrees a step, such as wheels, go along without turning.
  Flat shapes that moved more than 48 pixels stay put.
- **Corrections:** a new frame never lands exactly where the prediction
  was. Each corner starts from where it was last shown and is eased to its
  real path over the next step, by 24 pixels at most.
- **Drawing it:** the renderer saves the shown area, the shapes are drawn
  over it at their predicted places, the picture is read for the window, and
  the area is restored. The renderers gain `save_region` and
  `restore_region`; one without them gets no smoothing.
- **Timing:** the game step is measured as console refreshes between the
  last two frames. Each refresh shows K pictures (K = screen refresh / 60,
  1 to 4), at t = (refreshes since the frame + k / K) / step.
- Online play is unaffected: prediction happens after a frame is emulated
  and is undone before the game continues.

## Known limits

- A sudden change of the game's own camera can't be foreseen.
- Pieces the game has cut at the edge of the screen itself have corners of
  unknown depth. A hairline can open beside them, mostly in the road of
  Twisted Metal III.
- Working out the movement takes 1 to 4 ms once per game update.
