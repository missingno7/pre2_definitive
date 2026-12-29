# Deviations from the original

Everything in which this program knowingly differs from the DOS game under the reference
configuration (`GameConfig` defaults: clock year 1995, CPU class 3, password seed 0020h, Sound
Blaster). A difference that is not listed here is a defect.

## Machine values fixed to the reference

The original takes these from the machine. Here they are constants or `GameConfig` fields.

| Value | Original source | Here |
|---|---|---|
| Clock year | RTC | `GameConfig::clock_year`, default 1995; the program sets it from the calendar (`read_clock_year`, with ReadClockYear's decoding), `--year N` overrides |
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

Frame numbers past the 460 frames of the sheet have no picture here: 1651h above, and three that
the level 5 fight can produce (0D2Dh and 1938h of branch A pose rows FFh and FEh, which stand far
off the map, and 1FFFh, a free frame word with one bit flipped by a hit). The original draws
whatever bytes the out-of-range table entry points at. Their position, size and the drawn flag
are computed as in the original; only the pixels are missing.

### Rope overflow

A rope (the line of dots above a hanging or swinging enemy) takes three of 20 dot records every
frame. AllocDebrisRecord has no bound: with seven ropes live, the 21st dot goes to the first
FFFFh word found past the records in 6-byte steps, which is inside the level's table of
foreground-tile graphics. It stays there, never drawn and never freed, until the next respawn or
level start. Each later overflow dot takes the next such position; the table has 39 to 83 of
them, depending on the level. After that the scan reaches the cave triggers, the proximity
triggers and the entity list, and the original overwrites its own level data.

Here a dot past the 20 records is dropped (`alloc_rope_dot`, `game/objects.cpp`) and the
level data is not touched. Differences from the original while seven or more ropes are live:
foreground tiles whose table entries the original overwrites keep their correct graphic, and
the level's triggers and entities stay intact however long it lasts. The 20 regular dots, the
ropes' owners and everything else in the simulation are the same until the point where the
original starts overwriting triggers.

Seven live ropes need seven rope emitters inside the box in which CullChildAt keeps a child
alive (320 pixels to either side of the player, 300 above and below). Counted over all levels
and both modes, only the second level in expert mode has that many: eight around x 376..882,
y 274..776. Every other level and mode has at most six. Whether a player can actually bring
seven of those eight to life at once was not established.

### Display with FineScroll of 16 or more

When ScrollViewUp is given a step from the bytes before VScrollStepTable (see "Stops"),
FineScroll can leave 0..15 (F8h, E8h, ... in the level 8 expert boss fight). The original then
sets the CRTC start FineScroll rows into the page and shows video memory outside the drawn page
(camera.md 4.3). The scene renderer here draws only the page, so those frames differ in the rows
that the original takes from outside it. The game state is the same (VERIFICATION.md, "boss08").

### Cells above the map

The map has no row above row 0, and the original does not check for one: a row of -1 wraps the
16-bit offset to the last bytes of the 64 KiB level segment. What lies there is not the level:

- in most levels, the end of the compressed file that was loaded last (BACKn.SQZ or MAP.SQZ);
- in levels with rising blocks, the saved rows of those blocks;
- in levels 2, 3, 0Ah, 0Bh and 0Dh, the music module PRES.TRK, and only when the machine has a
  Sound Blaster and the music is loaded.

So the original reads a "solid" or "empty" cell there by accident, and the same level behaves
differently on a machine with another sound card. Here every cell above the map is empty
(`fill_map_memory`, `game/level_load.cpp`).

Four routines look at such cells: the creatures' and the loose pieces' wall and floor tests, the
thrown weapon's, and the hero's when a jump takes him above the top row. It is gameplay, not only
a picture: food pieces thrown out of the map's top bounce back from accidental walls and land
elsewhere (they can be collected), and in level 3 a walking creature (kind 0) that appears above
the map can "stand" on nothing for a few steps before it drops. With the reference tracer's
`--empty-above-map`, which gives the original empty cells for these four routines and leaves the
rest of its memory alone, both programs agree in every scenario (VERIFICATION.md, "Generated
scenarios").

### The floppy release's program

The reference is the GOG release: its PRE2.EXE, its levels. The floppy release (as cracked by
Hybrid) has an earlier PRE2.EXE. Its data tables (frame sizes, hit boxes, scripts, level tables,
palettes) are the same byte for byte, apart from moved addresses. Its code differs in the
protection, the disk prompts and the hardware set-up, and in these places of the game:

| Place | GOG, and here | Floppy |
|---|---|---|
| Exit item (ProcessPlayerContacts) | ignored while the hero's Y is 32 or less | no such test |
| Loose pieces (UpdateBurstParticles) | turn back at the right edge of the map (X 4096) | fly on, out of the map |
| Start of the tally walk (UpdateLevelState) | the club of a strike in progress is hidden | stays on the screen |
| Sprite 9Ch | its own picture | drawn with the picture and size of 9Dh (LoadSpriteSheet) |

The floppy program also tests itself inside gameplay code (UpdateObjects, ResetLevelState,
DrawSpriteObjects): when a test fails, the creature loop starts at the hero's own record, or a byte
of the program is overwritten. A cracked copy can therefore misbehave in ways that are no rule of
the game, and it is not used as a reference for anything.

With the floppy files this program plays by the GOG rules. Four level files differ too, and those
differences are kept, since they are data:

| File | Level | GOG | Floppy |
|---|---|---|---|
| LEVEL4, 5, 8, E | 3, 4, 7, 0Dh | row of the camera's rest band: 2Eh, 7Ch, 52h, 09h | 26h, 26h, 26h, 08h |
| LEVEL5 | 4 | items 18, 19, 20, 22 | four other bonus items in their places |
| LEVEL8 | 7 | creature sprites counted from 138h | counted from 135h: the same creatures |
| LEVELE | 0Dh | map row 13h, columns 99h on | 28 other cells |

## Timing

- File loads take no game time. The original blocks in DOS while the timer interrupt keeps
  running, so the tick counters advance by a machine-dependent amount during a load.
- The key that opens the MODE or ENTER CODE screen is not that screen's first typed key. On the
  original machine the load of the screen takes longer than a key press, so the screen starts
  after the key was released; with loads that take no time it would start with the key still
  down, and "2" on the title would put a 2 into the code. The program therefore starts these
  screens as if the key had been released (`GameConfig::load_outlasts_key`, set by the program,
  clear in the reference configuration that the verification runs use).
- The late-year credits page (clock year 1996 or later, so on any present-day date) does not
  damage the attract demo. Its key wait polls the input before any front end, so the original
  records the idle polls and the key over the head of the shipped demo log; how much depends on
  the machine's speed, and the first demo is then stage 0 in expert mode with an empty or
  misaligned recording. The program restores the shipped log when the page ends
  (`GameConfig::late_year_wait_keeps_demo`, set by the program; clear in the reference
  configuration, whose year 1995 shows no such page).
- Optional, off by default (`skip_intro`, `GameConfig::skippable_intro`): a fire key held during
  the TITUS picture or the PRESENT title ends it and continues at the point where the titles end
  anyway (fade to black, title music, menu). The original reads no key on either screen.
- Optional, on by default in the program (`menu_music`, `GameConfig::menu_music_returns`; clear in the
  reference configuration): the title music starts again when the ENTER CODE screen is left without
  a code. The original begins its front end anew there, but starts that music only before the front
  end, so the menu goes on with the code screen's.
- There is no machine-speed dependence: waits that the original paces by the display retrace or
  by the timer are paced by the logical clocks of `runtime/scheduler.hpp`.

## Stops

Paths on which the original faults, hangs or reads memory it does not own, and which no shipped
data reaches, stop the program with a message naming the path (`core/trap.hpp`,
`unreachable_quirk`). They are not given invented behaviour.

The stops of the player, effects, level, objects and boss modules were each reviewed for
reachability against the shipped data. Four were found reachable or possibly reachable, and
none of them is a stop any more: the null animation walk and the rope overflow (above), and two
cases of the level 5 fight, which are now reproduced exactly (pose row FEh, and the sprite pass
on a free frame word with its flash bit flipped). The reviews read the code against the level
data; they are not proofs.

UpdateVerticalCamera's step index (unresolved.md R7) is modelled in both directions. A negative
distance, which the level 8 boss fight produces in expert mode, wraps the 16-bit offset to the
bytes before VScrollStepTable: VScrollDirtyStepPtr, a zero word and the sprite hot-spot table.
These are reproduced (`vertical_scroll_step_as_read`, `game/original_layout.cpp`). A forward index past the constant
bytes after the table would read game state. That case still stops the program. It is known to
be reachable only by an edit of the state (moving the player a long way in one step).

## Options that change behaviour

All are off by default but `responsive_controls`, which the program's settings turn on
(`Game::Options` leaves it off, so the comparisons run with the original's poll).

| Option | Effect |
|---|---|
| `GameConfig::trap_fill_bugfix` | a rising proximity-trap block leaves the cells it vacates unchanged |
| direct start (`--level N`, `--expert`) | starts in a level without the startup screens and the front end |
| `simulation` = `widescreen` (`Game::Options::wide_simulation_width`, `--wide-sim`) | the true widescreen simulation (below) |
| `modern_camera` (`Game::request_modern_camera`) | a dead-zone camera drives the simulation in place of the original camera (below) |
| `responsive_controls` (`Game::request_responsive_controls`) | the hero's inputs are worked out from the presses since the last frame, not from the keys held at the poll; no rule changes, and the demos keep the original's poll (`docs/CONTROLS.md`) |

## The true widescreen simulation (optional, off by default)

This is a deliberate, optional departure from the original game. With the setting `simulation` =
`widescreen` (and the widescreen display mode), the simulation's own view is 336..640 pixels wide
instead of 320. Objects are activated, woken, projected and culled across that view. The camera
follows in it, and the effect pools grow past their original capacities (to recon's maxima,
without the original's overflow quirks).

The rules involved:

- The width is latched at each level start and never changes inside a level.
- Demos, screens, the exit, the tally and the game over stay 320.
- Level 5's tower, level 9, level 14 and locked cave rooms keep a 320 view.

This is pre2_recon's native widescreen variant, with two named changes and two rules of this port
(`docs/WIDESCREEN_SIMULATION.md`). It is not the original game: runs at different widths differ,
and the classic oracle does not cover them. The classic simulation (the default) is unchanged,
including its pool capacities, search orders and overflow quirks.

## The modern camera (optional, off by default)

With the setting `modern_camera` the simulation's camera is moved by a dead-zone follow controller
instead of UpdateHorizontalCamera and UpdateVerticalCamera, with a horizontal position in pixels
(`docs/CAMERA.md`). The camera is an input of the game: which objects are active, what the sprite
pass draws, where a thrown weapon ends and where spawners place their objects all follow the
camera, so a run with the modern camera differs from the original and from the demo recordings.

- It is the one camera of the simulation; the picture shows it and has no camera of its own.
- Demos always play with the original camera.
- Locked rooms, boss arenas, levels without horizontal follow, the forced vertical scroll, the
  camera limits and the camera band are kept: the controller moves the camera only where the
  original routines would, and only through the original's scroll routines.
- With the setting off (the default) the simulation is the original's, bit for bit.

## Audio

The `audio` setting chooses what the device plays. `original` (the faithful mix at its own rate,
resampled) is bit-exact with the reference; `enhanced` (the default) is a different mixer for the
same music, so it is a deviation by design. The sequencer is the original's exactly (the same
notes, tempo, loops and song changes at the same instants; `src/audio/README.md` lists the cells a
standard tracker would play differently, which are kept). What the enhanced mixer does differently:

- 8-bit samples are played at full resolution, interpolated and band-limited, with no 6-bit
  rescale, no aliasing and no 8-bit wrap-around, so it has more treble and less noise and
  distortion than the original;
- the four music channels are always all heard (the original silences the fourth while a sound
  effect plays) and are placed left, right, right, left with partial separation; the original is
  mono;
- sound effects overlap on several voices and, with `spatial_effects`, are panned by their screen
  position (the original plays one effect at a time);
- a loop that wraps no longer corrupts the first channel's volume slide (an out-of-array store of
  the original's mixer; it changes the volume of some notes of the songs GLACE and MYSTERY);
- starts and stops are de-clicked, a soft limiter keeps the sum in range;
- the tracker tick is heard one block (20 ms) earlier than in the original path, which holds
  every block back one block period;
- effect numbers of 11 and above are ignored.

## Damaged game files

The original checks nothing but the signature of an LZSS file: the size in a file's header only
reserves memory (LoadSqzFile), and a damaged file is used as it decodes. Here:

- A music file (`*.TRK`) that decodes to another size than it declares is played as it came out, as
  in the original. If it does not decode, or describes no module (no orders or more than 128,
  patterns past the 64 KiB the loader walks), the track is silent; the original would read memory
  it does not own (`assets/music.cpp`).
- An instrument whose loop starts past its own end keeps the original's mixer inside one block
  forever, and the game hangs. Here the note ends (`mix_channel`, `audio/core/mixer.cpp`). No
  shipped song has such a loop; the mix of all of them is unchanged.
- Any other file that does not decode to its declared size stops the program at the start, with a
  message that names every missing or damaged file.
