# Texture packs

## Why

Players want to replace the games' textures with sharper or redrawn ones,
the cars and arenas included, and share them as packs. Part of the mod
support the owner asked for (replacement assets).

## Approaches

- **Per texture, at draw time (chosen by the owner).** A texture is identified
  when it is drawn, by its pixels and its palette, so palette textures (most
  of the cars and arenas) can be replaced.
- Whole uploads only. Replaces full-colour images as the game loads them.
  Cheap, but it cannot reach palette textures, so not cars or arenas.

## Goals

- Replace any texture the games draw from a texture page, with Vulkan and
  Direct3D 12, at any resolution that is a whole multiple of the original.
- A dump mode that saves every texture the game draws as a PNG, named so the
  edited PNG is picked up as it is.
- Without a pack, drawing is exactly as before.

## Non-goals

- The software renderer (it stays the console's picture).
- Textures the game draws itself at run time (render to texture, movies):
  their pixels change, so they never match a pack.

## What a texture is

The console reads textures from a texture page: 256 x 256 texels in video
memory, stored as 4-bit or 8-bit palette indices or as 15-bit colours. A
texture here is a whole page as it is drawn:

- 4-bit and 8-bit pages: the page's indices together with the palette used.
  The same page drawn with another palette is another texture (another car
  colour, say).
- 15-bit pages: the page's colours.

Its name is a 64-bit hash of the page's video memory, and for palette pages a
64-bit hash of the palette's entries: `<page>-<palette>.png`, or `<page>.png`
for a 15-bit page, both in lowercase hex. A page usually holds several
textures side by side; the image covers the whole page, and a pack author
edits the parts they want and leaves the rest. A page whose pixels changed
(the game loaded something new into part of it) has a new name, and draws as
the original until a pack has that one too.

## Dumping

`--dump-textures DIR` writes each texture the first time it is drawn: the
whole page decoded through its palette, 256 x 256, with transparent texels
(colour 0) fully transparent. The PNG writer is stb_image_write, next to the
stb_image already in `third_party/stb`.

## Packs

A pack is a folder of those PNGs in `mods/<game>/textures/` (the mods folder
the launcher already uses). The folder is listed at start; an image is read
the first time its texture is drawn. An image must be a square of 256 times
1, 2, 4 or 8 pixels. Pixels with alpha below one half are transparent.

## Drawing

The hardware renderers keep the replacements they are using in one texture
array: 32 layers of 1024 x 1024 (smaller images are scaled up when stored),
reused least recently drawn first, so a pack can be any size while graphics
memory stays at 128 MB. Each vertex carries the layer of its texture's
replacement, or none. The draw shader then reads the replacement at the texel
position the console would read (the texture window applied), in place of
the page: with sharp textures the replacement pixel at the console's own
sample point, so a pack of the pages as they are draws exactly as the game
(checked pixel for pixel in a Twisted Metal match); with smooth textures
(Look: Smooth) filtered at the middle of what the pixel covers. Its alpha
decides transparency, and the original texel's top bit still decides
semi-transparency and the mask, so the game's blending is kept.

Hashes are worked out from the front end's copy of video memory and kept per
page and per palette row until something writes over them (an upload, a copy
or a fill), so a frame does not rehash what has not changed.

## Online

Texture packs change only the picture, so they are allowed in online matches.

## Checking

Hardware tests (run on Vulkan here and on Direct3D 12 in the Windows checks):
a sprite from a 4-bit page draws the replacement's colours when the pack has
its name and the console's colours when it does not; the same page with
another palette draws as the original; a transparent replacement pixel leaves
the pixel undrawn. A dump test checks the PNG's name and pixels for a page and
palette loaded by the test. Then Twisted Metal: dump a match, change one
texture, check it shows.

## Left to the builder

The hash function (fast, 64-bit, fixed so names never change between
versions), the order of the file name's parts, and how the layer for a vertex
is looked up within a frame.
