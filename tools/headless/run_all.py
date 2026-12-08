#!/usr/bin/env python3
"""Regression: run every verification scenario through pre2-headless and compare it with the
reference trace (verification/compare.py). Prints one line per scenario and exits non-zero when
any scenario differs.

  python tools/headless/run_all.py [--full] [--only NAME...] [--keep-going]

Brief mode compares with build/verification/traces/<name>.trace (the reference traces of the
verification build). --full writes full traces and compares them with build/ht/ref/<name>.full
(generate those once with pre2-ref-trace --trace-level full). Native traces go to build/ht/nat.
The documented ignores (docs/VERIFICATION.md) are applied per scenario from IGNORES below.
"""
import argparse
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
def find_exe():
    # The first build tree that has the tool (override with --exe).
    for tree in ("main", "headless"):
        for name in ("pre2-headless.exe", "pre2-headless"):
            exe = os.path.join(ROOT, "build", tree, "tools", "headless", name)
            if os.path.exists(exe):
                return exe
    return None


EXE = find_exe()
SCN = os.path.join(ROOT, "verification", "scenarios")
BRIEF_REF = os.path.join(ROOT, "build", "verification", "traces")
FULL_REF = os.path.join(ROOT, "build", "ht", "ref")
NAT = os.path.join(ROOT, "build", "ht", "nat")

ORDER = (["level%02X" % i for i in range(16)] +
         ["respawn", "exit_tally", "warp_bonus", "gameover", "giveup", "expert_new", "attract"])

# Documented reference-side differences (docs/VERIFICATION.md "Ignores"). Keep this list short and
# justified; never add an entry to make a native defect disappear.
# Timing-dependent fields (verification/README.md "Timing-dependent fields"): the in-tick advance
# of the BIOS slow tick and the timer phase against the frame pace depend on the reference
# machine's timing. SlowTickCount@begin stays compared (pinned from the reference).
GLOBAL_IGNORES = ["core.SlowTickCount", "life.FrameKeptPace",
                  # Tick scratch of UpdateFireflies / UpdateWanderingChild, written before read
                  # (STATE_MAP class T, not native state).
                  "misc.WanderStepX", "misc.WanderStepY"]
# unresolved.md M6: LevelStart's FFFFh fill of RenderSlots goes through a stale ES, which is DATA
# in these runs: the bytes ResetRenderSlots does not rewrite stay FFh (slot 0 body). The ES is
# not statically determined; the native port omits the fill.
_M6 = ["slot#0.raw", "hash.slots"]
# The game-over screen makes records live without writing their bodies: the image keeps the
# ResetRenderSlots zeros (child owner/script, pool link 0000h), which the
# native typed references cannot hold (STATE_MAP "Render slot aliasing").
_GAMEOVER = ["hash.slots", "slot#1[1-9].owner", "slot#1[1-9].script", "slot#2[0-2].owner",
             "slot#2[0-2].script", "slot#3[1-3].link", "slot#1[12].vx", "slot#1[12].vy"]
IGNORES = {"level0A": _M6, "level0C": _M6, "level0E": _M6, "level0F": _M6,
           "gameover": _GAMEOVER, "giveup": _GAMEOVER}


def run(exe, name, full, data):
    scn = os.path.join(SCN, name + ".scn")
    brief_ref = os.path.join(BRIEF_REF, name + ".trace")
    ref = os.path.join(FULL_REF, name + ".full") if full else brief_ref
    out = os.path.join(NAT, name + (".full" if full else ".trace"))
    cmd = [exe, "--data", data, "--scenario", scn, "--trace", out, "--ref", brief_ref]
    if full:
        cmd += ["--trace-level", "full"]
    p = subprocess.run(cmd, capture_output=True, text=True)
    if p.returncode != 0:
        return False, "headless exit %d: %s" % (p.returncode, (p.stderr or p.stdout).strip().splitlines()[-1:])
    c = [sys.executable, os.path.join(ROOT, "verification", "compare.py"), ref, out]
    for ig in GLOBAL_IGNORES + IGNORES.get(name, []):
        c += ["--ignore", ig]
    q = subprocess.run(c, capture_output=True, text=True)
    lines = (q.stdout + q.stderr).strip().splitlines()
    return q.returncode == 0, " | ".join(lines[:4])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--full", action="store_true")
    ap.add_argument("--only", nargs="*")
    ap.add_argument("--data", default=os.environ.get("PRE2_GAME_DATA"))
    ap.add_argument("--exe", default=EXE, help="pre2-headless (default: build/main, then build/headless)")
    a = ap.parse_args()
    if not a.data:
        sys.exit("set PRE2_GAME_DATA or pass --data")
    if not a.exe:
        sys.exit("pre2-headless is not built (cmake --build build/main), or pass --exe")
    os.makedirs(NAT, exist_ok=True)
    bad = 0
    for name in a.only or ORDER:
        ok, msg = run(a.exe, name, a.full, a.data)
        bad += not ok
        print("%-11s %s  %s" % (name, "PASS" if ok else "FAIL", msg), flush=True)
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
