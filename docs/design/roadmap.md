# Roadmap

The agreed order of work. Everything goes into the shared runtime, so every
game (Twisted Metal, 2, III, 4 and Small Brawl) gets each feature; widescreen
and the frame-rate work also need changes per game.

1. GPU renderer
   - Stage 1: front end, software renderer, timing, headless mode (done)
   - Stage 2: Vulkan backend (done)
   - Stage 3: DirectX 12 backend
   - Stage 4: window, presentation and settings (SDL3)
   - Further enhancements on both backends (anti-aliasing, texture
     filtering, texture replacement and the like)
2. GTE (3D maths chip) and the wobbly-polygon fix
3. CD access and streaming
4. Controllers
5. Sound (after this, Twisted Metal should be playable)
   - Then MDEC (full-motion video decoding)
6. Widescreen, game by game
7. 240 fps, game by game
8. Mod support (ask what kind of mods first)
9. Online matchmaking (ask what kind of online play, and who hosts the
   server, first)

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
