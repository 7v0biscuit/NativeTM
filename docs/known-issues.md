# Known issues and workarounds

This guide covers the current prerelease. If you're setting up NativeTM for the
first time, start with the [quick start](../README.md#quick-start) and the
[feature overview](../README.md#inside-nativetm).

## Game logic at 60

The **Game logic** setting (Settings, under Response) can make each game work
out what happens 60 times a second instead of its own 20 or 30. Each game comes
with corrections that keep cars, weapons and timers at their original speed, but
the setting is still being tuned:

- **Small Brawl:** computer cars drive a little further and fight each other a
  little less than at the original pace.
- **Twisted Metal 2:** computer cars hit you much less often at 60. Over the
  same eight test fights you lost 43 armor at 60 and 151 at the original
  pace. They hold their fire just as long, but have you in their sights about
  half as often, because part of their thinking runs three times as often at
  60. That part shares a routine with their movement, which is already right,
  so the fix has to be narrower than slowing the whole routine down.
- **Twisted Metal III:** a special weapon's own animation (the fire on a
  fired special, for example) plays about twice as fast at 60. Where it goes
  and the damage it does are unchanged.
- **Twisted Metal 4:** computer cars move only on the console's own updates, 30
  times a second, so they look less smooth than your own car.
- **All games:** special weapons, pickups and most arenas haven't been
  checked at 60 yet, nor turbo in Twisted Metal, Twisted Metal 4 and Small Brawl.

If a game feels wrong, set **Game logic** back to *Original pace*. Online
matches always use the original pace, whatever the setting says.

## Twisted Metal III road line

A thin dark line can flicker on the road in Twisted Metal III.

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
