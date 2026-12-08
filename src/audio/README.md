# pre2-audio

The original tracker and mixer of Prehistorik 2, driven by semantic commands, producing
8403 Hz PCM blocks on logical time. Namespace `pre2::audio`; depends on `pre2-core` only.

## Boundary

- `engine.hpp`: `Engine` (faithful) and the command set. No clock, no threads, no device, no
  SDL, no DOS/Sound Blaster/DMA/PIC concepts in the API. Two engines never share state.
- `output_stage.hpp`: `OutputStage`, the *non-faithful* conversion of the faithful stream to a
  device format (float32 / s16, any rate 1..768 kHz, windowed-sinc streaming resampler with
  the rate ratio kept as an exact rational so it never drifts, volume ramp, optional
  Butterworth low-pass, DC blocker for the 00h silence). It reads copies the caller pushes;
  nothing it does can reach the engine.
- `core/`: the reused C. `audio_tracker.c`, `audio_mix.c`, `audio_assets.c`, `audio_core.c` are
  `pre2_recon` (commit `314aa21`) `native/audio_tracker.c`, `audio_mix.c`, `audio_assets.c`,
  `audio.c`, renamed (`ac_`) with every reconstruction dependency removed (no `pre2_sym.h`, no
  `AudioCmd`, no `assetfs`/`sqz`, no linked program image, no timestamps/callback). The
  arithmetic is untouched. The private DATA arena of the reference is kept on purpose: it is
  what reproduces the wrong-index `ChannelEnd` store, unsigned XLAT, wrapped sums, loop extra
  iterations and inter-buffer overruns.

## Driving it (the runtime's job)

Faithful PCM: unsigned 8-bit mono, 168 samples per block, one sample per 119 us (8403.36 Hz =
1e6/119), silence 00h. The block clock is nominal: the period is exactly 168 * 119 us = 19992 us
(`kAudioBlock`), however late a block is delivered; the original's IRQ-delivery jitter is not
modelled (reference convention, `docs/native.md`).

1. Report every command in program order, at the logical instant the simulation emits it, with
   `Engine::apply`. Every trigger is reported (including identical repeats in one frame): the
   original has one replaceable effect voice, so the last trigger before a mix wins and
   nothing is deduplicated. A command takes effect immediately; the mix that consumes it is
   the next block boundary. The effect-store race of the original (an IRQ between the position
   and length stores) is treated as atomic (unresolved.md M7).
2. `apply(OutputStart)` returns the block published now (the stale play buffer) and restarts
   the chain: schedule the next boundary at `now + kAudioBlock`, replacing a pending one.
3. At each boundary call `mix_block()`. A returned block started at that boundary instant. It
   returns `nullopt` (and `block_chain_armed()` turns false: schedule nothing) when the chain is
   gated off (no device, not ready, or F3 off); only a later `OutputStart` restarts it, as in
   the game (`ActivateResourceSlot`'s tail and F3-on call StartSbBlock).
4. Same-instant ordering: a boundary at time t happens before commands emitted at t when the
   boundary was due first (the reference machine delivers the timer IRQ, then the keyboard, then
   the audio IRQ at one instant; the simulation's own commands come from the main loop between
   those events).

Commands (`CommandKind`, the numbers are the reconstruction's `AudioCmdKind`):

| Kind | id | Meaning |
|---|---|---|
| `DeviceInit` (6) | 1 = music path enabled (0 with `/B`) | InitSoundDevices found a Sound Blaster. Enables output; effects only work after it. |
| `SoundEffect` (1) | effect number, the whole DX | StartSoundEffect. Position and remaining length are set from the table (11 effects, `kSfxLengths`); ids are not range checked (the original indexes with `id << 2` too). Ignored before `DeviceInit`. |
| `SongBegin` (2) | resource slot | ActivateResourceSlot real activation: clears output readiness. |
| `SongEnd` (3) | resource slot | the module is rebuilt (instrument headers, order table, sample rescale, note indices) and the tracker reset (order 0, row 0, speed 6, ticks 1, channels silent). Rejected for slots without music. Optional `tail`, see below. |
| `OutputStart` (4) | - | StartSbBlock: the chain starts from the current play buffer (stale buffer published first, no pre-mix). |
| `OutputToggle` (5) | new bit 0 of SoundState | F3. Off stops rearming after the pending block; on does not restart by itself. |
| `OutputReady` (7) | new readiness bit | the sound-update tail of ActivateResourceSlot; also on the `/B` path where no module is rebuilt. |

Game sequences: ActivateResourceSlot = `SongBegin`, `SongEnd`, then (if sound on) `OutputStart`,
then `OutputReady(1)`. F3 = `OutputToggle(new)`, then `OutputStart` when it turned on. `/B` =
`DeviceInit(0)`, no `SongEnd`, `OutputReady(1)`, `OutputStart`: only effects are mixed.

Resource slot to file: `kSongFiles` (the resource table as `native/audio_assets.c` names it):
0 PRES, 1 CODE, 2 CARTE, 3 PRESENTA, 4 GLACE, 9 MINES, 10 MYSTERY, 13 MONSTER, 14 FINAL,
15 BRAVO, 16 KOOL, 17 BOULA. The effect bank is SAMPLE.SQZ (11 effects, converted
`(b + 80h) >> 2`).

## Inputs the reference reads past the decoded data

The original mixer reads a few bytes past the data it decoded (inclusive sample limits, stale
allocation padding, a pattern index of 255 in BOULA, volume-64 XLAT past the table). The engine
reproduces this from explicit inputs, not from a memory model:

- `ac_ref_irq_table` (32 bytes) and `ac_ref_char_table` (0C0h bytes): the linked program image
  at DS:0E47h and DS:2301h. Constants (`core/audio_reference.c`), read from the reference.
- the module tail (`SongEnd` `tail`): sixteen bytes after the last sample of the module. It is
  the loader's stale memory, i.e. history, and **it changes the PCM** of most songs through
  its first bytes (the parity test prints which). The default is `ac_ref_song_tail[slot]`: the
  value of the reference's first load of that module in a full run from boot (slots 1, 2, 3, 9,
  15, 16, 17) or after a clean boot (0, 4, 10, 13, 14, the setup of `audio_songs.c`); later
  loads in the real game differ (slot 3 has four variants in the reference scenarios). A caller
  that tracks the loader can pass the exact bytes. The tail offset is derived from the module
  header (verified against the offsets the reference reported).
- the effect bank tail: derived from the converted bank (the padding converts to 20h); `DeviceInit`
  accepts an override.
- `SongFile::packed` (optional): the .TRK as stored. The loader copies a fixed 105B0h window, so
  the decoder's input follows the decoded module in the module image; with it the module image is
  byte-equal to the reference's. With it omitted that region is zero; the PCM of all twelve
  songs is the same either way over two order loops (parity test report).

## Verification

`tests/audio` (CTest, game data and a recon checkout needed for the last two):

- `audio_output_stage`: lengths for seven rates, chunking invariance, tone amplitude and frequency,
  DC, volume ramp, s16 saturation, imaging and aliasing rejection, low-pass.
- `audio_engine`: API behaviour on the real files, determinism, moves.
- `audio_parity`: builds the reconstruction's own engine from `${PRE2_RECON_DIR}/native/audio*.c`
  unmodified and drives both with the same commands. At every block, byte equality of the PCM,
  of its nominal timestamp (previous + 19992 us), of the chain state and of the **whole 64 KiB
  DATA arena**; after every load, of the module and effect-bank images. Covers every shipped song
  for two order loops (about 175k blocks), 2000 stressed blocks per song (effects at every
  phase, repeated triggers, out-of-range effect numbers, F3 off/on, song change during an
  effect, reload), `/B`, the gating and chain lifecycle, explicit tails, and two interleaved
  engines. Not covered: anything the original does outside these commands (the runtime must
  emit them; tests cannot check what the simulation emits).
