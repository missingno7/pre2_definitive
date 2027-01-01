# Behaviour coverage

What the game does, which of it has been shown to equal the original, and which has not. Written
in December 2026 after an audit that looked for what the long scenarios of
[VERIFICATION.md](VERIFICATION.md) had missed.

The original is the GOG release, as the reconstruction runs it. "Verified" here always means: the
same situation was played on the reference and on the native game, and the results were equal. A
routine that is written, reads right and is executed by a test is not verified by that.

## How it was checked

| Means | Size | Says |
|---|---|---|
| Long scenarios and random play (VERIFICATION.md) | 35 scenarios, 32 random runs | the whole state, pictures and sound commands are equal, tick by tick |
| Generated scenarios (`verification/behaviour`) | 11,622 short ones | the same comparison, for one mechanic at a time and at its boundaries |
| The corpus (`tests/behaviour/corpus`) | 528 of them | the native game still shows the recorded gameplay facts; needs no reference |
| Deliberate faults (`mutate.py`) | 279 in the last sample | how many wrong games the corpus notices |

`verification/behaviour/ledger.tsv` lists every behaviour that was really seen (891 of them), with the
number of scenarios and the cases that show it. It is made from what the reference did, not from
what a scenario was meant to do.

## Coverage matrix

Every row is implemented. The other columns:

- **Compared**: *yes* = the generated scenarios met every case named in the row and both engines were
  equal; *partly* = some cases were not met, see the last column; *no* = never compared.
- **Corpus**: the corpus notices when it changes.

### The hero

| Behaviour | Compared | Corpus | Not met, or a remark |
|---|---|---|---|
| Run, skid, stop, creep, crouch; on ground, slopes and ice; 19 key combinations, each followed by each | yes | yes | |
| Jump: height by key time (1 to 29 ticks), second press, ceiling, corner push-out | yes | yes | |
| Strike up, ahead and low; charge; with each of the 4 weapons; a one-tick press at each phase of a jump | yes | yes | |
| Thrown weapon: flight, walls, what it hits | yes | yes | two in the air never happens, so "all 4 slots in use" is dead |
| Falls, landing bounce, hurt and its blinking, push-back | yes | yes | |
| Flight (wings): flap, glide, dive, bounce, loss by a hit | yes | yes | |
| Gliding onto a creature: bounce when slow, third fast hit kills | yes | yes | was in no test before |
| Idle fidget, out of breath, looking around (also on a platform) | yes | start of the view shift | the fidget is only a picture |
| Pause: standing, running, in the air, striking, flying, with the last life | yes | yes | was in one scenario before |

### Creatures

Kinds are the original's entity kinds. Every placed creature was approached in six ways; two of each
kind also with each weapon, flying, gliding, while transformed, and with the last life.

| Kind | What it does | Compared | Corpus | Not met, or a remark |
|---|---|---|---|---|
| 0 | drops in above the hero, walks | yes | yes | vanishing once it is 176 pixels below him |
| 1 | scenery, cannot be touched | yes | yes | |
| 2 | bobs on a rope | yes | yes | |
| 3 | comes down a rope, walks, climbs walls | yes | yes | |
| 4 | swings on a rope | yes | yes | |
| 5 | dives, then runs | yes | yes | |
| 6 | flies about the hero, flees strikes | yes | yes | also at exactly the distances (100 and 60 pixels) where it starts to flee and flees faster |
| 7 | dives at 45 degrees | yes | yes | |
| 8 | hops toward the hero | yes | yes | |
| 9 | patrols | yes | yes | |
| 10 | appears beside the hero, charges | yes | yes | going back to waiting when the ground under it goes away |
| 11 | leaps | yes | yes | |
| 12 | rolls toward the hero | yes | yes | |
| all | all 12 creature records in use at once | no | no | no scenario needs more |

### Bosses

| Behaviour | Compared | Corpus | Not met, or a remark |
|---|---|---|---|
| Level 2 and 8 (gorilla): every stage, each change between stages, hits in each stage, defeat | yes | yes | |
| ... left with exactly 0 energy he fights on; provoked and left alone he calms down and forgets | yes | yes | was in no test before |
| ... the aimed jump of the weakened boss (a window of 5 pixels in one tick) | yes | yes | |
| Level 5 (tree): its three parts, hits, falling leaves, both bounces, the right wall, the end | yes | yes | was believed tested by `level05`, which never enters the fight |
| ... entering the cave again after the fight | no | no | unresolved.md R5 |
| Level 9: all stages, hit cycle, finale | yes | yes | |
| ... one thrown weapon counting in several ticks | no | no | unresolved.md R4 |

### Things in the level

| Behaviour | Compared | Corpus | Not met, or a remark |
|---|---|---|---|
| Every placed item of every level, taken | yes | one or more of each type | |
| Item rules by energy, food pieces, lives, letters, keys, weapon, flight, score limits | yes | yes | |
| Loose items: bounce, walls, map edges, taking them | yes | yes | |
| Checkpoint, transformation, flies | yes | yes | |
| Bomb, and the item that turns creatures into food, with creatures there | yes | yes | were only taken with none there before |
| Lights off and on, in the light and in the dark; leaving in the dark | yes | yes | "on in the dark" was in no test before |
| Secret cells: struck from four sides, with each weapon, in groups | yes | yes | |
| Platforms: eight directions and falling; riding, leaving, jumping, from below | yes | yes | |
| Falling platform that has landed and goes back up | yes | yes | falling out of the map's bottom is not met |
| Rising blocks (levels 8 and 0Dh): trigger columns, the fill, a life lost meanwhile | yes | yes | |
| Cave passages: entering, refusing, flying, locked rooms | yes | yes | |
| Wind of level 0Fh: when it starts and grows (frames 440, 880, 1320), what it does to a standing, walking and jumping hero, that it starts over with a life | yes | yes | no test ran long enough before |
| Pictures of tiles, snow, flies | yes | no | presentation |

### Course of the game

| Behaviour | Compared | Corpus | Not met, or a remark |
|---|---|---|---|
| Losing a life in each way, at each number of lives; game over; giving up | yes | yes | |
| Lives for points, the limit of 99 | yes | yes | more than 99: see finding 6 |
| Every exit and warp of every level, touched; the key or the boss that opens it; the tally; where it leads | yes | yes | levels 1 to 5 and 7 only by a set-up end before, see finding 5 |
| What a lost life gives back: weapons, wings, grenade and bomb; every other item stays taken | yes | yes | |
| Secrets found: forgotten by the next stage and by level 0Ah, counted on in the other bonus rooms | yes | yes | was in no test before |
| What carries over: items, darkness, flight, score | yes | yes | the end itself is set up in these |
| The ending | yes | yes | up to THEEND; the front end after it in VERIFICATION.md |
| Level 0 to 0Fh, beginner and expert where they exist | yes | yes | |
| Titles, menu, codes, map, demo, the late-year credits page | partly | no | VERIFICATION.md; CASTLE by one route only |
| Credits by key, intro by key | no | no | needs a date or keys no scenario gives |
| Camera: follows, rest band, locks, shake | yes | position of the view | a forward index past the step table stops the program (DEVIATIONS.md) |
| Joystick | no | no | the original's port reading was never run in any test; the native pad has its own code |

### Data

| Assumption | Checked | Result |
|---|---|---|
| All 51 files decode to the same bytes as the original's decoder | `tests/assets` | yes |
| Damaged and short files are reported, never read past | `assets_damaged_files` | yes |
| The tables in the program equal those in the GOG PRE2.EXE | table generation, `game_tables_agree` | yes |
| The floppy release has the same data format and tables | byte comparison of both programs and all level files | yes, apart from moved addresses and the four level files |
| The floppy release's levels play correctly | 462 generated scenarios on levels 3, 4, 7, 0Dh with those files | equal to the reference with the same files |
| Level data stays inside the model | bounds checks and comparisons | No recorded route hit a stop. See the [limits and open bounds](open-questions.md#bounds-still-worth-checking). |

## Findings

By importance. None is a wrong rule in the native game: **no gameplay difference was found**. What was
found were wrong beliefs about the tests, faults of the tools, and unexplained places.

1. **The fight of level 5 had never been compared.** VERIFICATION.md said `level05` covers it; that
   run never enters the cave passage behind which the fight starts. It is equal. Corrected.
2. **What lies above the map is not defined by the game.** A cell above row 0 wraps to the end of a
   memory segment: rest of a file, saved blocks, or the music, if there is a Sound Blaster. It
   decides gameplay (where loose food lands, how a dropped creature falls). This was the unexplained
   failure of the level 9 random run. The tracer can clear the post-backdrop read window to match
   the game on the generated routes. [Cells above the map](DEVIATIONS.md#cells-above-the-map)
3. **GOG and floppy are two revisions of the program**, not one program with two wrappers. Four
   gameplay places differ (exit item at the top, the map's right edge, the club at the tally, sprite
   9Ch). The floppy program tests itself inside gameplay code, so a cracked copy can misbehave in
   ways that are no rule of the game. Two of the four looked like arbitrary tests in our
   code; the comments there now say what they are for. DEVIATIONS.md, "The floppy release's program".
4. **Behaviours in no test at all**: gliding onto a creature, switching the lights on in the dark,
   a landed platform going back up, the weakened boss's aimed jump, pause in anything but a run.
   All equal; now in the corpus.
5. **Tests that were given their answer.** The scenarios made to leave a level, the long ones included,
   wrote "this level is over" into the state, and for levels 2 and 6, which have a second part, also
   the number of the stage that follows. Some item scenarios did touch an exit, but none in levels 1
   to 5 and 7. That level 2 leads to its second part was therefore assumed and never compared. A
   deliberate fault showed it: the rule could be broken and no test noticed. The family `leave` now
   takes the key or beats the boss and walks out. Equal in every level.
6. **The limit of 99 lives is a trap for cheaters.** With more the original overwrites its own
   sprite routine. The code had a stop there without saying why; `increment_player_lives` explains
   it. Play cannot get there.
7. **Faults of the tools** (VERIFICATION.md, "Defects found"): rope dots not recorded after a cave
   passage, a link in records that have none, the clock not set in a cut-off last tick, a RETURN held too
   long after a tally, and a wrong start value for the hashes in TRACE.md. Fixed.
8. **The joystick's port reading is the one part of the original's input that was never run**, here or in the
   reconstruction.

## What is kept, dropped, changed, open

| Class | What |
|---|---|
| **Preserved**: gameplay | every row above marked *yes*; also the oddities that players can meet (DEVIATIONS.md names them) |
| **Dropped**: the machine | memory layout, record order, registers, video pages, load times, speed of the machine. No expectation of the corpus mentions them |
| **Changed on purpose** | cells above the map are empty; pictures outside the drawn page are not shown; damaged files are reported; the options of DEVIATIONS.md, all off by default |
| **Open** | the list below |

## What remains uncertain

- **States that no scenario met**: those named in the tables above. They are written from the original's
  code like everything else, but only read, not compared.
- **The reference is a translation.** It was itself checked against the original's machine code
  (5864 cases in pre2_recon). An error made there and copied here would not show.
- **Random numbers**: each generated scenario runs with one seed; only `anywhere` and the random play
  use others.
- **The corpus is a sample.** It holds about 5 % of the generated scenarios. In the last test it
  noticed 206 of 279 deliberate faults. The other 73 were read one by one: 40 are caught by the long
  scenarios, the sweep or the unit tests; 33 show in no gameplay fact (values overwritten, limits
  the shipped levels never reach, pictures, the widescreen branches). MODERNIZATION.md, "After the
  phase", has the list by kind. The weakness that remains is a limit that is off by one: the cases of
  such limits are those of the faults that were sampled, not of every limit in the code.
  Run the sweep after any change of gameplay code, not only the corpus.
- **The cracked floppy program** was compared as code and data, not played. Which of its known bugs
  come from its broken self-checks is not analysed.
- **The optional widescreen simulation** has no original to compare with (VERIFICATION.md).
