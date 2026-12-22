# Roadmap

The agreed order of work. Everything goes into the shared runtime, so every
game (Twisted Metal, 2, III, 4 and Small Brawl) gets each feature; widescreen
and the frame-rate work also need changes per game.

1. GPU renderer
   - Stage 1: front end, software renderer, timing, headless mode (done)
   - Stage 2: Vulkan backend (done)
   - Stage 3: DirectX 12 backend (done)
   - Stage 4: window, presentation and settings (SDL3) (done)
   - Further enhancements on both backends (anti-aliasing, texture
     filtering, texture replacement and the like)
2. GTE (3D maths chip) and the wobbly-polygon fix (done)
3. CD access and streaming (done)
4. Controllers (done)
5. Sound (done; Twisted Metal is playable from your own disc)
   - Then MDEC (full-motion video decoding) (done)
6. Widescreen (done in the runtime: 3D view and flat 2D drawing)
7. Each game running: Twisted Metal (60 updates/s), then 2, III, 4 and
   Small Brawl, in that order
8. 240 fps game logic, for all games together once every game runs
9. Mod support: replacement assets (textures, sounds, music, movies),
   gameplay data changes (vehicles, weapons, levels) and code mods
   - Stats mods: vehicle and weapon numbers in a text file (done for
     all five games)
   - Vehicles ported from one Twisted Metal to another, in extra slots, and
     vehicles people make themselves
   - Online matches use the original game: no mods and no changed numbers.
     Ported vehicles are the one planned exception
10. Online play: direct connect between friends first, then public
    matchmaking on top (needs a hosted server)

## 240 fps requirement

Game logic must run at 240 updates per second, not the console's rate:
movement, physics, weapons, AI, timers and animation all advance in steps 4×
smaller than at 60 fps (8× for anything that ran at 30 fps), so the game
plays at the same speed but updates 240 times a second. Drawing more frames
from the same logic (interpolation or repeated frames) does not meet this.
This applies to every game in the series.

What it takes, per game: find where the game advances one frame of logic and
every value tied to that step (speeds, accelerations, timers, frame counters,
animation steps, collision and physics constants), and scale them, through
patches in each game's config, with the original behaviour as the reference
at 60 fps. The renderer and the runtime's timing must keep up with 240 Hz.
It can only start once the games boot and run (after stage 5 above).

Status: Twisted Metal runs its logic at 60 updates per second (the disc caps
it at 20; its config lifts the cap). It measures time in whole 1/60 s steps,
read in about 75 places, and other logic (friction, steering, AI) runs once
per update without using the step, so 240 needs each of those rescaled and
checked against 60. Decision: keep 60 for now and do 240 for all games
together once every game runs.
