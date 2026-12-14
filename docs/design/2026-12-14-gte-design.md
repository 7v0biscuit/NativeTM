# GTE (3D maths chip) and the wobble fix: design and plan

## Intent

The PlayStation's GTE (coprocessor 2) turns 3D model coordinates into screen
positions, lights vertices and averages depths for the ordering tables. All
Twisted Metal games use it for every 3D object, so without it nothing in 3D
appears in the right place. Today the runtime keeps its registers as plain
storage and logs each command once (`src/runtime/cop.c`).

The wobble fix is the second half: the console snaps every projected vertex
to a whole pixel, which makes polygons shake and textures swim. At higher
resolutions that is the most visible flaw left.

## Goals

- Every GTE command and register behaves as the hardware does, including its
  fixed-point rounding, saturation, the FLAG register and the division
  table, so game logic that depends on GTE results (collision, culling,
  ordering) is unchanged.
- An optional precise-vertex mode (`--precise-vertices on|off`, default on
  above 1x) that keeps sub-pixel screen positions for vertices the GTE
  projected and gives them to the renderers instead of the rounded ones. The
  game itself still sees the rounded values, so logic is unaffected.

## Non-goals

- Perspective-correct texturing (needs per-vertex depth through the
  renderers; possible later on top of the same tracking).
- Cycle timing of GTE commands.

## Approach

The GTE is a runtime module, `src/gte/` (C), operating on the
`gte_data`/`gte_ctrl` registers the recompiled code already passes through
`rt_mfc2`, `rt_mtc2`, `rt_cfc2`, `rt_ctc2` and `rt_gte_command`. Written from
the public hardware documentation of the chip; no emulator code is used.

Precise vertices: when the GTE pushes a screen position it also records the
unrounded position. When the game stores SXY0-2 to memory (SWC2) the runtime
remembers the precise value for that RAM address; any other write to the
address forgets it. When the GPU front end reads a vertex word from RAM (DMA
or a GP0 write sourced from RAM) whose value still matches, the renderer gets
the precise position. The software renderer keeps using whole pixels.

## Tasks

1. Registers: read/write quirks (sign/zero extension, SXYP push, IRGB/ORGB,
   LZCS/LZCR, FLAG summary bit). Tests per quirk.
2. Arithmetic core and the perspective commands: RTPS, RTPT, NCLIP, AVSZ3,
   AVSZ4, the division (UNR table), MAC/IR/colour/SZ/SX/SY saturation flags.
   Tests with hand-worked values.
3. Matrix and colour commands: MVMVA (all mx/v/cv, including the far-colour
   quirk), SQR, OP, GPF, GPL, NCS, NCT, NCCS, NCCT, NCDS, NCDT, CC, CDP,
   DPCS, DPCT, INTPL, DCPL.
4. Precise vertices: tracking through SWC2 and memory writes, the GPU
   vertex path, the launcher option, and a test drawing a slowly moving
   triangle whose hardware-rendered edges move by sub-pixel steps.
