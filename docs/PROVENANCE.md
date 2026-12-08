# Provenance

## Baseline

The game logic, data model and constants are translated from the matching reconstruction of
PRE2.EXE:

- Repository: https://github.com/missingno7/pre2_recon
- Commit: `314aa21537ec5cef08722405405d7ef663025fdd` (`main`, "Specification: decide the trap
  fill, close review findings, finalize readiness")

Within it, in order of authority: `src/*.ASM` and `include/RECORDS.INC` (the byte-exact
original program), `c/*.c` (the C translation, differentially equal to the ASM in 5864 cases),
`docs/specification/` (the behavioural specification), `native/` and `host/` (native codecs,
renderer, audio engine, presenter).

No file of the reconstruction is needed to build or run the game. `tools/gen_tables.py` and
`verification/` read a checkout of it offline.

## Other references

| Project | Used for | Not used for |
|---|---|---|
| https://github.com/missingno7/pre2_port (Python) | presentation ideas: interpolation, smooth camera, widescreen, transitions, touch controls, settings | gameplay rules: its timing, units and several mechanics are wrong (specification `readiness.md`) |
| https://github.com/cyxx/blues `p2` (C) | cross-checking data representations | gameplay rules; no code is copied (no licence was identified) |
| https://github.com/missingno7/skyroads_definitive | project structure, platform layer, packaging | - |

## Original game data

The original data files (`*.SQZ`, `*.TRK`) are copyrighted and are not part of this
repository. The game reads them from a folder the user supplies. `PRE2.EXE` is never read.

The constant tables of the original program (animation scripts, physics tables, entity
scripts, palettes, text) are part of the game's logic. They are generated from the
reconstruction by `tools/gen_tables.py` into `src/game/tables/`, each with its source label
and offset, and are committed.

## Reused code

Files copied from `pre2_recon` keep a header naming the file and commit they came from. See
`docs/REUSE.md` for what was reused and how.
