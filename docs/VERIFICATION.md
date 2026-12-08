# Verification against the reference

The native engine is compared tick by tick with the verified C reconstruction
(`pre2_recon`) through the semantic traces of `verification/TRACE.md`.

## What is compared

- Reference: `pre2-ref-trace` (verification build) runs the reconstruction under the period
  machine model and writes one record per gameplay tick (`T`), per nested frame of a sequence
  (`N`: death bounce, exit/tally, cave, game-over screen) and per sequence start (`P`).
- Native: `tools/headless` (`pre2-headless`) runs the same scenario on `pre2-runtime` in logical
  time. It rebuilds the 64K DATA image from the typed `GameState`, using the labels of
  `pre2_sym.h`/`MODULE1.ASM` and the pointer conversions of STATE_MAP. It then writes the same
  records with a port of `ref_dump.c`. The tool holds no game logic.
- Each record compares these sections: core, input, player, life (FineScroll..6C0Bh), prog, cam,
  misc, audio (commands with source), and the 15 group hashes (slots, chain dots, fireflies,
  level-5 projectiles, entities, terrain, cave/proximity triggers, cells, effect sources, boss,
  level 5, level 9, flakes, map rows below MapRows). At `--trace-level full` the group lines are
  compared too (every live render slot, entity and trigger), and so are the record sequence and
  the markers.
- Input is the same on both sides: the scenario schedule is applied at tick begin (releases, then
  presses, in scan-code order, with the KeyboardIsr effects), and the pause script is applied the
  same way. `SlowTickCount@begin` and the tracer's assist taps are pinned from the reference trace
  (see Ignores).

Regression (23 scenarios, about 3 minutes):

    source tools/dev/env.sh
    cmake --build build/verification --target ref-traces   # brief reference traces, once
    python tools/headless/run_all.py                        # brief comparison
    python tools/headless/run_all.py --full                 # full: needs build/ht/ref/<name>.full
                                                            # (pre2-ref-trace --trace-level full)

## Result

All 23 scenarios compare equal at full level. Several were also compared with `--nested-full`
(every section on every nested frame): respawn, exit_tally, warp_bonus, gameover, level05 and
level09.

| Scenario | Records | Scenario | Records |
|---|---|---|---|
| level00 | 602 | level0C | 608 |
| level01 | 665 | level0D | 609 |
| level02 | 602 | level0E | 609 |
| level03 | 728 | level0F | 735 |
| level04 | 980 | respawn | 464 |
| level05 | 854 | exit_tally | 787 |
| level06 | 602 | warp_bonus | 876 |
| level07 | 728 | gameover | 452 |
| level08 | 602 | giveup | 146 |
| level09 | 603 | expert_new | 601 |
| level0A | 734 | attract (demo, 2842 ticks) | 3363 |
| level0B | 671 | | |

No UnreachableQuirk trap fired in any scenario.

## Ignores (`tools/headless/run_all.py`)

- **All scenarios.**
  - `core.SlowTickCount` (the value at the end of a tick) and `life.FrameKeptPace`. These depend
    on the timing of the reference machine (verification/README.md, "Timing-dependent fields").
    `SlowTickCount@begin` is pinned and is still compared.
  - `misc.WanderStepX/Y`. These are tick scratch of UpdateFireflies and UpdateWanderingChild,
    written before they are read (STATE_MAP class T), and are not native state.
- **level0A, level0C, level0E, level0F.** `slot#0.raw` and `hash.slots`.
  - Cause: LevelStart's FFFFh fill of RenderSlots (unresolved.md M6) goes through a stale ES. In
    these runs that ES is DATA, so the slot bytes that ResetRenderSlots does not rewrite stay FFh.
  - The ES cannot be determined statically, so the native port omits the fill. The per-slot lines
    of the other slots are still compared.
- **gameover, giveup.** `hash.slots`, the owner/script fields of slots 11..22, the link field of
  slots 31..33, and vx/vy of slots 11..12.
  - Cause: the game-over screen makes records live without writing their bodies. The image keeps
    the ResetRenderSlots zeros there, and the typed references (EntityRef, ChildScriptRef, the
    pool link) cannot hold them.
- **Assist taps** (driver input, not an ignore). The tracer sends RETURN when no tick has started
  for 3 s. Its clock includes load time (30 ms per open, 10 us per byte) and VGA bus time, which
  the native engine does not model.
  - With `--ref`, the tool replays the tap at the record where the reference first shows
    LastScanCode 1Ch or 9Ch, just before that record.
  - Without `--ref`, it uses the time rule on a clock that adds the load times and has service
    points only in frame and poll waits.

## Not covered

- The front end itself. The level scenarios use the direct start (`Game::DirectStart`), not code
  entry or mode select. attract boots natively through the title screens (RETURN taps every
  1.2 s) and lets the menu start the demo. Records start at the first gameplay tick, so the
  screens, the menu and the world-map scroll-in are not compared.
- The ending (EndSignal FFh, THEEND) has no scenario.
- Level-segment bytes past the backdrop are not compared: the decoder work area and earlier
  loads, more than 28h rows past MapRows. The VRAM word that LoadLevel pops to +2875h is also not
  compared.
- Audio PCM and frame pixels (`A`/`F` lines). Pictures are checked by eye only (picture mode:
  `pre2-headless --data D --level N [--expert] --ticks T --ppm-dir DIR --ppm-every K`, or
  `--from-start --seconds S`).
