# Building NativeTM

NativeTM never ships game data. You need your own copy of the game, and every
step that touches it runs on your machine. The `extracted/` and `generated/`
folders are ignored by git, and CI fails if a disc image or game executable is
ever committed.

Most players don't need this guide: the **NativeTM player** in each release
does all of it for you (download, run `NativeTM`, pick your disc image). The
player recompiles the game and compiles it into a plugin with the Zig compiler
packaged next to it, caches the result in your user data folder, and loads it.
`NativeTM --rebuild` builds it again and `NativeTM --self-test` checks the
packaged compiler works. Started without a disc image, the player opens its
menu (see [The menu](#the-menu)); `--headless` starts the last disc played
instead. Set `NATIVETM_CC` to use a different compiler (`zig`,
`clang` or `gcc`). This guide is for building NativeTM itself from source.

### The menu

The menu follows the XMB layout: categories along the top (Games, Settings,
Mods, Saves, Online, System) and their items in a column below. Arrow keys, the
D-pad or the left stick move; Enter, Space, Cross or Start choose; Esc,
Backspace, Circle or a right click go back. The mouse points and clicks, and
the wheel scrolls. F11 or Alt+Enter switches full screen.

**Online** makes an account with a name and a password or signs in with Discord or GitHub, shows your profile, finds a ranked
match and opens the Level and Ranked leaderboards, which anyone can view.
**Find a ranked match** gets every game you added a disc for ready, joins the
queue and shows the lobby, bracket and each match's draw as they come; each
match opens the game window, and Back leaves the lobby. Builds without the NativeTM server set up show
"Online isn't available in this build". The menu runs the online commands
below as copies of NativeTM and shows what they print.

Settings are kept in `launcher.ini` in your user data folder, with the disc
image each game was added with (`disc.tm2=...`). They are passed to the game
as the options listed below; options given on the command line win over them.
The menu draws itself on the CPU, spread over every core;
`NATIVETM_LAUNCHER_THREADS` sets how many threads it uses. "Background motion"
under Settings turns its animations down.
To answer keys quickly, the menu waits after each refresh and reads input just
before the next one is due, leaving only the time a frame takes to draw.
`NATIVETM_MENU_PACING=0` turns this off, and `NATIVETM_MENU_LATENCY=1` prints
every two seconds how long frames take to draw and how long input waits
before the frame that shows it goes to the screen.

### Updates

A downloaded NativeTM checks GitHub for a newer release each time its menu
opens, using `curl` (built into Windows 10 and later and most Linux
systems). When one is out, **Update to vX** appears at the top of System: it
downloads that release's zip for your system, checks its size and SHA-256
against what GitHub lists, unpacks it and copies its files over your copy,
then restarts. Files it replaces are set aside as `<name>.old` and deleted on
the next start (Windows lets a running program be renamed but not deleted).
Anything else in the folder, and everything in your user data folder, is left
alone; games rebuild themselves if the new version needs it.

The **Updates** setting under System chooses *Ask first* (the default),
*Install automatically* or *Off*. From the command line, `NativeTM
--check-update` says whether a newer release is out and `NativeTM --update`
installs it. `NATIVETM_NO_UPDATES=1` turns the check off. Copies built from
source report their version as `dev` and never update themselves; the release
workflow sets the version with `-DNATIVETM_VERSION=v0.2`.

### Code a game unpacks while it runs

Some games (Twisted Metal III among them) keep part of their code packed and
unpack it into RAM at run time, where the recompiler cannot see it. When the
game first jumps into such code, the runtime saves that block of RAM
(`ovl_<address>.bin`) to the folder named by `NATIVETM_CAPTURE_DIR` and exits
with status 75. The player does this for you: it recompiles the captured
blocks alongside the main program and starts the game again, and it keeps the
blocks in your user data folder. Each recompiled function first checks that
the code in RAM still matches what it was built from, because a game can load
different code at the same address. Captured blocks are the game's own code:
they stay on your machine and git ignores them.

By hand, pass the folder to the recompiler:
`nativetm-recomp recompile games/tm3/config.toml --captures captures/tm3`.

### Code in files on the disc

Small Brawl keeps its menus and each level's code in separate files, which take
turns at the same place in RAM. When a file is loaded as it is, without being
unpacked, its game's config can name it and where it goes, and it is recompiled
with the main program:

```toml
[overlays]
files = ["0x80165F68 BIN/SHELLCD.BIN", "0x801A2CA8 BIN/BALLEYCD.BIN"]
```

Functions are found from the calls, jump tables and addresses in the main
program and in every file listed.

### Code a game links itself

Twisted Metal 4 keeps most of its code in modules inside its data files and
puts each wherever there is room. A module lists the words that hold addresses,
so it can be recompiled ahead of time for any place. A game's config says where
to look:

```toml
[modules]
files = "DATA/*.MR"             # data files with *.mod values
names = "DATA/MAIN.MR:os"       # the main program's functions, by name
placed = 0x800110F8             # called with a0 = where a module now is
link = 0x80011554               # links one module file (a3)
waiting = 0x80056F24            # the functions to start afterwards: a pointer
waiting_count = 0x80056F28      # to the list, and its length
```

Each module becomes a `unit_<name>` folder of code. The names the game gives
its own functions are put above them as comments.

## Requirements

- CMake 3.16 or newer
- A C11/C++17 compiler: GCC, Clang, or Visual Studio 2019+
- Python 3 (only for the repository checks in the test suite)
- For the Vulkan renderer: a Git connection at configure time (CMake fetches
  the Vulkan headers, volk and, if `glslangValidator` is not installed,
  glslang). No Vulkan SDK is needed. Turn it off with `-DNATIVETM_VULKAN=OFF`.
  To run the Vulkan tests without a graphics card on Linux, install Mesa's
  software driver (`mesa-vulkan-drivers`).
- For the window: a Git connection at configure time (CMake fetches SDL3
  and builds it into the game). On Linux, install the X11 and/or Wayland
  development packages first (for example `libx11-dev libxext-dev
  libxcursor-dev libxi-dev libxrandr-dev libxfixes-dev libxss-dev`), or the
  window cannot open. With Vulkan and Direct3D 12 the window draws on the
  renderer's own graphics device, so pictures never leave the card; set
  `NATIVETM_NO_SHARING=1` to send them through memory instead, which helps to
  tell where a wrong picture comes from.
  Turn it off with `-DNATIVETM_WINDOW=OFF`; games then
  need `--headless`.
- For the Direct3D 12 renderer (Windows only): nothing beyond Visual Studio's
  Windows SDK, which provides `fxc.exe` for the shaders. Turn it off with
  `-DNATIVETM_D3D12=OFF`. Set `NATIVETM_D3D12_WARP=1` to let it use
  Microsoft's software device (WARP) when there is no graphics card; the
  tests do this in CI.

## 1. Build the tools

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build
```

This builds `nativetm-recomp` (in `build/tools/recomp/`) and runs the tests. The
tests use small synthetic MIPS programs, so they need no game files.

## Supported games

| Game | Folder name (`<game>`) | Config | Executable |
|------|------------------------|--------|------------|
| Twisted Metal | `tm1` | `games/tm1/config.toml` | `nativetm-tm1` |
| Twisted Metal 2 | `tm2` | `games/tm2/config.toml` | `nativetm-tm2` |
| Twisted Metal III | `tm3` | `games/tm3/config.toml` | `nativetm-tm3` |
| Twisted Metal 4 | `tm4` | `games/tm4/config.toml` | `nativetm-tm4` |
| Twisted Metal: Small Brawl | `smallbrawl` | `games/smallbrawl/config.toml` | `nativetm-smallbrawl` |

The steps below use Twisted Metal (`tm1`). For another game, swap in its folder
name everywhere.

## 2. Extract your disc

Point the extractor at your disc image. It accepts a `.cue` (with its `.bin`), a
raw `.bin`, or a 2048-byte `.iso`:

```bash
build/tools/recomp/nativetm-recomp extract "path/to/Twisted Metal.cue" extracted/tm1
```

It copies every file on the disc into `extracted/tm1` and prints the boot
executable named in `SYSTEM.CNF`. Streamed video and audio files (Mode 2 Form 2)
are written as raw 2352-byte sectors and listed in the output.

## 3. Recompile

```bash
build/tools/recomp/nativetm-recomp recompile games/tm1/config.toml
```

This reads the boot executable, finds its functions, and writes C code to
`generated/tm1`. Settings live in `games/tm1/config.toml`. The code is readable C,
one function per original function. To change one, see
[code mods](modding.md) and add `--mods <dir>` to this command.

## 4. Build the game

Run CMake again so it picks up the generated code, then build:

```bash
cmake -B build
cmake --build build --parallel --target nativetm-tm1
build/games/tm1/nativetm-tm1 "path/to/Twisted Metal.cue"
```

Run it from your disc image (`.cue`, raw `.bin` or `.iso`): the game reads
its levels, music and movies from the disc while it plays. Pointing it at the
extracted folder instead (`nativetm-tm1 extracted/tm1`) still starts the
game, but its CD reads then find no disc. The disc image stays on your
machine; never add it to the repository.

### Options

The launcher sets most of these for you. Its **Look** setting is the three
picture options together: *Modern* leaves `--true-colour`,
`--precise-vertices` and `--true-textures` at their defaults, *Smooth* adds
`--smooth-textures on`, and *PlayStation* turns the first three off. `--frame-limit` and `--cpu-speed` are no
longer in the launcher and are here for testing only.

| Option | Meaning |
|--------|---------|
| `--renderer dx12` / `vulkan` / `software` | Which renderer draws the game. Without it, the first that works of Direct3D 12 (Windows only), Vulkan and software is used. Asking for one the machine lacks exits with "Direct3D 12 is not available on this machine" or "Vulkan is not available on this machine". |
| `--scale 1`–`8` | Internal resolution as a multiple of the console's (default 4). Direct3D 12 and Vulkan. |
| `--true-colour on` / `off` | Keep full 8-bit colour instead of the console's 5 bits per channel (default: on above 1×). Direct3D 12 and Vulkan. |
| `--precise-vertices on` / `off` | Draw 3D vertices at the 3D maths chip's unrounded positions instead of whole pixels, which stops polygons wobbling as they move (default: on for Direct3D 12 and Vulkan above 1×; the software renderer always uses whole pixels). |
| `--true-textures on` / `off` | Draw textures in perspective, so they lie flat on roads, walls and cars instead of bending and swimming as the camera moves (default: on, with every renderer). |
| `--smooth-textures on` / `off` | Blend the four nearest texels where a texture is stretched, instead of showing square texels as the console did (default off). Transparent texels are left out of the blend, so edges stay clean. Direct3D 12 and Vulkan. |
| `--anti-aliasing on` / `off` | Smooth jagged edges (default off): the game is drawn at twice `--scale` and each pixel shown is the average of a 2×2 block. Works with `--scale` 4 or less. Direct3D 12 and Vulkan. |
| `--volume N` | Sound volume, 0 to 100 (default 100). |
| `--keys TEXT` | Keys for the controller's buttons, as `cross=29 circle=27`: each button by its input script name, each key by its USB scancode (-1 for none). Buttons not listed keep their usual key. The launcher's Keyboard page writes this for you. |
| `--pad-buttons TEXT` | Pad inputs for the buttons, the same way: 0 to 14 in SDL's gamepad button order (the Home button can't be used), 15 and 16 for the left and right triggers. The launcher's Gamepad page writes this for you. |
| `--deadzone N` | Ignore stick movement within N% of the centre, for a controller that drifts (default 0, at most 50). Past it the stick is stretched so full tilt is still full tilt, in the same direction. |
| `--music N` | The disc's own audio, 0 to 100 (default 100): the CD music tracks and streamed XA audio, which carry the music and the film scenes. Only what you hear changes; the game reads the same samples. |
| `--effects N` | Everything the sound chip's voices play, 0 to 100 (default 100): engines, weapons, explosions, voices. |
| `--vibration on` / `off` | Let the game shake your controllers, as a DualShock did (default on). Twisted Metal III, 4 and Small Brawl use it. |
| `--settings-out FILE` | Write the settings changed in the in-game menu to FILE, one `key=value` line each, when the game ends. The player passes this and the launcher keeps the changes. |
| `--texture-pack DIR` | Draw the PNGs in DIR in place of the textures they are named for (Direct3D 12 and Vulkan). The player adds `mods/<game>/textures/` by itself. See [texture packs](modding.md#texture-packs). |
| `--dump-textures DIR` | Save each texture the first time it is drawn, as a PNG named for texture packs. |
| `--game-logic original` / `60` | Run the game's logic at its own pace or 60 times a second, for games that come with the corrections for it in a `[logic]` file (all five games). 60 is the most the games can do: Twisted Metal, 2 and Small Brawl count time in whole 60ths of a second. Online matches always use the original pace. |
| `--smoothing blend` / `off` | Frame blending (default `off`). On a screen faster than the game, the pictures between the game's own updates blend its last two frames: each shape is drawn part way between where it was and where it is. Only places the game really drew are shown, one game update late. The game itself runs exactly as without it. Window only. |
| `--refresh-rate HZ` | How many pictures a second frame blending makes (30 to 500). Without it, as many as the screen shows, up to 240. They are evenly spaced at any rate, including 144 and 165. |
| `--memcard1 FILE` / `--memcard2 FILE` | Memory card files for the two slots (default `memcard1.mcd` and `memcard2.mcd` in the current folder; created and formatted if missing; `none` leaves a slot empty). |
| `--headless` | No window: for tests and servers. Without it the game opens a window (SDL3) showing the picture at 4:3, scaled to fit. |
| `--fullscreen` | Open the window full screen. |
| `--filter nearest` / `bilinear` | How the picture is scaled to the window (default nearest: sharp pixels). |
| `--screenshot FILE` | Save what the window shows as a BMP when the run stops. |
| `--frames N` | Stop after N frames. |
| `--dump DIR` | Save each frame as `DIR/frame_0001.bmp`, ... at the console's resolution. |
| `--dump-every N` | With `--dump` or `--dump-ram`, save only every Nth frame, for long runs. |
| `--own-view 1` / `2` | Show only that controller's view, full screen, while the game's split view is up (see `[online]` below). Online play always does this, for your own controller. |
| `--dump-ram DIR` | Save main RAM (2 MB) as `DIR/ram_0001.bin`, ... For finding where a game keeps things, such as its `[result]`. |
| `--frame-limit on` / `off` | In a window, run at the console's 60 frames a second (default on). `off` runs as fast as the computer can. |
| `--online-vehicles on` / `off` | Let both players bring an imported vehicle to an online match (default on, through NativeTM only). Off for one is off for both. |
| `--stats FILE` | Vehicle and weapon numbers to change ([stats mods](modding.md)). A missing file is written with the game's own numbers. Off in online matches. |
| `--late-input on` / `off` | Low-latency input (default on). After each picture is shown, NativeTM waits and reads the controllers as late as it safely can, so the game's next frame finishes just before it is due. It learns how long the game's frames take as it runs. That cuts the time from a press to the picture from about 17 ms to about 7 ms at 60 Hz. When a window closes, NativeTM prints how evenly pictures were shown and whether the sound ran dry. Needs the frame limit on, and is skipped in online matches and with `--input`. |
| `--vsync on` / `off` | Show each picture as the screen starts a new one, so that none is torn in two (default off). |
| `--input FILE` | Press buttons from a script instead of a controller, for unattended runs. Each line is `FRAME [p2] BUTTON...` (or `none`); the buttons stay held until that port's next line. Buttons: `up down left right cross circle square triangle start select l1 l2 r1 r2 l3 r3`. |
| `--widescreen on` / `off` | Show the 3D view at 16:9 (default off). The game's 3D is projected 3/4 as wide and the window shows the picture at 16:9, so you see more to the sides. What the game draws flat (menus, HUD) keeps its proportions, in the middle 4:3 of the screen. |
| `--cpu-speed 1`–`8` | Run the game's code as if the CPU were N times the console's (default 4, or the game's own `[runtime] cpu_speed`, or 8 at `--game-logic 60`), so busy scenes keep up. Loops that only wait keep the console's timing. |
| `--dump-audio FILE` | Save everything the game played (44100 Hz stereo, 16-bit) as a WAV file. |
| `--net-host [PORT]` | Play online as controller 1, waiting for the other player on UDP `PORT` (default 47631). |
| `--net-join HOST:PORT` | Play online as controller 2 against a host. |
| `--net-delay 0`–`8` | Online input delay in frames (default 2). Both players must use the same value. |

### Playing online from the command line

Two copies of the same game, one on each PC, play one match in step: each
side sends its controller input to the other, and every 60 frames they
compare a fingerprint of the game's memory. Both players need the same disc
and the same NativeTM version.

On the first PC (the host, controller 1), with UDP port 47631 open or
forwarded to it:

```
nativetm-tm1 --net-host "Twisted Metal (USA).cue"
```

On the second PC (controller 2):

```
nativetm-tm1 --net-join HOST-ADDRESS:47631 "Twisted Metal (USA).cue"
```

Online, both games use fresh memory cards (deleted afterwards), the game's
own CPU speed and widescreen off, whatever the options say, so both run
exactly alike. A match ends with exit code 76 if the two games go out of
step, and 77 if the other player stops answering for 5 seconds (or never
answers when joining).

### Ranked play

`NativeTM --ranked ["disc.cue" ...]` (the discs added in the menu when none are
given) signs in with the saved sign-in (see `--sign-in`), joins the ranked
queue on the NativeTM server and plays a whole lobby: up to 8 players in a
single-elimination bracket seeded by rating, one match at a time.

**Nobody chooses the game or the level.** For every match the server draws one
of the games both players have the disc of, then one of its levels. NativeTM
goes through that game's menus by itself on both PCs, as fast as it can, and
hands over the controllers only to pick cars (30 seconds each, then the car
shown is taken) and to play. Start does nothing in a ranked match, so it can't
be paused or left through the game's menu. A match that is replayed keeps its
game and level.

Each match runs a fresh copy of the game from boot, and its controller input
goes through the server to the opponent. The result comes from the game's
`[result]` reader and counts only when both players' games agree; a match
whose results disagree is replayed once, then doesn't count. A player who
leaves loses the match they are in. When the lobby ends, the standings are
printed and NativeTM exits.

Twisted Metal III unpacks some of its code while it runs. So that converting it
never stops a match, NativeTM runs through that game's levels once before its
first ranked queue, which takes a while; later queues start at once.

A game's config says how to get to its levels, under `[ranked]`:

```toml
[ranked]
levels = "Warehouse, Freeway, -, Arena"   # in the game's order; "-" is a locked one
menu = "until u8 0x8018EFCC == 255, down, cross, right xlevel, cross, players left right cross until u8 0x8018E828 == 1"
unpacks = "yes"                           # code turns up as the game runs
```

`src/runtime/menu_script.h` lists the steps. Wait for a value in the game's
memory that marks the screen (`until`) rather than for a number of frames
where you can: how long the menus take depends on things like the disc's
music, and a press that comes too early lands on the wrong screen. To try
one without going online:
`--menu "STEPS" --level N` (from 0), and `--menu-check 300` to let it take any
cars and stop after 300 frames in the match.
The check also says so when the level runs but `[result]` doesn't see the
match, which would leave a ranked match without a winner. Run it on every level
after changing `[result]`.

`--leaderboard ranked` prints the ranked board for the current season: players placed after 10 ranked matches, by rating, 20 a page
(`--page N`; `--season N` for a past season's final board; `ranked:GAME` for
the boards from when each game had its own queue). `--leaderboard
level` lists everyone by XP. `--profile NAME` shows anyone's profile;
`--profile` alone shows your own. Neither needs signing in.

The NativeTM download runs `--sign-up`, `--recover`, `--sign-in`, `--sign-out`, `--profile`,
`--profile-set` and `--leaderboard` without a disc, and keeps the sign-in in
an `online` folder in your user data folder unless `--online-data DIR` says
otherwise.

Seasons start on 1 January, 1 April, 1 July and 1 October (UTC). When one
ends, every placed player gets a badge for the best tier they reached, and
ratings move halfway back to 1000.

## Current state

The toolchain is complete: extraction, recompilation, and a runtime the
generated code links against. The runtime emulates the console hardware the
games use: the GPU (drawn through Direct3D 12, Vulkan or in software), the
GTE (3D maths), the CD-ROM drive (data, XA streaming and CD audio), the
controllers and memory cards, the sound chip and the movie decoder. Sound plays
through your default audio device when the game has a window; `--dump-audio`
also saves it.

**Twisted Metal** is playable from your own disc: it boots through the menus
into matches with sound and controllers, on all three renderers, with its
game logic at its original pace (at most 20 updates a second, as on the console).
**Twisted Metal 2** plays its intro movie and reaches matches from your own
disc. Twisted Metal III, 4 and Small Brawl also reach matches, in early
testing. Expect a game that isn't there yet to
stop at the first thing it needs that is missing; the runtime logs what that is.

When the runtime reports `no recompiled function at XXXXXXXX`, the game called
code the recompiler could not find on its own (usually a function only reached
through a pointer). Add that address to `entries` in the game's
`games/<game>/config.toml` and recompile.

`NATIVETM_TRACE_CD=1` prints every command the game sends the CD drive,
which helps when a game waits forever on a read. `NATIVETM_TRACE_PAD=1`
does the same for the controller and memory card ports: every byte
exchanged, control register writes, and status reads (repeats shown once). `NATIVETM_TRACE_BIOS=1` prints every BIOS call with its arguments, result
and the address it came from.

Game configs can also replace individual instructions before recompiling,
under `[patches]`, as `code = [address, replacement word, ...]`.

A game whose code needs more speed than the default 4× to keep up with the
hardware can set its own default under `[runtime]`, as `cpu_speed = 8`.
`--cpu-speed` on the command line still overrides it.

Ranked play needs to know who won each match, so a game's config says where
the game keeps that in memory, under `[result]`:

```toml
[result]
over = "u8 0x801F0000 == 1"   # the match has ended when this value matches
winner = "u8 0x801F0001"      # 1 = controller 1 won, 2 = controller 2
```

A game that keeps no single winner value can give one condition per
controller instead of `winner`. `over` is then true for as long as a match is
on. Controller N won when its condition holds and the other's doesn't (both at
once is no result), and nothing counts until both have been false in that
match, so a car that is still loading hasn't lost:

```toml
[result]
over = "u8 0x8018EBF0 == 1"       # Twisted Metal: in a battle
winner_1 = "s16 0x801A1DB8 <= 0"   # controller 2's car health
winner_2 = "s16 0x801A1914 <= 0"   # controller 1's car health
```

Values can be `u8`, `u16` or `u32`, or signed as `s8`, `s16` or `s32`, at an
address in main RAM. A condition compares with `==`, `!=`, `<`, `<=`, `>` or
`>=`; only signed sizes take negative values. Twisted Metal 2, for example,
ends a match when a car's health drops to zero or below:

```toml
[result]
over = "u8 0x8017EBF8 == 3"        # in a match
winner_1 = "s16 0x80188514 <= 0"   # controller 2's car health
winner_2 = "s16 0x80187D00 <= 0"   # controller 1's car health
```

Twisted Metal III keeps a pointer to each controller's car that is null
until the cars exist and goes null again the frame a car is destroyed:

```toml
[result]
over = "u32 0x800D2D40 == 3"       # in a two-player Deathmatch
winner_1 = "u32 0x800D1CBC == 0"   # controller 2's car destroyed
winner_2 = "u32 0x800D1C50 == 0"   # controller 1's car destroyed
```

A result counts once the same winner has been read three frames in a row, so
a value the game sets a frame later than another doesn't read as a result.
The launcher prints `[nativetm] result: controller N won` the first time it
sees one.
A game needs both `[result]` and `[ranked]` for ranked play.

Online, each player sees only their own view, full screen. A game's config
says how its two-player mode splits the screen, under `[online]`:

```toml
[online]
split = "top-bottom"               # or "left-right"; controller 1 top or left
split_when = "u8 0x8018EBF0 == 1" # Twisted Metal: the split view is up
```

While that value matches, the 3D maths chip squashes each view to half its
height (both PCs, so they stay in step), and each PC shows only its own half,
stretched back to the full picture. The split view comes up once that value
has matched for 10 frames in a row and goes away after it has stopped matching
for 60, so a value that flickers (memory the game hasn't filled yet at boot, a
car being replaced after it's destroyed) never flips the picture. A game
without `[online]` shows the whole picture online. For a game that splits the
other way on some levels, `split_other_when` is the condition for those.

To find these for a game, save RAM with `--dump-ram` through a match that ends
each way (`--input` scripts make the runs repeatable) and compare: look for a
value that changes only when the result screen appears, and values that differ
between the two endings and stay put during play.

## Adding another game

Each game needs a folder under `games/` with a `config.toml` (copy one and change
the folder names in it) and a one-line `CMakeLists.txt` calling
`nativetm_add_game(<game> "<title>")`, plus an `add_subdirectory` line in the
top-level `CMakeLists.txt`.

### Controls

Any gamepad SDL recognises works; the first goes to port 1 and the second to
port 2. Buttons are matched by position: bottom Cross, right Circle, left
Square, top Triangle; shoulders L1/R1, triggers L2/R2, Back is Select, stick
clicks are L3/R3, and the sticks are the analog sticks (for games that switch
the controller to analog).

The keyboard drives port 1 as well: arrow keys for the D-pad, Z Cross,
X Circle, A Square, S Triangle, Q L1, W R1, 1 L2, 2 R2, Enter Start and
Right Shift Select.
