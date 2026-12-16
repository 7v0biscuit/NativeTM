# Controllers and memory cards

Roadmap item 4. Every game needs a controller to get past its menus, and
saving progress needs a memory card.

## What it does

- Two controller ports. Each port can hold a controller that behaves like a
  DualShock: it starts in digital mode (as the original does) and switches
  to analog when the game asks, so the older games that only know the
  digital pad and the later ones that use the sticks both work.
- Input comes from any gamepad SDL3 recognises and from the keyboard, in
  window builds. Defaults:
  - Gamepad: the face buttons by position (bottom Cross, right Circle, left
    Square, top Triangle), shoulders L1/R1, triggers L2/R2, Back is Select,
    Start is Start, stick clicks L3/R3, sticks are the analog sticks.
  - Keyboard (port 1): arrows for the D-pad, Z Cross, X Circle, A Square,
    S Triangle, Q L1, W R1, 1 L2, 2 R2, Enter Start, Right Shift Select.
  - The first gamepad goes to port 1 (shared with the keyboard), the second
    to port 2.
- Two memory card slots, each a 128 KB file next to the game
  (`memcard1.mcd`, `memcard2.mcd` by default, `--memcard1/2 FILE` to choose).
  A missing file is created as a freshly formatted card; writes are saved to
  the file as the game makes them.
- Both ways the games reach controllers are emulated:
  1. The serial port (SIO0, 0x1F801040-0x1F80104F) with the controller and
     memory card protocols, byte by byte, with the acknowledge interrupt
     (IRQ 7) after each byte.
  2. The BIOS pad functions (InitPad, StartPad, StopPad), which fill the
     game's buffers once per frame.
- Both ways the games reach memory cards are emulated: the serial port
  above, and the BIOS memory card functions (added 2026-12-16,
  `src/runtime/bios_card.c`). Those are the sector calls (InitCARD,
  StartCARD, `_card_info`, `_card_load`, `_card_read`, `_card_write`,
  `_new_card`), which answer a few milliseconds later with card events
  (HwCARD for sector reads and writes, SwCARD for `_card_info` and
  `_card_load`: done, error, no card or new card), and files on the "bu"
  device (`bu00:` slot 1, `bu10:` slot 2: open, read, write, lseek, close,
  firstfile, nextfile, rename, erase, format), kept in the console's own
  directory format on the same card files. A card that hasn't been written
  since it went in reports "new card" until the game writes to it, as on the
  console.

## Approaches

1. Emulate the hardware port and the BIOS functions (chosen): the games'
   own pad and card libraries talk to one or the other, so this works for
   all five without per-game changes.
2. Patch each game's input function to read the host's input directly:
   per-game work, and breaks the analog mode switch and memory cards.

## Choices left to the builder (my calls)

- Controller transfers complete instantly with the acknowledge interrupt a
  short time later (about 1 000 cycles), rather than modelling the serial
  baud rate.
- A port with no controller answers nothing (no acknowledge), as the
  hardware does; headless runs have no controllers unless a test provides
  one.
- Button remapping is not in this project; it comes with the settings work.

## Testing

Without game data: the pad protocol (digital read, the analog-mode switch
and an analog read), no controller connected, memory card read, write,
the card's status replies and persistence to the file, a new card being
formatted, the BIOS card calls and their events, files on the card (create,
write across blocks, list with wildcards, read back, rename, erase, format), the BIOS pad buffers updating each frame, and the keyboard and
gamepad mappings as plain functions.

## Not in this project

Rumble (the games here send it but it can follow later), light guns, the
multitap, and the BIOS memory-card file functions (the games use their own
card library over the serial port; if one turns out to need the BIOS
functions they come with it).
