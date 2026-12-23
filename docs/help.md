# Help

If your problem isn't here, [report it](https://github.com/7v0biscuit/NativeTM/issues/new/choose) and paste what NativeTM printed in its console window.

## Windows or macOS won't open it

**Windows** may warn about an unrecognised app the first time. Choose **More info**, then **Run anyway**.

**macOS** blocks the download because it isn't signed. Run this once on the unzipped folder:

```bash
xattr -dr com.apple.quarantine NativeTM-folder
```

## Before you play

**Which discs work?** The USA release of each game, as a `.cue`, `.bin` or `.iso` image. The serials are in the [list of games](../README.md#the-games). Nobody here can give you a disc image.

**Is this an emulator?** No. The game's own code is translated to C and compiled for your PC. Only the console's hardware, like its graphics and sound chips, is replaced by code written for NativeTM.

**Why does the first launch take so long?** NativeTM is building your copy of the game. It can't come ready-made, because that would mean handing out the game itself. Twisted Metal III and Small Brawl may build a few times on the first run, as they unpack more code while they play.

**Why is a console window open?** It shows progress while a game is built, and any errors. It closes with the game.

## While you play

**The car won't move in Twisted Metal.** Accelerate with Up on the D-pad. Cross doesn't do it; that's how the original controls work.

**Does it make the games faster?** No, they run at their original speed. Only the picture is smoother. If a fast turn or an explosion looks slightly off, turn **Frame smoothing** off under Settings.

**Which renderer should I use?** The automatic choice is fine. Vulkan has had the most testing. Direct3D 12 hasn't been tried on many real graphics cards yet. On a Mac, Vulkan needs MoltenVK, and without it NativeTM draws in software.

**The game stopped with `no recompiled function at XXXXXXXX`.** It reached code NativeTM didn't find. Please report it with that number. If you build NativeTM yourself, you can [add the address](building.md#current-state) and carry on.

**The picture isn't smooth.** Lower **Resolution** or **Pictures a second** under Settings. When your PC can't draw every picture, NativeTM leaves some out so the game keeps its speed.

**It says my disc has another release.** NativeTM's settings are made for one release of each game (for example Rev 1 of Twisted Metal III and 4). Another release still plays, but without vehicle imports, stats mods or online play, and it hasn't been tested.

**My memory card was damaged.** NativeTM copies a card before the first save of each session. If a card file is cut short, it goes back to that copy and keeps the damaged file next to it, ending in `.damaged`.

**Where are the messages NativeTM prints?** On Windows, when you start it with a double click, they go to `nativetm.log` in the folder below. Please attach it when you report a problem.

**A game won't build.** `build.log` in the game's folder says why. Press Esc or Back to stop a build; what is already built is kept.

**The game acts strangely after an update.** Use **Rebuild** in Settings, or start NativeTM with `--rebuild`.

## Playing online

**What do I need for ranked?** An account, and the disc of at least one of the games. A lobby starts with 4 to 8 players. Twisted Metal III and Small Brawl run through their levels once before your first match, which can take a good while.

**I lost my password.** Choose **Forgot your password?** and enter the recovery code you got when you signed up.

**It can't reach the server.** The server may be off. Nothing on your side needs setting up, so try again later.

## Where your files are

Saves, settings, mods and built games are kept apart from the download, so you can replace or delete that folder safely.

| System | Folder |
| --- | --- |
| Windows | `%APPDATA%\NativeTM` |
| Linux | `~/.local/share/NativeTM` |
| macOS | `~/Library/Application Support/NativeTM` |

## From the command line

Give NativeTM a disc image and it skips the menu. Options go before the image:

```bash
NativeTM --scale 4 --widescreen on "your disc.cue"
```

[Every option is listed here](building.md#options).
