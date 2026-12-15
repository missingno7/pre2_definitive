# Semantic trace format (version 1)

A trace is the stream of gameplay state that `pre2-ref-trace` writes for the reconstruction
(the reference). A native-side dumper writes the same stream for the native engine. The two
streams are compared with `compare.py`.

The format has these properties:
- It is line-oriented, ASCII and diff-friendly.
- Every value has a name from the recon (DATA labels from `c/pre2_sym.h` and `src/MODULE1.ASM`)
  or a name defined in this document.
- No address appears anywhere. Pointers are written symbolically (see "Pointers").
- Every value is a fixed-width uppercase hex number unless stated otherwise.

## Lines

```
# ...                          header / comment (ignored by compare.py except key=value tokens)
<TAG> <KEY> <SECTION>[#<i>] <name>=<value> <name>=<value> ...
```

| Tag | Meaning | Key |
|---|---|---|
| `L` | lifecycle marker (one line = one record) | `seg:tick` |
| `T` | gameplay tick record, taken at tick end | `seg:tick` |
| `P` | pre-sequence record (the tick's state before UpdateLevelState runs a sequence) | `seg:tick` |
| `N` | nested frame inside a sequence | `seg:tick/kind:n` |
| `F` | frame hash (only with `--frames`) | `seg:tick` |
| `A` | PCM block hash (only with `--pcm-hash`) | `seg:tick` |
| `V` | picture sequence (only with `--pictures`) | `seg:tick` |
| `D` | full dump of one tick (only with `--dump-tick`) | `seg:tick` |

A record is a run of consecutive lines that share the same tag and key.

The key fields are defined as follows:
- `seg` is the level-start ordinal. It is 0 for the first LoadLevel and increases at every
  LoadLevel: the next level, a warp, or a level restart after a lost life. A checkpoint
  respawn does not call LoadLevel and keeps `seg`. Before the first level it is -1.
- `tick` is the index of MainFrameStep within the segment, starting at 0. Before tick 0 it is
  -1.
- `kind` is one of:
  - `bounce`: the death bounce run inside UpdateLevelState.
  - `exit`: the iris, walk, pot and tally sequence of an exit or warp.
  - `gameover`: frames drawn by RunGameOverScreen.
  - `cave`: the TryCaveTrigger mini-tick.
- `n` counts DrawSpriteObjects passes within that kind.

Header lines:
```
# pre2-ref-trace 1
# scenario <name>
# reference date=YYYY-MM-DD cpu=386(class3) bios-fold=0 sound=sb:220h/irq7 audio=sb|native load=period|instant vga-bus=period|free
# level=brief|full nested=brief|full full-from=SEG:TICK|-
```
A native dumper writes the first and the last header line. The `reference` line is free-form
for the native dumper, for example `# native <version>`.

## Sections of a T, P, N or D record (in this order)

Field widths come from the ASM declaration: `byte` is 2 hex digits, `word` is 4 and `dword`
is 8. A dword is written as the high word followed by the low word. There is one override:
`SpritePassCounter` is declared `label byte` but is incremented as a word, so it is printed as
a word.

| Section | Fields |
|---|---|
| `core` | CurrentLevel ExpertMode DemoPlayback SpritePassCounter RandomSeed WindRandA WindRandB WindRandC WindRandWord SlowTickCount `SlowTickCount@begin` |
| `input` | `keys` InputLeft InputRight InputUp InputDown InputFire InputLook LastScanCode InputLogCursor |
| `player` | PlayerX PlayerY PlayerFrameWord PlayerVelX MotionShift PlayerFacing CurrentAnimId *PlayerAnimPtr PlayerVelY SubAnimKey PlayerHurtTimer |
| `life` | every byte of FineScroll .. 6C0Bh (see "Label ranges") |
| `prog` | Lives Energy ScoreHigh ScoreLow ExtraLifeBlocks BonusLetterMask SpecialItemMask PlayerWeaponType PlayerAttackPower AltMomentumStep CheckpointX CheckpointY ItemTotal SecretCellTotal SecretCellsRevealed LevelItemTotal LevelItemsCollected `ItemTallyCounts` |
| `cam` | CameraCol CameraRow PrevCameraCol PrevCameraRow ColumnRing RowRing VisibleTileFlags MixedTileCount GridDirtyFlag ScrollAnimCounter AnimVisibleFlag *AnimRemapPtr *VScrollDirtyStepPtr CameraBandTopRow LevelStartX LevelStartY CameraRightLimitCol LevelFlags MapRows *ScriptPointer ScriptFrameCounter |
| `misc` | BridgeDipTile *PopupRingHead WanderStepX WanderStepY FollowerOverlapMode *LastSpawnedChild LandingFlag LandingDepth EffectOriginX EffectOriginY EffectFrame LastEffectTick *LastDebrisSlot ScriptFrameFlags PlayerBoxSpawnIndex SpriteBankA SpriteBankB CeilingPushPtr |
| `audio` | `n=<count>` then one token per audio command |
| groups | see below; the lines are printed only at full level, but they are always hashed |
| `hash` | `slots dots ffly l5p ents terr cave prox cells srcs boss l5 l9 flakes map`, each 16 hex digits |

A name with `*` in this table is a symbolic pointer field. The `*` itself is not printed.

The derived fields, which are not DATA labels, are defined as follows:
- `SlowTickCount@begin` is SlowTickCount at tick begin, after the pokes. See README,
  "Timing-dependent fields".
- `keys` is the scheduled set of held scan codes for this tick, written as comma-separated hex
  in ascending order, or `-` when no key is held. In demo playback it is always `-`.
- `ItemTallyCounts` lists the non-zero bytes of the 71h-byte table as `idx:count`,
  comma-separated, or `-`.
- Each audio command is written as `KIND:id` and may carry a source suffix:
  - Without a source: `SFX:0012`.
  - With a source: `SFX:0012@<src>,<x>,<y>`.
    - `<src>` is `player` or a symbolic pointer.
    - `/screen` is appended to the source when bit 7 of the source kind is set.
  - KIND is one of SFX, SONG_BEGIN, SONG_END, OUTPUT_START, OUTPUT_TOGGLE, DEVICE or
    OUTPUT_READY (from `c/audio_events.h`).
  - The list holds every command issued since the previous record. For tick 0 of a segment,
    it holds every command issued since the front end returned or the previous record was
    written.

An `N` record carries only core, input, player, cam, audio and hash. It also carries life,
prog, misc and the group lines when the run uses `--nested-full`.

### Label ranges (`life`, `boss`, `bossws`, `l5`, `l9`)

Every byte of the range is written exactly once, in address order:
- A byte that starts a DATA label is written as `Label=<value>`, using the declared width
  clipped to the next label.
- An unlabelled byte is written as `<PrevLabel>+<k>=<byte>`.

### Groups

Groups are arrays of records. Inactive records are skipped: they produce no line and are not
hashed. `#i` is the array index.

| Line | Record | Skipped when | Fields |
|---|---|---|---|
| `slot#i` | RenderSlots, 116 × 12h | frame word (+4) = FFFF | `x y f bl` plus fields that depend on the index range (listed after this table) |
| `dot#i` | DebrisRecord chain dots, 20 × 6, copied at UpdateEffectParticles entry | x = FFFF (or no copy this tick) | `x y angle dist` |
| `ffly#i` | fireflies, 20 × 8 | x = 55AA | `x y vx vy timer flee` |
| `l5p#i` | L5Projectile, 5 × 0Bh | frame = FFFF | `x y f vy drift step` |
| `ent#i` | EntityArena walk (stride byte 0Dh..31h) | n/a | `stride kind sprite flags hp period timer score pos(4 bytes) params(stride-0Dh bytes)` |
| `ents` | n/a | n/a | `count=<decimal> end=<byte after the last record>` |
| `terr#i` | terrain entities, 16 × 0Fh | sprite = FFFF | `x y sprite flags b7(8 bytes)` |
| `cave` | cave triggers, 20 × 7, raw | n/a | `raw` |
| `prox#i` | proximity triggers, 15 × 0Ah | cell = FFFF | `cell cols rows state cursor steps b9` |
| `cell#i` | secret cells, 80 × 5 | cell = FFFF | `camo saved timer cell` |
| `src#i` | effect sources, 70 × 7 | frame = FFFF | `x y f sway` |
| `boss` | BossMinX .. 9202h | n/a | label range |
| `bossws` | BossStateTimer .. A426h | n/a | label range; BossAnimCursor and BossAnimPtr are pointers |
| `l5` | Level5HitRecoil .. A32Dh | n/a | label range |
| `l9` | Level9ScheduleCursor, then Level9RepeatsLeft .. A51Ah | n/a | label range; Level9ScriptPtr and Level9ScheduleCursor are pointers |

The extra fields of a `slot#i` line depend on its index:

| Slots | Extra fields |
|---|---|
| 1 (player) | none |
| 2..5 | `vx kind b9(3 bytes) *script vy b10` |
| 11..22 | `*owner vx vy *script state hp cnt` |
| 23..54, 75..90 | `vx b8 *link bB life vy b10` |
| 55..74 | `b6(3 bytes) *link bB(6 bytes)` |
| other | `raw` (11 bytes) |

Raw byte fields are written as pairs of hex digits in address order.

### Hashes

All hashes are FNV-1a 64 with prime 100000001B3 and the start value 14650FB0739D0383. That is the
standard decimal offset basis without its last digit (the standard value is CBF29CE484222325): a
slip of the first tracer, kept because it does no harm and every recorded trace uses it.

A group hash is computed over the group's lines:
- Each line contributes the bytes of its body, from `section` through the last field. The tag
  and key are not included.
- Each line is followed by one `\n`.
- The lines are hashed in the order they would be printed.
- An empty group hashes to the start value, the hash of no bytes at all.

So a brief trace (hash only) and a full trace (lines printed) agree on every hash. When two
hashes differ, the culprit can be found by re-running both sides with `--full-from`.

`flakes` and `map` are raw-byte hashes:
- `flakes` covers the 200h bytes of FlakeTable.
- `map` covers MapRows × 256 bytes at LevelSegment:0.

### Pointers

A 16-bit DS pointer is written with the first rule that matches:

1. `none` for FFFF.
2. `E<i>` or `E<i>+<off>` when the pointer is inside the EntityArena. `i` is the record index
   found by walking the strides. A pointer that is not inside a valid record is written
   `EntityArena+<off>`.
3. A pointer inside one of these arrays is written `<A><i>` or `<A><i>+<off>`:

   | Prefix | Array |
   |---|---|
   | `S` | RenderSlots |
   | `Src` | effect sources |
   | `Cell` | secret cells |
   | `Terr` | terrain entities |
   | `Cave` | cave triggers |
   | `Prox` | proximity triggers |
   | `L5P` | L5Projectile |
   | `Dot` | DebrisRecord |
   | `Ffly` | fireflies |
4. `0` for 0.
5. Otherwise, the nearest DATA label at or below the pointer: `Label` or `Label+<off>`.

Offsets are written in hex without padding. A native engine that has no DS model has to
translate its own pointers or handles into these names. That translation is the main job of
the native-side dumper.

## Frame and PCM lines

```
F <seg:tick> frame w=320 h=200 blank=0|1 hash=<16 hex>
A <seg:tick> pcm blk=<decimal> n=<bytes> hash=<16 hex>
```

An `F` line is written after the T record of each tick and after each N record (with the N
record's key, `seg:tick/kind:n`). Its hash is defined as follows:
- The frame is composed with the CRTC start address that is current at that point.
- The hash is FNV-1a 64 over the w×h palette-index bytes in row order.
- The hash then continues over the 768 palette bytes, which are 6-bit VGA DAC values in
  R,G,B order.

`--ppm-dir` writes `<name>_<key>.ppm` files for inspection (`:` and `/` of the key become `_`).
Each 6-bit value is expanded to 8 bits as `v<<2 | v>>4`. The native dumper renders the published
scene with the faithful renderer (`render::render_faithful`) at the same points.

An `A` line is written for each mixer output block once gameplay has started. The PCM is
8-bit unsigned mono at the device rate. `--pcm FILE` writes the raw bytes.

The block number counts every block from boot. The native dumper takes its blocks from
`Game::take_audio()` after each 1 ms step, so the key of a block can be one tick off the
tracer's at a tick boundary; compare the raw dumps (`--pcm`, `tools/headless/pcm.py`) for an
exact check.

Both line types are presentation output. compare.py checks them only with `--frames` or
`--pcm`.

## Picture sequence lines

```
V <seg:tick> pic n=<decimal> hash=<16 hex> in=0|1 t=<ms> phase=<name>|- [start=<hex> pel=<n>] [ring=map|mode|code]
```

`--pictures` (both tools) lists the distinct pictures on screen, in order: a `V` line is written
whenever the visible picture differs from the previous one. The hash is FNV-1a 64 over the
visible RGB bytes (each 6-bit DAC value through the PEL mask, expanded as above), in row order; a
blanked output (video disabled, or a screen-off mode set) is the hash `0`. `in` is 1 inside a
gameplay tick, `t` the logical time in ms.
- The tracer samples at every displayed CRT frame (`rt_on_display_frame`, 70 Hz, with the CRTC
  start latched at the retrace start) and writes the CRTC start and pel pan of that frame.
- The native dumper renders every scene publication (`Game::Options::collect_scenes`; the last
  publication of each instant). For the ring screens it writes the ring's start and pel and
  which screen it is (`ring=`).

The two sequences differ by the reference display's latch: see docs/VERIFICATION.md, "Picture
sequences", and `tools/headless/pictures.py`. compare.py ignores `V` lines.

## Hook points: when each record is taken

All hooks run on the game coroutine. Each one is a GNU ld `--wrap` of a cross-TU call in the
recon sources (see `CMakeLists.txt`). Step numbers refer to MainFrameStep in recon
`c/game.c`.

| Hook | Point | Effect |
|---|---|---|
| `pre2_view_refresh` | MainFrameStep step 1, the first call after `pre2_frames_run++` | **Tick begin.** The following happens in order: (1) a pending level start emits `L levelstart`, and `seg++`; (2) the stop checks run; (3) `tick++`; (4) the pokes for this `seg:tick` are applied (`L poke`); (5) `SlowTickCount@begin` is latched; (6) keys are applied (see "Input model") |
| `UpdateEffectParticles` | entry | copies the 20 chain-dot records, which UpdateEffectParticles frees |
| `TryCaveTrigger` | around the call | nested kind `cave` |
| `DrawSpriteObjects` | after the call, but only inside a cave or UpdateLevelState context | `N` record |
| `UpdateLevelState` | around the call | before the call, if a sequence will run: `L sequence kind=...` and a `P` record. During the call: nested kind `exit` (LevelEndMode ≠ 0) or `bounce`. After a CF=1 return: `L levelend` and the `T` record, and the tick ends here, because MainFrameStep returns before UpdateHud. After a CF=0 return following a sequence: `L respawn` |
| `RunGameOverScreen` | around the call | nested kind `gameover` |
| `UpdateCameraShake` | after the call (the last step) | **Tick end.** The `T` record, then the `F` line, then the `D` dump |
| `LoadLevel` | entry | marks a pending level start |
| `UpdateObjects`, `UpdatePlayerProjectiles`, `UpdatePlayer`, `UpdateBurstParticles` | around the call, only with `--empty-above-map` | the bytes of the level segment that a map row of -1 and below reads (from MapRows * 256 + 32000, at least E000h, to the end) are 0 during the call and restored after it. The header line then ends with `above-map=empty` |
| `RunFrontEnd` | around the call | `frontend-exit` and `frontend-poke`. A second front-end entry stops the trace with `end reason=frontend` |
| `port_in8` | port 60h during a synthetic IRQ1 | provides the injected scan code |
| `rt_on_service` | every service point | `L phase` markers, front-end key script, pause script, assist taps |

The sequence kind written by `L sequence` is predicted from UpdateLevelState's priority
order:

| Condition | Kind |
|---|---|
| LevelEndMode = 1 | `exit` |
| LevelEndMode ≥ 2 and CurrentLevel < 0Ah | `warp` |
| LevelEndMode ≥ 2 and CurrentLevel ≥ 0Ah | `warpreturn` |
| RespawnState = 1 | `respawn` (death bounce, then the checkpoint) |
| EndSignal = 1 | `lifelost` |
| EndSignal = FFh | `ending` |

## Input model

Inputs are scheduled per gameplay tick (`hold` rules in the scenario). At tick begin, the
tracer compares the scheduled set with KeyDownTable:
1. For every code 2..7Fh that is held but not scheduled, it delivers one IRQ1 with the break
   code (code|80h). Codes are processed in ascending order.
2. For every code that is scheduled but not held, it delivers one IRQ1 with the make code, in
   ascending order.

Each IRQ1 is a direct call of KeyboardIsr with that byte on port 60h. It updates LastScanCode
and KeyDownTable, and toggles the sound on an F3 make. No service point lies between the
previous tick's last service point and tick begin. So this is exactly the state a real IRQ1
at that point would leave. The game itself samples KeyDownTable later in the tick
(PollInputState inside UpdatePlayer).

The game then sees the keys as follows:
- The keys are held for the whole tick. Edge-triggered game logic sees a press at the first
  tick of a hold.
- F1 (give up a life / respawn) and F2 (end the game) are tested by UpdatePlayer from
  KeyDownTable, so holding them for one tick is enough.
- `p` (pause, 19h) is level-triggered on entry. A tick whose schedule holds `p` enters
  WaitWhilePaused inside UpdatePlayer. The pause script then runs at the following service
  points (by logical time):
  1. P break immediately.
  2. P make after `pause-ms` (default 500).
  3. P break 100 ms later, which leaves pause.

  The tick continues, and SlowTickCount advances by the pause duration.
- In demo playback no keys are injected. The demo drives input itself.

ESC (01h) cannot be scheduled because it quits the program.

## Lifecycle markers (L)

| Marker | Meaning |
|---|---|
| `phase <name>` | recon `pre2_phase` changed (front end, loads, screens). Diagnostic only; compared only with `--strict` |
| `frontend-exit CurrentLevel= ExpertMode= DemoPlayback=` | RunFrontEnd returned |
| `frontend-poke CurrentLevel= ExpertMode=` | `start poke`: these were written after RunFrontEnd returned |
| `levelstart CurrentLevel= ExpertMode= DemoPlayback= Lives= ScoreHigh= ScoreLow=` | first tick-begin after LoadLevel; key `seg:-1` |
| `poke <Label>=<value>` | a scenario poke applied at tick begin |
| `sequence kind=<k>` | UpdateLevelState is about to run a sequence |
| `respawn` | the sequence ended without CF (checkpoint respawn) |
| `levelend ax= CurrentLevel= Lives= ScoreHigh= ScoreLow=` | UpdateLevelState returned CF=1 (AX as returned) |
| `end reason=<r> ticks=<n>` | trace stops: max-ticks, max-segments, frontend, code-rejected, exited, quit, time-limit |
