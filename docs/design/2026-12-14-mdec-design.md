# MDEC (movie decoder) design

## Why

All five games play full-motion video (intros, character endings) from STR
files on the disc. The CD side already streams those sectors; the pictures
come out of the console's MDEC, a decoder that turns compressed macroblocks
into pixels. Without it, every movie is a blank screen and some games wait
on the decoder forever.

## What it does

- Registers at 0x1F801820 (command/data in, data out) and 0x1F801824
  (control in, status out), with DMA channel 0 feeding it and channel 1
  reading the pixels back.
- Commands: decode macroblocks (4-, 8-, 15- and 24-bit output, signed or
  unsigned, the 15-bit "bit 15" flag), set the quantisation tables
  (luminance, optionally colour) and set the IDCT scale table.
- Decoding: run-length codes with the quantiser, the zigzag order, the
  special uncompressed-coefficient mode (quantiser 0), the two-pass integer
  IDCT driven by the game's scale table, and the YUV to RGB conversion.
  Colour macroblocks are 16×16 pixels (Cr, Cb, then four Y blocks);
  monochrome ones are single 8×8 Y blocks.

## Approach

The decoder runs as soon as a decode command has all its input words, and
puts the whole result in an output queue that the game then reads by DMA
or the data register. Real hardware decodes while the data streams, but
games only ever see the finished words, and the runtime runs DMA to
completion anyway, so the outcome is the same and far simpler.

The alternative, decoding block by block in step with the DMA, only matters
for timing that a recompiled game doesn't observe. Not worth it.

## Not in this project

- Upscaling or filtering movies: movies are drawn to VRAM as 24-bit or
  15-bit images by the game itself and shown at 1×, as today.

## Testing

Synthetic macroblocks with known coefficients, checked through the
registers and through DMA: flat colour from a DC-only block, every output
format, signed and unsigned, the status register and reset.
