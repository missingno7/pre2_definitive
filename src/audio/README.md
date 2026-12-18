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
- `core/`: the faithful tracker, mixer and module loader, C++ on typed state. It began as
  `pre2_recon` (commit `314aa21`) `native/audio*.c` and was rebuilt from it with the same
  arithmetic; the reconstruction's engine is still the parity test's reference.
  - `state.hpp`: the state the original keeps between block interrupts: song position, four
    channels, 31 instrument records, the effect voice, the output blocks (the two played and mixed
    in turn and the third that a mix's spill can reach), the module window and the effect bank.
  - `tracker.cpp` (TrackerTick), `mixer.cpp` (SbMixBlock, MixChannel), `loader.cpp`
    (PageInResource, ActivateResourceSlot, the effect bank conversion).
  - `quirks.hpp`: every place where the original reads or writes outside the record it means,
    one function each, with what the shipped music reaches: a sample byte of 64 or more through
    the volume table (`scaled_sample`), BOULA's order 128 (`pattern_at_order`), the loop end a
    wrapping loop stores at the instrument's offset in the channel array
    (`store_loop_end_at_instrument_index`: channel 0's note or volume slide, or another
    instrument's length), and, only for damaged modules or effect numbers past the table, notes
    past the step table, volumes above 40h, song lengths of 0 or above 128 and the effect table.
  - `data_segment.hpp`: the original's data segment reconstructed from the typed state, for the
    parity test (`Engine::debug_view`) and for the unchecked reads that leave every table.
  - `reference_data.hpp`: tables of the original (periods, steps, the program-image bytes after
    the order and volume tables, the songs' stale tails). `audio_core.h` keeps the names the
    parity test reads them by.
  The arithmetic is the original's, apart from a bound on the loop wraps of one block that only a
  damaged module reaches (docs/DEVIATIONS.md).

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

- `reference::kAfterOrderTable` (32 bytes) and `reference::kAfterVolumeTable` (0C0h bytes): the
  linked program image at DS:0E47h and DS:2301h. Constants (`core/reference_data.hpp`), read from
  the reference.
- the module tail (`SongEnd` `tail`): sixteen bytes after the last sample of the module. It is
  the loader's stale memory, i.e. history, and **it changes the PCM** of most songs through
  its first bytes (the parity test prints which). The default is `reference::kSongTails[slot]`: the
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

- `audio_faithful_quirks`: every function of `core/quirks.hpp` against the same read or write at
  the original's offset in the reconstructed data segment, over every index and random state;
  the two readers of that segment agree; a mix's spill republished by a restarted chain; the
  one-shot fade. Needs no game files.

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

## Enhanced engine

`enhanced_engine.hpp`: `EnhancedEngine`, the enhanced audio mode. It keeps the original's
**sequencer** exactly and replaces only the **mixer**. It is a second engine beside `Engine`: it
reads copies of the same commands (`submit(at, command, pan)`), never the faithful engine's state,
and nothing it does reaches the game. It is not a general tracker player (see "Against a standard
ProTracker player").

Files: `module.*` (the song file as typed data: 15 or 31 instruments, lengths and loops in bytes,
volumes, orders, patterns and the loader's reads past them), `sequencer.*` (an exact port of
`core::tracker_tick`: effects A, B, C, D and F-as-speed only, a note alone changes the pitch step, an
instrument number restarts the sample, the order wraps when its low byte exceeds the song length),
`enhanced_engine.*` (the mixer and the chain gating).

What stays the original's: the songs, the tempo (one tracker tick per 19992 us from the instant
the block chain starts), the pitch of every note (the original's step table: the playback rate is
`(1 + s16(step) / 256) * 8403.36` Hz), the loops, and when sound is on at all (device, readiness,
F3, the music path, the song change rules: the same flags and boundaries as the faithful chain,
including a command and a block boundary at the same instant, the boundary first).

What is new:

- the music voices play the 8-bit samples at full resolution through a windowed-sinc
  interpolator (Kaiser, 8 taps per side, 256 phases; a widened kernel above the original rate
  ratio): no 6-bit rescale, no volume table, no aliasing, no 8-bit wrap-around;
- the four channels are placed left, right, right, left, with 30 % crossfeed into the far ear;
- sound effects play on a pool of 8 voices with a constant-power pan law; the music never loses a
  channel to an effect; the same effect restarts, otherwise a free voice, otherwise the oldest is
  stolen; effect numbers of 11 and above, and the empty effect 6, are ignored (they index past
  the effect table);
- start, stop, volume changes and the gate are de-clicked with short ramps (0.4 to 15 ms); a 5 Hz
  DC blocker; a soft limiter (tanh above 0.8) keeps the sum in range; music and effects have
  separate gains.

Timing is exact: `render(span, covered)` produces frames covering a stretch of logical time and
applies every command and tracker tick at the first frame that starts at or after its instant
(a 128-bit product maps an instant to a frame). Splitting the same time into other chunks gives
the same audio to float rounding (measured 3e-8). A command that arrives behind the render cursor
is applied at the next render and counted (`stats().late_commands`).

### Against a standard ProTracker player

`tests/audio/enhanced_sequencer_test.cpp` walks every shipped song over two order loops and counts
the cells a standard ProTracker player would play differently from the original sequencer. The
result (cells; "differing" are cells whose effect the original ignores or reads differently):

| Song | Ticks (2 loops) | Orders | Non-empty cells | Differing cells |
|---|---|---|---|---|
| PRES | 9253 | 13 | 964 | 2xx portamento down 16; E0y 1 and E9y 24 (filter, retrigger); F24 once (a tempo of 36 BPM in a standard player, a speed of 36 ticks per row here) |
| CODE | 1549 | 3 | 108 | none |
| CARTE | 2299 | 3 | 128 | none |
| PRESENTA | 8314 | 13 | 1047 | none |
| GLACE | 11191 | 17 | 832 | E0y 1, E9y 2 |
| MINES | 5687 | 13 | 1016 | E0y 1 |
| MYSTERY | 14487 | 13 | 1172 | 1xx portamento up 3; 8xx (panning) 220; E0y 1 |
| MONSTER | 6077 | 10 | 1034 | none |
| FINAL | 15283 | 22 | 1906 | 0xy arpeggio 2; 1xx portamento up 20; 2xx down 1; 4xy vibrato 2; E9y 5; an instrument without a note 15 (the original restarts the sample, a standard player only reloads the volume) |
| BRAVO | 3357 | 6 | 492 | none |
| KOOL | 10795 | 15 | 1114 | none |
| BOULA | 62609 | 129 | 898 | E0y 1, E9y 46 |

Slots 5 to 8, 11 and 12 carry no music. In none of the twelve songs: volume slide (A), 5xy, 6xy,
tone portamento, tremolo, sample offset, Fxx = 0, a decimal Dxx, a note without an instrument, an
instrument number of 16 or more. The Enhanced mode follows the original in every one of the cells
above: those songs were written for, and have always been heard on, this sequencer, and the
position, pitch and speed of every note is what the parity test checks. Where a standard player
would differ most is PRES (the F24 changes the whole tempo), FINAL (portamento, arpeggio, vibrato)
and BOULA (46 E9y retriggers). Whether any of this is audible was not judged by ear (see the report
of the change that added the mode).

Parity (same test): for every song the faithful `Engine` and the `Sequencer` get the same commands
at the same instants; after each of about 175k ticks the order, row, speed, tick countdown and, per
channel, instrument and step are equal; effect, note, volume and slide too, except for channel 0 in
GLACE (456 ticks) and MYSTERY (3333 ticks), where the faithful mixer's stray store (a looping sample
that wraps writes `loop length + loop start` at `ChannelEnd + 16 * instrument`, beyond the array,
onto channel 0's effect, note and slide when the instrument is 1 to 3) corrupts channel 0's volume
slide in the original. The Enhanced mixer has no such store: those channel 0 notes keep their
volume, which is the song as written.

### Verification

- `audio_enhanced_render` (no game data): determinism; chunking invariance; gating (no device,
  F3, song change, `/B`, rejected slot); frame-exact effect and tick timing across chunk sizes;
  late commands; pan law and gains; the effect pool (restart, steal); music and effect
  linearity; de-click; interpolation image rejection; an effect storm; no tick drift over 60 s.
- `audio_enhanced_sequencer` (game data): the module data against the faithful loader, per-tick
  parity of the sequencer for all songs, and the analysis above (a regression key per song).
- `audio_enhanced_songs` (game data): 40 s of every song at 48 kHz is finite, within range and not
  silent; the per-tick level envelope correlates with the faithful PCM (0.75 to 1.00) at the
  tick, and better there than one tick off; an effect storm on every song.
- `tools/audio_render` (`pre2-audio-render`, `PRE2_BUILD_TOOLS`): renders a song slot to a WAV in
  either mode (and effect triggers at given times), printing peak, RMS and DC.
