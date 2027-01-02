# Behaviour: generated scenarios and the corpus

Two tools for one question: does the native game behave like the original?

1. **The sweep** (`discover.py`) looks for what is wrong. It makes about 11,000 short scenarios,
   runs each on the reference and on the native engine, and compares everything: every record of
   the state, every picture, every sound command. It needs the reference build and takes about 40
   minutes.
2. **The corpus** (`tests/behaviour/corpus`) keeps what is right. It holds a chosen few hundred of
   those scenarios with the gameplay facts the reference showed. `ctest -L behaviour` replays them
   on the native game in seconds and needs neither the reference nor the DOS program.

The reference is the GOG release (docs/DEVIATIONS.md, "The floppy release's program").

## Files

| File | What it is |
|---|---|
| `scenario.py` | one scenario: level, difficulty, where the hero stands, what he has, keys over time |
| `catalog.py` | what each level contains, read from the reference (not from the decoder under test) |
| `generate.py` | the families of scenarios: every item, creature, platform, secret, cave, trap, ... |
| `engines.py` | runs both engines and compares; names every difference that is not behaviour |
| `discover.py` | the sweep |
| `semantic.py` | turns a reference trace into gameplay facts |
| `behaviours.py` | names the behaviours a run really showed (the rows of docs/BEHAVIOUR_COVERAGE.md) |
| `record.py` | records the corpus and the ledger |
| `ledger.tsv` | every behaviour seen: how many scenarios show it, and which cases of the corpus |
| `mutate.py` | breaks the game on purpose and checks that the corpus notices |
| `tests/behaviour/replay_test.cpp` | replays the corpus on the native game |

## Commands

    export PRE2_GAME_DATA=<folder with the game files> PRE2_RECON_DIR=<checkout of pre2_recon>
    python verification/behaviour/discover.py --list            # the scenarios
    python verification/behaviour/discover.py                   # the sweep; <work>/result.tsv
    python verification/behaviour/discover.py --family item --match '_3b_' --sample 5
    python verification/behaviour/record.py                     # record the corpus again
    python verification/behaviour/mutate.py --count 200         # is the corpus sensitive?
    ctest --test-dir build/... -L behaviour                     # the regression test

When a case fails, see every fact of every tick on both sides:

    pre2-behaviour-test <data> tests/behaviour/corpus/item.txt --case ID --facts
    python verification/behaviour/semantic.py ID.ref SEGMENT ORIGIN --facts

## A scenario must not set up what it is meant to show

A set-up may bring the hero to a place or give him something. It must not write the result of the
rule in question. The scenarios that left a level once wrote "level over, next stage 0Ch" into the
state, and so could not notice a wrong next stage. `mutate.py` is the check for this kind of mistake:
read its survivors, and ask of each whether a scenario should have noticed. The corpus is not the only
check: a survivor may still be caught by the long scenarios, the sweep or the unit tests.

## What is kept, and what is not

A fact is something a player could see or that decides what happens next.

| Kept | Left out |
|---|---|
| position (pixels) and speed (1/16 pixel per tick) of the hero, creatures, shots, platforms, bosses | slot numbers, record order, pointers, memory layout |
| what the hero does, stands on, carries; energy, lives, score, weapon, letters, keys | animation frames and scripts |
| which items, hidden cells and creatures of the level's lists are there, and their state | random numbers and their seeds (their effect is kept) |
| what happens, in order: sounds and music asked for, warp, respawn, life lost, level left | the sound and the picture themselves (docs/VERIFICATION.md covers them) |
| timing in ticks; the length of sequences in frames | wall time, timer phase, load times |

Creatures are named by the level's creature list (`foe12`), items, secrets and platforms by their
place in the level's lists (`item4`, `cell7`, `platform13`): data of the game's own files, not of
anybody's memory. An engine that stores these things differently only has to tell the same facts
(`facts()` in the test).

On the game-over screen the original borrows the records of the hero and the creatures for its
letters; there is no play field then, and its facts are left out of that tick.

## The corpus format

    case item_0b_04_05D
    about level 0 item 4, type 28h (letter1)     what it is for
    level 0 beginner                             (from 3 beginner warp: entered from level 3 by its warp)
    hero 1809 106                                he restarts here, as at a checkpoint
    clock 332                                    the idle animation's clock
    ticks 130 levels 1
    set 0 lives=9                                tick, values
    keys 12 45 right                             first tick, last tick, keys
    expect
    0:1 letters=2 item4=- !sound:8               facts that changed; ! = something happened
    0:10 > hero=1809,112,0,0,R                   every ten ticks: where everything is
    0:10 # 32596019                              and a hash of every fact of every tick since

So the corpus is short and readable, yet a difference in any fact of any tick is noticed.

## Where the expectations come from

Only from the reference: `record.py` never runs the native engine. Each file names the reference
commit, the configuration and the checksums of the level files. A case whose level file is another
one (the floppy release has four others) is skipped, not failed.

The two extractors, `semantic.py` on the reference's trace and `facts()` on the native state, are
written separately. They have to agree on every tick of every case, so an error in one shows.

`record.py` takes for each behaviour at least two scenarios that really showed it (`--depth`),
the shortest first; `KEEP` and `KEEP_CASES` add what the names cannot tell apart, such as the one
tick in which a limit is met exactly. Every case that is in the corpus stays in it (`--fresh`
chooses anew), so a recording only adds. Record again only when scenarios are added or a rule of the facts changes;
a failing case is never a reason to record again, since the reference has not changed.

## Adding a scenario

Add it to a family in `generate.py` (or a new `@family`), run `discover.py --match ID`, and read
the first difference. Then look for its cause: a wrong rule here, a state the game cannot reach
(a wrong scenario), or the original reading memory it never meant to read. The last kind gets a
rule in `engines.py` that names the cause and a section in docs/DEVIATIONS.md.

The starting state must be one the game can reach. Bonus rooms and second parts are entered the
way the game enters them; more than 99 lives, for instance, makes the original crash on purpose.
