# NativeTM on iPhone and Android

## Why

Players want to play their own Twisted Metal discs on a phone with the same
features as the PC version: the higher frame rates, widescreen, imported
vehicles, mod tools, ranked online and profiles.

## Goals

- One NativeTM app for iPhone and Android that plays all five games from the
  player's own disc image, with no PC needed.
- The same runtime, renderer, sound, online, mods and per-game corrections
  as the PC version, so a game plays the same on a phone as on a PC.
- An optional native build made by NativeTM on the player's PC, installed
  alongside the app, for the best speed.
- Phone controls: on-screen touch buttons and Bluetooth controllers.
- Each GitHub release carries an Android APK and an iPhone app file.

## Non-goals

- Submitting the app to Google Play or the App Store. Packages go on GitHub;
  store listings are the owner's decision later.
- Tablets, TVs and watches as separate targets. Tablets run the phone app.

## Anti-goals

- Any download that contains game code, recompiled or interpreted: the app
  ships only NativeTM's own code and reads the game from the player's disc.
- An interpreter whose output differs from the native build. If the two
  don't match picture for picture, the interpreter is wrong.
- A phone version that quietly drops features. Anything that can't work on a
  phone is listed on the known-issues page.

## Constraints

- iPhone apps can't create and run new machine code, so a game can't be
  compiled on the phone. A native iPhone build has to be compiled and signed
  on a Mac with Xcode, with the player's own Apple account.
- Android apps can't run programs written into their own storage (Android
  10 and later). Loading a library from app storage still works, but Google
  Play forbids loading code from outside the store, so native imports are
  only for the app installed from GitHub.
- The window, input and sound already go through SDL3, which supports both
  systems. The Vulkan renderer runs on Android; on iPhone it runs on Metal
  through MoltenVK. The software renderer works everywhere as a fallback.
- This container can't run either phone system, and the Android NDK isn't
  reachable from here. Phone builds are made on GitHub's machines (Linux for
  Android, macOS for iPhone) and tested on a device by the owner.

## Approaches

1. **Build on the PC and install.** The PC version makes a phone build from
   the recompiled game. True native code, but every phone player needs a PC,
   and every iPhone player needs a Mac.
2. **Interpreter on the phone.** A MIPS interpreter in the app runs the game
   straight from the disc. No PC needed and it works on every phone; slower
   than native, though a modern phone has plenty of headroom for a
   PlayStation game.
3. **Both.** The interpreter by default, with an optional native build from
   the PC installed alongside.

The owner picked 3.

## Design

### The interpreter

A new library, `src/interp`, runs MIPS R3000A code on the same `CPUContext`
and the same runtime calls the generated code uses: `mem_read*`/`mem_write*`,
`rt_syscall`, `rt_break`, the COP0 and GTE calls, `rt_bios_call` and the
rest. It follows the CPU's branch delay slots and load delay slots exactly,
and reads code from emulated RAM, so code the game loads later (Twisted Metal
III's and Small Brawl's overlays) works without capture files.

The interpreter stands in for `recomp_lookup`: the runtime asks it for an
address, and it runs from there until that call returns. The rest of the
runtime doesn't need to know which one it's talking to.

### Corrections and mods under the interpreter

The per-game corrections (`games/<game>/logic.c`) and player code mods stay
C files written for NativeTM. The recompiler gets a mode that builds them for
the interpreter: each correction is registered against its address in a
table, and its `original_` call runs the original routine through the
interpreter. The interpreter checks that table whenever it enters a routine,
so the corrections at 60 updates a second, imports and stats mods all work
the same way as in the native build.

The recompiler's analysis (where routines start and which loops wait on the
hardware) runs on the phone, reading the player's disc, and its results go
to the interpreter as tables. That needs no compiling, only the analysis
the recompiler already does.

### The phone app

An SDL3 app with the launcher adapted to touch: the same pages (games, mods,
online, settings), laid out for a phone screen in portrait and landscape.
The player picks disc images with the system file picker; the app checks
each one against the game configs as the PC version does. In a game, a touch
overlay draws the PlayStation buttons and hides itself when a controller is
connected.

### Native builds from the PC

- **Android:** the PC version compiles the recompiled game into an arm64
  library with its bundled Zig compiler. The library calls into the app's
  runtime and is imported in the app's settings, where it replaces the
  interpreter for that game.
- **iPhone:** on a Mac, NativeTM recompiles the game and sets up an Xcode
  project that builds the app with the game compiled in. The player builds
  and installs it with their own Apple account.

### Releases

The release workflow builds the Android APK on Linux and the iPhone app on
macOS. The APK is signed with a release key kept in the repository's
secrets. The iPhone app is left unsigned, for the player to sign or sideload.

## How it's checked

- On Linux, every game is run through both the interpreter and the native
  build from the same inputs, and the pictures and game state must match
  exactly. The interpreter gets its own tests for each instruction, including
  delay slots, overflow traps and unaligned loads and stores.
- The Android and iPhone builds are made and their unit tests run in CI.
- The owner tests on real devices.

## Order

1. The interpreter on PC, matched against native for all five games.
2. Corrections, imports and mods under the interpreter.
3. The Android app.
4. The iPhone app.
5. Native builds from the PC for both.
6. Release packages.

## Left to the builder

- How the interpreter decodes and dispatches instructions, as long as it
  keeps exact behaviour.
- The touch overlay's look, within the launcher's existing style.
- How the app stores imported native libraries and disc locations.
