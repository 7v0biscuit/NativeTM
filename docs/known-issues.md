# Known issues and workarounds

This guide covers the current prerelease. If you're setting up NativeTM for the
first time, start with the [quick start](../README.md#quick-start) and the
[feature overview](../README.md#inside-nativetm).

## Game logic at 60

The **Game logic** setting (Settings, under Response) can make each game work
out what happens 60 times a second instead of its own 20 or 30. Each game comes
with corrections that keep cars, weapons and timers at their original speed, but
the setting is still being tuned:

- **Small Brawl:** computer cars ram and shoot each other more often than at the
  original pace, so they lose armour faster.
- **Twisted Metal 4:** cars turn a little further than at the original pace.
- **All games:** special weapons, pickups, turbo and most arenas haven't been
  checked at 60 yet.

If a game feels wrong, set **Game logic** back to *Original pace*. Online
matches always use the original pace, whatever the setting says.

## Frame smoothing

Frame smoothing draws pictures between the game's own updates. It doesn't speed
the game up or add delay.

- The picture can still jump when a game suddenly swings its own camera.
- A thin dark line can flicker on the road in Twisted Metal III.
- It hasn't been tried on a real high-refresh screen yet.

Set **Frame smoothing** to *Off* to see each game's own pictures only.

## Online

Ranked, friendly matches, friends and messages are experimental. They have been
played between copies of NativeTM on one machine, not yet by real people over
the internet. Both players need the same NativeTM version.

- Online matches use the original game: no mods and no changed numbers. One
  imported vehicle per player is the exception, if both players have the disc it
  comes from.
- In the full-screen view, Small Brawl's HUD keeps its size but is spaced out,
  so the radar shows in two pieces.
- Signing in with Discord or GitHub has only been tried against a stand-in.

[Playing online](help.md#playing-online) · [Running a server](online-server.md)

## Imported vehicles

Vehicles from the other games have driven in short matches in every game. Whole
tournaments with them are untested. Online they have only been tried between
copies on one machine. [Modding guide](modding.md)

## Long play sessions

An automated player has finished every game's one-player tournament, with its
armour topped up and its rivals' cut down. People have played the games much
less, so please report anything that breaks.

## Twisted Metal III builds again on its first launch

Twisted Metal III unpacks some of its code while it runs. The first time
NativeTM finds that code it builds the game again, which takes a minute or two.
This is expected and happens once.

## macOS

- **NativeTM or its compiler won't open.** The download isn't signed. Run
  `xattr -dr com.apple.quarantine` on the unzipped folder once.
- **Vulkan needs MoltenVK** installed. Without it NativeTM uses its software
  renderer.

## Windows

- **SmartScreen warns about an unrecognised app** the first time. Choose
  *More info*, then *Run anyway*.
- **Direct3D 12** has only been tested on Microsoft's software device. If the
  picture is wrong, try *Vulkan* or *Software* under Settings, Screen.

## Reporting a problem

[Report it on GitHub](https://github.com/7v0biscuit/NativeTM/issues/new/choose)
with your NativeTM version, your system, the game, what you were doing, and
`nativetm.log` from your user data folder:

- Windows: `%APPDATA%\NativeTM`
- Linux: `~/.local/share/NativeTM`
- macOS: `~/Library/Application Support/NativeTM`

Never attach disc images or files taken from them.
