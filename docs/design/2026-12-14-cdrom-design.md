# CD-ROM access and streaming

Roadmap item 3. Every game in the series loads its levels, movies and music
from the disc while it runs, so none of them gets past the title screen
without it.

## What it does

- The launcher accepts the user's own disc image (`.cue`, raw `.bin` or
  `.iso`) as well as an extracted folder. With an image, the boot executable
  is read straight from the disc and the game can read any sector at run
  time. With only a folder, the drive reports "no disc" and a message says
  that CD reads need the image.
- The CD-ROM controller (registers 0x1F801800-0x1F801803) is emulated as the
  games' own CD library drives it: the index register, parameter and response
  queues, the sector buffer, interrupt flags and enable, and the commands
  below, with responses delivered as CD-ROM interrupts after realistic
  delays measured in CPU cycles.
- DMA channel 3 moves the sector buffer into RAM.
- Streaming: reads continue sector by sector at single (75 sectors a second)
  or double speed, each sector raising a "data ready" interrupt. Sectors of
  streamed XA audio are passed to a hook instead (the sound stage plays
  them), and CD audio playback advances its position and reports it, with
  the audio itself also left to the sound stage.

Commands: Getstat, Setloc, Play, Forward/Backward (position only), ReadN,
MotorOn, Stop, Pause, Init, Mute, Demute, Setfilter, Setmode, Getparam,
GetlocL, GetlocP, SetSession, GetTN, GetTD, SeekL, SeekP, Test (version and
region subcommands), GetID, ReadS, Reset and ReadTOC. Anything else answers
with the controller's "invalid command" error.

## Disc images

The disc reader moves from the recompiler into a shared library
(`src/disc`) used by both the recompiler and the runtime, with a C interface
for the runtime. It learns multi-track cue sheets (one or several FILE
entries, TRACK, INDEX 00/01 and PREGAP), since the games keep their music as
CD audio tracks. An `.iso` (2048-byte sectors) is presented to the
controller as Mode 2 Form 1 sectors with a generated header.

GetID reports a licensed disc of the region named in the disc's licence
text (sector 4): Europe gives SCEE, Japan SCEI, anything else SCEA.

## Approaches

1. Emulate the hardware controller (chosen). The games link Sony's CD
   library into their own code, so the recompiled code already talks to the
   hardware; emulating it exactly as documented makes every game work the
   same way and keeps streaming timing honest.
2. Replace the CD library functions in each game with native file reads.
   Faster, but needs per-game patches for five games and breaks the games'
   own streaming and timing logic.

## Choices left to the builder (my calls)

- The controller only holds one interrupt at a time; later responses and
  sectors wait until the game acknowledges the current one rather than being
  dropped, so no data is lost while the game is busy.
- Delays: first response about 25 000 cycles, second response about 30 000
  (GetID and Init longer), seeks about 100 000 plus the sector time.
- Without a disc the drive reports an open shell and GetID fails with "no
  disc", as the hardware does.

## Testing

All with synthetic disc images built by the tests (data and audio tracks
with known contents): sector reads through the registers and DMA, both sector
sizes, double speed timing, XA sectors going to the hook, GetTN/GetTD/GetID,
multi-file cue sheets, the launcher booting from an image, and the error
responses. No game data is used or committed.

## Not in this project

Playing XA or CD audio (sound stage), decoding movie frames (the MDEC, which
follows the sound stage), and multi-session discs.
