# Provenance and distribution boundary

Prehistorik 2 Definitive is an unofficial fan reimplementation. Prehistorik 2 is copyright Titus
Interactive or its successors in title; it is a commercial game and was never released as
freeware or under an open-source licence. [LICENSE](../LICENSE) therefore has three parts: no
licence on what reproduces the original game, the MIT License on what was written for this
project, and each third-party component under its own. This document is the record that says
which file is which.

## The boundary

| LICENSE part | What | Where |
|---|---|---|
| 1: no licence granted | the original game as reconstructed: its logic, state and constant tables, its course through start-up, menus, screens and levels, the decoders of its files, its music player and mixer, its renderer; the maps of the original program and the comparison with it; the icon | `src/game/` (without `follow_camera.*`), `src/runtime/`, `src/assets/`, `src/audio/` (without `output_stage.*`, `enhanced_engine.*`), `faithful.*`, `screens.*`, `assets.*` and `frame.*` of `src/render/`; `docs/ROUTINE_MAP.md`, `docs/STATE_MAP.md`, `docs/TABLE_MAP.md`, `tools/gen_tables.py`, `tools/tables_spec.py`, `tools/state_map/`, `tools/headless/`, `verification/`, the expected values in `tests/`; `tools/icon_grid.png` and the files generated from it |
| 2: MIT | everything written for Prehistorik 2 Definitive that does not derive from the original: the presenter (smooth movement, widescreen, transitions, fades), the modern camera, the enhanced mixer and the output stage, the interface and touch controls, the program and its platform layer, tests, tools, the Android app, build scripts and documentation | the rest of `src/`, `tests/`, `tools/`, `cmake/`, `android/`, `docs/`, `.github/` |
| 3: their own licences | Definitive Engine (including its adaptations of MIT code from this project), SDL 3, the VGA 8x8 font, the GCC runtime | [THIRD_PARTY.md](../THIRD_PARTY.md) |

The optional modes that live inside files of part 1 (the widescreen simulation, the modern
camera's place in the game's view) were written here; the files they live in stay in part 1.

The game's data files belong to none of the parts: they are not in the repository and not in a
release.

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
| https://github.com/missingno7/pre2_port (Python) | presentation ideas: interpolation, a smooth camera, widescreen, transitions, touch controls, settings; the icon | gameplay rules: its timing, units and several mechanics are wrong (specification `readiness.md`) |
| https://github.com/cyxx/blues `p2` (C) | cross-checking data representations | gameplay rules; no code is copied (no licence was identified) |
| https://github.com/missingno7/skyroads_definitive | project structure, platform layer, packaging | - |

## Original game data

The original data files (`*.SQZ`, `*.TRK`) are copyrighted and are not part of this
repository or of a release. The game reads them from a folder the user supplies. `PRE2.EXE` is
never read. The packaging scripts stage a fixed list of files and stop on anything else.

Two things of the original are in the repository, and both are in part 1 of the licence:

- **The constant tables of the original program** (animation scripts, physics tables, entity
  scripts, palettes, text). They are part of the game's logic. They are generated from the
  reconstruction by `tools/gen_tables.py` into `src/game/tables/`, each with its source label
  and offset, and are committed.
- **The icon.** `tools/icon_grid.png` is the hero's head as the game draws it (its extra-life
  picture), 19x16 pixels, taken over from `pre2_port`, where it was the window icon. `tools/make_icon.py` makes `cmake/pre2.ico`, `src/platform/icon_data.hpp`,
  `docs/release/pre2_definitive.png` and the Android launcher icons from it, with a white
  outline. It is the one piece of the game's artwork that is committed and shipped.

The pictures and the clip in `docs/media/` are the program's own output while it plays such a
copy: they show the original's artwork, as any screenshot of the game does. They are made by
`tools/capture_media.sh` from the game's recorded demo and the program's scripted self-test.

## Reused code

Files copied from `pre2_recon` keep a header naming the file and commit they came from. See
`docs/REUSE.md` for what was reused and how.

## Concerns

A holder of rights in Prehistorik 2 who has any concern about this project can open an issue at
<https://github.com/missingno7/pre2_definitive> or contact its maintainer through GitHub.
Whatever is asked will be changed or removed.
