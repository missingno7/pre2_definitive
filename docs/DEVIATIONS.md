# Deviations from the original

Everything in which this program knowingly differs from the DOS game under the reference
configuration (`GameConfig` defaults: clock year 1995, CPU class 3, password seed 0020h, Sound
Blaster). A difference that is not listed here is a defect.

## Machine values fixed to the reference

The original takes these from the machine. Here they are constants or `GameConfig` fields.

| Value | Original source | Here |
|---|---|---|
| Clock year | RTC | `GameConfig::clock_year`, default 1995 |
| CPU class | CPU test | `GameConfig::cpu_class`, default 3 |
| Password seed | hash of the BIOS ROM | `GameConfig::password_seed`, default 0020h |
| Two bytes of the digit '1' glyph | the font's load segment, written over the font sheet by ProgramEntry | the segment of the reference load, 252Bh (`runtime/screens_credits.cpp`) |
| Cells a rising proximity-trap block vacates | residue of the scene heap | the reference residue as explicit tables (`game/tables/level.hpp`, decision D1) |
| Tail bytes of the sound driver's stale buffers | memory left by earlier loads | the audio engine's reference values (`audio/engine.cpp`) |

## Behaviour that depends on the DOS memory image

### Null animation walk

After a level start or a respawn no animation script is loaded. If the first player frame is
the charge state (Down and a direction held) at speed 0, SetPlayerAnim finds its key already
current and AdvancePlayerAnim steps a null pointer. The first such step reads the word at
ds:0000 and shows frame 1651h; this is reproduced exactly, including the frame's size, which the
original reads from the level template.

If the player is flush against a wall in the held direction, the speed is back at 0 on the next
frame and the original steps again, from ds:0002: a jump word into the font sheet, about 75 frame
words of font bytes, 50 of palette and map-node tables, and from then on live state. The size of
each of those frames is read from tables, level data and state fields that have no relation to
sprites.

This program has no memory image, so the walk is not reproduced. From the second step on,
`set_player_anim` loads the script the caller names, as it does for any other key
(`game/player_anim.cpp`). Visible difference: the original shows a changing garbage sprite for as
long as the keys are held; here the player shows the ordinary charge animation. The player's
hitbox differs from the original's during those frames.

### Level-start fill through a stale segment register

LevelStart fills the render slots with FFFFh through whatever ES holds at that moment
(unresolved.md M6). When that is the data segment, the slot bytes ResetRenderSlots does not
rewrite afterwards stay FFh; otherwise the fill lands elsewhere. Which it is cannot be told from
the program alone. The fill is omitted here. The bytes concerned are not read by the game before
they are written; the reference traces of levels 0Ah, 0Ch, 0Eh and 0Fh show the difference in
slot 0's unused bytes only (VERIFICATION.md, "Ignores").

### Record bodies left by the game-over screen

The game-over screen makes child and pool records live without writing their owner, script and
link fields, which keep the zeros of ResetRenderSlots. The typed references of this program have
no value for "address 0000h" in those fields; they keep their reset values. The screen does not
read them.

### Sprite frames past the sprite sheet

Frame numbers past the 460 frames of the sheet (1651h above, 0D2Dh of level 5's part A pose row
FFh) have no picture here. The original draws whatever bytes the out-of-range table entry points
at. Their position, size and the drawn flag are computed as in the original; only the pixels are
missing.

## Timing

- File loads take no game time. The original blocks in DOS while the timer interrupt keeps
  running, so the tick counters advance by a machine-dependent amount during a load.
- There is no machine-speed dependence: waits that the original paces by the display retrace or
  by the timer are paced by the logical clocks of `runtime/scheduler.hpp`.

## Stops

Paths on which the original faults, hangs or reads memory it does not own, and which no shipped
data reaches, stop the program with a message naming the path (`core/trap.hpp`,
`unreachable_quirk`). They are not given invented behaviour. The stops of the player,
effects and level modules were each checked for reachability against the shipped data; the null
animation walk above is the only one found reachable. The stops of the objects and boss modules
have not had that check.

## Options that change behaviour (off by default)

| Option | Effect |
|---|---|
| `GameConfig::trap_fill_bugfix` | a rising proximity-trap block leaves the cells it vacates unchanged |
| direct start (`--level N`, `--expert`) | starts in a level without the startup screens and the front end |
