#!/usr/bin/env python3
"""Regression: run every verification scenario through pre2-headless and compare it with the
reference trace (verification/compare.py). Prints one line per scenario and exits non-zero when
any scenario differs.

  python tools/headless/run_all.py [--full] [--frames | --pictures] [--only NAME...]
  python tools/headless/run_all.py --soak TICKS [--seed N] [--only levelNN...]

Brief mode compares with build/verification/traces/<name>.trace (the reference traces of the
verification build: cmake --build build/verification --target ref-traces). --full writes full
traces and compares them with build/ht/ref/<name>.full (generate those once with pre2-ref-trace
--trace-level full). --frames also compares the F (frame hash) lines against fresh tracer runs
with --frames (build/ht/fref). --pictures compares the picture sequences (V lines) against fresh
tracer runs with --pictures (build/ht/pref; see PICTURE_RING). Native traces go to build/ht/nat.
--soak plays every level for TICKS ticks of seeded random key holds (generated scenarios in
build/ht/soak, fresh reference traces; several minutes for 3000 ticks).
The documented ignores (docs/VERIFICATION.md) are applied per scenario from IGNORES below.
"""
import argparse
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
# Where the reference tracer and the reference traces are (the verification build), and where
# this run writes. A second checkout (a git worktree) reuses the first one's references with
# PRE2_HT_BUILD=<first checkout>/build and writes to its own PRE2_HT_WORK, so two runs never
# share an output folder.
REF_BUILD = os.environ.get("PRE2_HT_BUILD") or os.path.join(ROOT, "build")
WORK = os.environ.get("PRE2_HT_WORK") or os.path.join(ROOT, "build", "ht")


def find_exe():
    # The first build tree that has the tool (override with --exe).
    for tree in ("main", "headless"):
        for name in ("pre2-headless.exe", "pre2-headless"):
            exe = os.path.join(ROOT, "build", tree, "tools", "headless", name)
            if os.path.exists(exe):
                return exe
    return None


EXE = find_exe()


def find_ref_exe():
    for name in ("pre2-ref-trace.exe", "pre2-ref-trace"):
        exe = os.path.join(REF_BUILD, "verification", "verification", name)
        if os.path.exists(exe):
            return exe
    return None


REF_EXE = find_ref_exe()
SCN = os.path.join(ROOT, "verification", "scenarios")
BRIEF_REF = os.path.join(REF_BUILD, "verification", "traces")
FULL_REF = os.path.join(REF_BUILD, "ht", "ref")
NAT = os.path.join(WORK, "nat")
FRAME_REF = os.path.join(WORK, "fref")

ORDER = (["level%02X" % i for i in range(16)] +
         ["respawn", "exit_tally", "warp_bonus", "gameover", "giveup", "expert_new", "attract",
          "fe_beginner", "fe_expert", "fe_code", "fe_castle", "fe_attract", "fe_late_year", "ending", "ending_1993",
          "boss02", "boss02_defeat", "boss08", "checkpoint", "ropes", "opening", "killed_twice"])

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
# The ending's last record is written at the stop (front-end entry), after THEEND and the intro
# picture: their loads go to SceneHeapBase, over the level data (the map hash then hashes picture
# bytes the native engine keeps elsewhere), and their button waits are unpaced busy loops whose
# PollInputState calls fill the input log up to 7FCh at the machine's loop speed
# (docs/VERIFICATION.md "Ending"). "@KEY=FIELD": ignored in that record only.
_ENDING = ["@1:60=input.InputLogCursor", "@1:60=hash.map"]
IGNORES = {"level0A": _M6, "level0C": _M6, "level0E": _M6, "level0F": _M6,
           "gameover": _GAMEOVER, "giveup": _GAMEOVER, "ending": _ENDING, "ending_1993": _ENDING}

# --pictures: the picture sequences (V lines, tools/headless/pictures.py --latch). The scenarios
# that do not start by keys start the native side at the level (no front end): compared from
# their first gameplay tick. "ring": the MODE / ENTER CODE screens are compared against a tracer
# run with --vga-bus (pictures.py, docs/VERIFICATION.md "Picture sequences"). fe_castle: its
# second MODE screen follows the CASTLE fades, over which the bus-timed tracer's clock falls one
# frame behind, so the keyed exit lands one frame apart there; the screen is checked by the
# other fe_ scenarios.
PICTURE_RING = {"fe_beginner", "fe_expert", "fe_code"}

# --frames: the last tick whose F line is compared. boss08 from 0:848: the step-table read before
# VScrollStepTable (camera.md 3.5) gives ScrollViewUp a step that leaves FineScroll at F8h, E8h,
# ...; the original then displays VRAM outside the drawn page (the CRTC start moves by FineScroll
# rows), which the scene renderer does not hold (docs/VERIFICATION.md "Pictures"). The state
# stays compared to the end.
FRAMES_UNTIL = {"boss08": "0:847"}
PICTURE_REF = os.path.join(WORK, "pref")


def ignore_args(name):
    out = []
    for ig in GLOBAL_IGNORES + IGNORES.get(name, []):
        out += ["--ignore-at", ig[1:]] if ig.startswith("@") else ["--ignore", ig]
    return out


def pictures(exe, name, data):
    """Picture sequences: native --pictures against fresh tracer runs (pictures.py --latch)."""
    scn = os.path.join(SCN, name + ".scn")
    os.makedirs(PICTURE_REF, exist_ok=True)
    ref = os.path.join(PICTURE_REF, name + ".trace")
    nat = os.path.join(NAT, name + ".ptrace")
    runs = [([REF_EXE, "--assets", data, "--scenario", scn, "--out", ref, "--pictures"], ref)]
    if name in PICTURE_RING:
        vref = os.path.join(PICTURE_REF, name + ".vga")
        runs.append(([REF_EXE, "--assets", data, "--scenario", scn, "--out", vref, "--pictures", "--vga-bus"], vref))
    for cmd, _ in runs:
        if subprocess.run(cmd, capture_output=True, text=True).returncode != 0:
            return False, "pre2-ref-trace failed"
    p = subprocess.run([exe, "--data", data, "--scenario", scn, "--trace", nat, "--pictures",
                        "--ref", os.path.join(BRIEF_REF, name + ".trace")], capture_output=True, text=True)
    if p.returncode != 0:
        return False, "headless exit %d" % p.returncode
    with open(scn, encoding="utf-8") as f:
        keys = any(ln.split()[:2] == ["start", "keys"] for ln in f)
    tool = [sys.executable, os.path.join(ROOT, "tools", "headless", "pictures.py")]
    checks = [tool + [ref, nat, "--latch", "--skip-ring"] + ([] if keys else ["--from-key", "0:0"]) +
              (["--until-key", FRAMES_UNTIL[name]] if name in FRAMES_UNTIL else [])]
    if name in PICTURE_RING:
        checks.append(tool + [runs[1][1], nat, "--latch", "--ring-only"])
    ok, msgs = True, []
    for c in checks:
        q = subprocess.run(c, capture_output=True, text=True)
        ok = ok and q.returncode == 0
        msgs.append((q.stdout + q.stderr).strip().splitlines()[0] if (q.stdout + q.stderr).strip() else "?")
    return ok, " | ".join(msgs)


SOAK_DIR = os.path.join(WORK, "soak")
SOAK_KEYS = [["right"], ["left"], ["right", "fire"], ["left", "fire"], ["right", "up"], ["left", "up"],
             ["up"], ["down"], ["fire"], [], ["right", "down"], ["look"]]


def soak_scenario(level, ticks, seed):
    """levelNN.scn with its standard pattern replaced by seeded random key holds (chunks of 4..60
    ticks), Lives poked back to 9 every 400 ticks, stopping at the front end after a game over."""
    import random
    rnd = random.Random(seed * 1000 + level)
    base = "level%02X" % level
    out = ["# generated by run_all.py --soak (seed %d) from %s.scn" % (seed, base),
           "name %s_soak" % base, "max-ticks %d" % ticks, "stop-at-frontend yes"]
    seg = 0
    with open(os.path.join(SCN, base + ".scn"), encoding="utf-8") as f:
        for ln in f:
            t = ln.split("#")[0].split()
            if not t or t[0] in ("name", "max-ticks", "hold", "stop-at-frontend"):
                continue
            if t[0] == "max-segments":
                seg = int(t[1]) - 1           # the level's segment (after a warp in)
            out.append(" ".join(t))
    for k in range(0, ticks, 400):
        out.append("poke %d %d Lives=09" % (seg, max(k, 1)))
    k = 0
    while k < ticks:
        n = rnd.randint(4, 60)
        keys = rnd.choice(SOAK_KEYS)
        if keys:
            out.append("hold %d %d-%d %s" % (seg, k, k + n - 1, " ".join(keys)))
        k += n
    os.makedirs(SOAK_DIR, exist_ok=True)
    path = os.path.join(SOAK_DIR, base + "_soak.scn")
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(out) + "\n")
    return path


def soak(exe, level, ticks, seed, data):
    scn = soak_scenario(level, ticks, seed)
    name = os.path.basename(scn)[:-4]
    ref = os.path.join(SOAK_DIR, name + ".ref")
    nat = os.path.join(SOAK_DIR, name + ".nat")
    r = subprocess.run([REF_EXE, "--assets", data, "--scenario", scn, "--out", ref, "--empty-above-map"], capture_output=True, text=True)
    if r.returncode != 0:
        return False, "pre2-ref-trace exit %d" % r.returncode
    p = subprocess.run([exe, "--data", data, "--scenario", scn, "--trace", nat, "--ref", ref], capture_output=True, text=True)
    if p.returncode != 0:
        return False, "headless exit %d: %s" % (p.returncode, (p.stderr or p.stdout).strip().splitlines()[-1:])
    c = [sys.executable, os.path.join(ROOT, "verification", "compare.py"), ref, nat] + ignore_args("level%02X" % level)
    # Random play that finishes level 0Eh runs the ending: its last record carries the same
    # artefact as the ending scenarios (_ENDING), at whatever key the stop falls on.
    with open(ref, encoding="utf-8") as f:
        lines = f.read().splitlines()
    if any(ln.startswith("L ") and " sequence kind=ending" in ln for ln in lines):
        last = [ln.split()[1] for ln in lines if ln[:2] in ("T ", "N ")][-1]
        for ig in _ENDING:
            c += ["--ignore-at", last + "=" + ig.split("=", 1)[1]]
    q = subprocess.run(c, capture_output=True, text=True)
    lines = (q.stdout + q.stderr).strip().splitlines()
    return q.returncode == 0, " | ".join(lines[:4])


def run(exe, name, full, data, frames=False):
    scn = os.path.join(SCN, name + ".scn")
    brief_ref = os.path.join(BRIEF_REF, name + ".trace")
    ref = os.path.join(FULL_REF, name + ".full") if full else brief_ref
    out = os.path.join(NAT, name + (".full" if full else ".trace"))
    if frames:
        # A fresh reference trace with F lines (pre2-ref-trace --frames, about a second each).
        os.makedirs(FRAME_REF, exist_ok=True)
        ref = brief_ref = os.path.join(FRAME_REF, name + (".full" if full else ".trace"))
        out = os.path.join(NAT, name + (".ffull" if full else ".ftrace"))
        rc = [REF_EXE, "--assets", data, "--scenario", scn, "--out", ref, "--frames"]
        if full:
            rc += ["--trace-level", "full"]
        r = subprocess.run(rc, capture_output=True, text=True)
        if r.returncode != 0:
            return False, "pre2-ref-trace exit %d" % r.returncode
    cmd = [exe, "--data", data, "--scenario", scn, "--trace", out, "--ref", brief_ref]
    if full:
        cmd += ["--trace-level", "full"]
    if frames:
        cmd += ["--frames"]
    p = subprocess.run(cmd, capture_output=True, text=True)
    if p.returncode != 0:
        return False, "headless exit %d: %s" % (p.returncode, (p.stderr or p.stdout).strip().splitlines()[-1:])
    c = [sys.executable, os.path.join(ROOT, "verification", "compare.py"), ref, out]
    if frames:
        c += ["--frames"]
        if name in FRAMES_UNTIL:
            c += ["--frames-until", FRAMES_UNTIL[name]]
    c += ignore_args(name)
    q = subprocess.run(c, capture_output=True, text=True)
    lines = (q.stdout + q.stderr).strip().splitlines()
    return q.returncode == 0, " | ".join(lines[:4])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--full", action="store_true")
    ap.add_argument("--frames", action="store_true",
                    help="also compare the pictures: fresh reference traces with F lines (build/ht/fref)")
    ap.add_argument("--pictures", action="store_true",
                    help="compare the picture sequences instead (V lines, tools/headless/pictures.py)")
    ap.add_argument("--soak", type=int, metavar="TICKS",
                    help="instead: every level for TICKS ticks of seeded random input (slow; build/ht/soak)")
    ap.add_argument("--seed", type=int, default=1, help="--soak: the random seed")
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
    if a.soak:
        for level in range(16):
            if a.only and ("level%02X" % level) not in a.only:
                continue
            ok, msg = soak(a.exe, level, a.soak, a.seed, a.data)
            bad += not ok
            print("level%02X_soak %s  %s" % (level, "PASS" if ok else "FAIL", msg), flush=True)
        sys.exit(1 if bad else 0)
    for name in a.only or ORDER:
        if a.pictures:
            ok, msg = pictures(a.exe, name, a.data)
        else:
            ok, msg = run(a.exe, name, a.full, a.data, a.frames)
        bad += not ok
        print("%-11s %s  %s" % (name, "PASS" if ok else "FAIL", msg), flush=True)
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
