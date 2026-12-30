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
7. Each game running, at its original speed: all five reach matches (done);
   longer play-testing of each is next
8. Low-latency play: late controller reading (done). Predicted in-between
   frames were tried and taken out, because wrong guesses made cars jump
9. Mod support: replacement assets (textures, sounds, music, movies),
   gameplay data changes (vehicles, weapons, levels) and code mods
   - Stats mods: vehicle and weapon numbers in a text file (done for
     all five games)
   - File mods and code mods (done for all five games)
   - The menu's Mods page: every vehicle in 3D with its bio and sounds,
     numbers changed on the spot, models and textures saved as files (done)
   - Vehicles from the other games: any number of them, with their
     look, numbers and the nearest special (done for all five games).
     The computer can pick from every vehicle of every game, and bosses from
     every boss's. They bring their engine sounds, and car select
     shows them (done). Each player can bring one to an online match (done)
   - Vehicles people make themselves
   - Online matches use the original game: no mods and no changed numbers.
     Imported vehicles, with numbers nobody changed, are the one exception
10. Online play
    - Matches in step, own view for each player, ranked 8-player lobbies,
      ratings, progression and leaderboards (done, for all five games)
    - Friends: finding players by name, messages, profile pictures (PNG, JPG
      and GIF) and friendly matches by invitation (done)
    - A server that runs around the clock on its own (done, see
      [online-server.md](../online-server.md))
    - Sharing a lobby by code, and watching matches
11. iPhone and Android ([design](2026-12-29-mobile-design.md))
    - Stage 1: an interpreter on PC that plays all five games from the disc,
      matched picture for picture against the native build
      ([plan](2026-12-29-mobile-stage1-interpreter-plan.md))
    - The Android app, then the iPhone app, with touch controls and
      controller support
    - Native builds made on your PC and installed alongside the app
    - Android and iPhone packages in every release

## Game speed

By default every game's logic runs at its original pace, and the smoothness
comes from drawing more pictures, not from running the game faster.

The Game logic setting can run it 60 times a second instead (done for all five
games, still being tuned). Raising a game's own update limit alone made it play
too fast, because friction, steering, computer drivers, weapons and timers move
a fixed amount per update. Each game has a file of corrections
(`games/<game>/logic.c`) that keeps those at the original speed. Still open:
computer cars in Small Brawl drive a little further and fight a little less,
computer cars in Twisted Metal 4 move only 30 times a second, and specials, pickups and most arenas haven't been
checked at 60. Online matches always use the original pace. Going past 60 is
not planned.
