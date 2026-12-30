# In-game menu implementation plan

> Steps use checkbox (`- [ ]`) syntax for tracking. Executed task by task.

**Goal:** A menu over the running game (Escape, PS/Home, or Start and Select together) to resume, change picture and sound settings live, see the controls, and quit to the launcher, with changes saved back to the launcher.

**Architecture:** A C++ menu module (`src/ingame/`) holds the menu's state and draws it into an RGBA image with the launcher's canvas, fonts and option table, behind a small C API. The window shows that image over the game picture and reports the menu buttons. The game loop (`main_game.c`) opens it, pauses when offline, feeds it buttons, applies each change and writes the changed settings to a file the launcher applies after the game.

**Tech Stack:** C (game loop, window), C++17 (menu, launcher model), SDL3.

**Spec:** `docs/design/2026-12-30-ingame-menu-design.md`

## Global Constraints

- Nothing changes for a player who never opens the menu.
- Menu text: the launcher's option titles, choices and descriptions; other text plain, no dashes.
- Settings shown: `scale`, `anti-aliasing`, `look`, `widescreen`, `filter`, `fullscreen`, `vsync`, `smoothing` (Picture); `volume` (Sound).
- Volume: choices 0% to 100% in tens, values "0".."100", default 100%, flag `--volume`.
- Changes file: one `key=value` line per changed setting, value being the launcher choice's value string.

## Review Focus

- The menu opened with Start and Select: neither button reaches the game while held. (Task 5 test `start_and_select_open_the_menu_and_pause`.)
- An online game keeps running while the menu is open. (Task 2 test `online_says_the_match_keeps_going`, Task 5 runs offline only; online pause is ruled out in code by the `online` flag.)
- A changes file with unknown keys or values: ignored, other lines applied. (Task 6 test `ingame_changes_skip_what_they_do_not_know`.)
- A window resized while the menu is open: the menu is redrawn at the new size. (Task 3 test `the_menu_draws_at_any_size`.)
- Quit chosen by accident: one confirmation before leaving. (Task 2 test `quit_asks_first`.)

---

### Task 1: Volume

**Files:** `src/launcher/model.cpp`, `src/launcher/setting_art.cpp`, `src/platform/window.c/.h`, `src/runtime/main_game.c`, `tools/player/player.cpp`, tests in `tests/launcher/test_launcher.cpp`, `tests/launcher/snapshot.cpp`, `tests/CMakeLists.txt`.

- [ ] Tests: `volume_is_full_unless_chosen` (default value index 10, no args; set to 5 gives `--volume 50`); `player_passes_volume` (`--volume 50`, regex `volume 50%`).
- [ ] Implement: option `volume` in a new Sound group of the Performance tab; `void window_set_volume(int percent)` (SDL audio stream gain, kept for streams opened later); `--volume N` (0-100) in the game program, printing `[nativetm] volume N%` when not 100.

### Task 2: Menu state

**Files:** Create `src/ingame/ingame.h` (C API), `src/ingame/menu.h`, `src/ingame/menu.cpp`, `src/ingame/CMakeLists.txt`; test `tests/ingame/test_ingame_menu.cpp`.

**Interfaces (produces):**
- `class IngameMenu { public: explicit IngameMenu(bool online); void set(const char* key, const char* value); void open(); void close(); bool is_open() const; IngameEvent input(IngameInput in); /* state for drawing */ }`
- `enum class IngameInput { up, down, left, right, confirm, back }`; `struct IngameEvent { enum Kind { none, closed, changed, quit } kind; std::string key, value; }`.
- Pages: main list (Resume, Picture, Sound, Controls, Quit to launcher), each settings page, Controls, Quit confirmation.

- [ ] Tests: `opens_on_resume`; `confirm_on_resume_closes`; `picture_lists_the_launcher_settings` (titles of the eight Picture keys from the launcher's model); `right_changes_a_setting_at_once` (Widescreen off then right gives changed `widescreen`/`on`); `back_goes_up_then_closes`; `quit_asks_first` (confirm on Quit shows the question; confirm again gives quit; back returns); `online_says_the_match_keeps_going` (a line containing "keeps going" only when online); `set_takes_the_current_values`.

### Task 3: Drawing the menu

**Files:** `src/ingame/menu_draw.cpp`; test in `tests/ingame/test_ingame_menu.cpp`, snapshot tool `tests/ingame/ingame_snapshot.cpp`.

**Interfaces:** `void IngameMenu::draw(uint8_t* rgba, int w, int h) const` (premultiplied-free RGBA, alpha 0 where the game shows through untouched).

- [ ] Tests: `the_menu_draws_over_a_dimmed_game` (closed: all alpha 0; open: every pixel alpha > 0, and the selected row brighter than the rest); `the_menu_draws_at_any_size` (640x360 and 2560x1440 both draw, text height grows with the window).
- [ ] Snapshot tool writes PNGs of each page for a look.

### Task 4: Window overlay and menu buttons

**Files:** `src/platform/window.c/.h`; test `tests/gpu/window_overlay.cmake` with the game program's `--overlay-test` (draws a fixed overlay, for the test only).

**Interfaces:** `void window_set_overlay(const uint8_t* rgba, int w, int h)` (NULL clears); `int window_menu_pressed(void)` (Escape or the Home button since the last call); `void window_set_filter(int linear)`; `void window_set_fullscreen(int on)`; `void window_size(int* w, int* h)` (output pixels).

- [ ] Test: offscreen run shows the overlay's colour blended over the game picture in the screenshot, and the rectangle elsewhere.

### Task 5: The game loop

**Files:** `src/runtime/main_game.c`, link `nativetm_ingame` into the player and game targets; tests in `tests/CMakeLists.txt` using the display program and an input script.

- [ ] Tests (offscreen window, software renderer): `start_and_select_open_the_menu_and_pause` (script holds Start and Select at frame 20; `--hash-every 10` hashes stop changing; screenshot differs from one without the menu); `the_menu_changes_a_setting_and_saves_it` (script opens, goes to Picture, moves to Widescreen, presses right, closes; `--settings-out` file holds `widescreen=on`).
- [ ] Implement: open/close on `window_menu_pressed` or Start+Select becoming held together; while open, port 1 gets no buttons, and offline no frames run and sound is paused; menu input from port 1's edges (d-pad, Cross confirm, Circle back) and the keyboard (arrows, Return, Backspace via the pad map); overlay redrawn when the menu changes or the window size changes; changes applied live (renderer remade for `scale`, `anti-aliasing`, `look`); `--settings-out FILE` written at exit with the changed keys.

### Task 6: Back in the launcher

**Files:** `src/launcher/model.cpp/.h` (`void Model::apply_changes(const std::string& text)`), `tools/player/player.cpp` (passes `--settings-out <data>/ingame-settings.txt`, applies and removes it after the game), docs (`docs/building.md`, `docs/status.md`, README controls line).

- [ ] Tests: `ingame_changes_are_applied` and `ingame_changes_skip_what_they_do_not_know` in `test_launcher.cpp`.

### Task 7: Twisted Metal

- [ ] Open the menu in a Twisted Metal match (offscreen, Vulkan), change Look and Resolution, close, and check the screenshot shows the game again at the new settings.
