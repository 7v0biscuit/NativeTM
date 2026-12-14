# Sound

Roadmap item 5. With it, a game's music, engines, weapons and voices play;
after this, Twisted Metal should be playable from the user's own disc.

## What it does

- The sound chip (SPU, registers 0x1F801C00-0x1F801FFF) is emulated from the
  public hardware documentation:
  - 512 KB of sound RAM, written by the game through the transfer port or
    DMA channel 4 (and read back the same ways).
  - 24 voices, each playing compressed (ADPCM) samples from sound RAM with
    its own pitch, start and loop addresses, ADSR envelope, left and right
    volume (fixed or sweeping), pitch modulation and noise.
  - Key on and off, the end flags, the sound RAM interrupt (IRQ 9) when a
    voice or transfer touches the address the game set.
  - The reverb unit, with its work area in sound RAM, as the hardware runs
    it (22 050 times a second, every second output sample).
  - The CD audio input: streamed XA-ADPCM audio sectors from the CD drive
    (decoded and resampled from 37 800 or 18 900 Hz) and CD audio tracks,
    through the CD drive's own volume matrix, then the SPU's CD volume.
- Output is 44 100 Hz stereo, generated as guest time passes (one sample
  every 768 CPU cycles), so sound stays in step with the game.
- Window builds play it through SDL3's audio output, keeping a small buffer
  and adjusting to the host's clock without changing the game's timing.
- `--dump-audio FILE.wav` saves everything the game played, for testing and
  for runs without a sound device.

## Approaches

1. Sample-accurate emulation of the chip in the shared runtime (chosen). The
   games drive the SPU directly through their own sound libraries, so this
   works for all five games the same way, and the result is checkable
   against the documented behaviour.
2. High-level replacement of the games' sound library calls: would need
   reverse-engineering each game's sound driver, and the music sequencers
   run on the main CPU anyway, so it saves little.

## Choices left to the builder (my calls)

- The SPU runs in whole samples between safe points; register writes take
  effect at the next sample, which is finer than any game relies on.
- Interpolation: the hardware's 4-point Gaussian table, so pitch-shifted
  samples sound as on the console.
- Audio playback runs on SDL's audio thread from a buffer the emulation
  fills; if the game runs slower than real time the output gets silence
  rather than speeding up or crackling.
- Higher-quality options (better resampling, reverb off) can come with the
  settings work; this project matches the console.

## Testing

Without game data, by sample-exact checks on short synthetic sounds: ADPCM
decoding of each filter and shift, pitch stepping and Gaussian
interpolation, ADSR phases and rates, key off, end and loop flags, sweep
volumes, noise, the sound RAM transfer port and DMA 4 in both directions,
the sound RAM interrupt, reverb on a single impulse against values worked
out from the documented formula, XA-ADPCM decoding and resampling, CD audio
mixing and volumes, and a WAV dump from a headless run.

## Not in this project

Movie playback (the MDEC decoder; next), and audio enhancements beyond the
console's sound.
