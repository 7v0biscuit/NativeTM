# Known issues and workarounds

This guide covers the current prerelease. If you're setting up NativeTM for the
first time, start with the [quick start](../README.md#quick-start) and the
[feature overview](../README.md#inside-nativetm).

## Game logic at 60

The **Game logic** setting (Settings, Play, under Response) can make each game work
out what happens 60 times a second instead of its own 20 or 30. Each game comes
with corrections that keep cars, weapons and timers at their original speed, but
the setting is still being tuned:

- **Small Brawl:** at 60, computer cars take a little less armour off you
  than at the original pace (about 17 to 25 a second against 19 to 32).
- **Twisted Metal III:** the two countdowns a fired special starts now keep
  the console's pace at 60. The special's own animation hasn't been checked by
  eye since, so it may still play faster than on the console.
- **Twisted Metal 4:** computer cars move only on the console's own updates, 30
  times a second, so they look less smooth than your own car.
- **Twisted Metal 2:** at 60, Holland's windmills and one value on the Paris
  level still need a closer look, and how long a car takes to come back
  after falling in the water hasn't been compared yet.
- **Twisted Metal III:** at 60, a few values in four arenas change at a
  different rate than at the original pace and haven't been explained yet.
- **Twisted Metal 4:** at 60, a few counters and one pickup value change
  faster than at the original pace; what they do isn't known yet.
- **Small Brawl:** two arenas couldn't be reached by the automatic check,
  so they haven't been checked at 60.
- **All games:** turbo hasn't been checked in Twisted Metal 4 and Small
  Brawl. Pickups have only been
  checked in Twisted Metal 2. Special weapons have been checked in all five
  games, in Twisted Metal only by memory (its test car's special shows
  nothing on screen).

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

## Windows

- **SmartScreen warns about an unrecognised app** the first time. Choose
  *More info*, then *Run anyway*.
- **Direct3D 12** has only been tested on Microsoft's software device. If the
  picture is wrong, try *Vulkan* or *Software* under Settings, Screen.

## Controllers

- **Vibration, button remapping and the stick deadzone** have only been tested
  without a real controller. How strong the shaking feels, and changing a
  binding with a real key or button press, are untested. If a binding goes
  wrong, the last row of the Keyboard or Gamepad page puts the usual ones back.

## Reporting a problem

[Report it on GitHub](https://github.com/7v0biscuit/NativeTM/issues/new/choose)
with your NativeTM version, your system, the game, what you were doing, and
`nativetm.log` from your user data folder:

- Windows: `%APPDATA%\NativeTM`
- Linux: `~/.local/share/NativeTM`

Never attach disc images or files taken from them.
