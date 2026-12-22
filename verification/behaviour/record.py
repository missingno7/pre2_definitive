#!/usr/bin/env python3
"""Record the behaviour corpus from the reference (never from the native engine).

  python verification/behaviour/record.py [--out tests/behaviour/corpus] [--depth 2]

Runs every generated scenario on the reference, notes which behaviours each one really shows
(behaviours.py), chooses a small set that shows each of them in at least --depth scenarios, and
writes their expectations (semantic.py), one file per family, with where they came from.
"""
import argparse
import collections
import datetime
import os
import re
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import behaviours
import catalog
import engines
import generate
import scenario
import semantic

# The level files a case depends on: levels 0..15 are LEVEL1..LEVELG. A copy of the game whose file differs skips the case.
LEVEL_FILE = ["LEVEL%s.SQZ" % c for c in "123456789ABCDEFG"]


# family -> every nth scenario is in the corpus, whatever it shows
KEEP = {"timing": 11, "controls": 37, "flight": 23, "idle": 24, "wind": 1, "boss_calm": 1}
# In the corpus by name: the one tick in which a comparison of the original meets its limit exactly.
KEEP_CASES = {"enemy_6x_17_k3_stomp",       # a rope walker lands at the hero's very X
              "restart_4b_00_checkpoint",   # the restart starts at the first record of the level's list
              "enemy_5b_03_k1_behind",      # a long fall lands with exactly the hard landing's speed
              "flee_8x_51_-102_+31_p4", "flee_Db_02_+53_+39_p7",        # a strike exactly 100 pixels from a wanderer
              "enemy_8x_53_k6_behind", "flee_Db_02_-48_-39_p5"}         # and exactly 60


def fnv64(path):
    h = 0xCBF29CE484222325
    with open(path, "rb") as f:
        for b in f.read():
            h = ((h ^ b) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return "%016x" % h


def job(a):
    sc, level, work, data = a
    scn, ref = os.path.join(work, sc.id + ".scn"), os.path.join(work, sc.id + ".ref")
    with open(scn, "w", newline="\n") as f:
        f.write(sc.to_scn())
    code, said = engines._run([engines.ref_exe(), "--assets", data, "--scenario", scn, "--out", ref, "--empty-above-map", "--trace-level", "full"])
    if code != 0:
        return sc, None, None, said
    with open(ref, "rb") as f:
        trace = f.read()
    os.remove(ref), os.remove(scn)
    clock = re.search(rb"^T %d:%d core .*SlowTickCount@begin=([0-9A-F]+)" % (sc.segment, sc.origin), trace, re.M)
    return (sc, behaviours.behaviours(trace, level, sc.segment, sc.origin),
            (int(clock[1], 16) if clock else 0, semantic.lines(trace, sc.segment, sc.origin)), "")


def choose(runs, depth, keep):
    """`keep` and a greedy cover: each behaviour in `depth` scenarios (or all that show it), cheapest first."""
    need = collections.Counter()
    for _, got, _ in runs:
        need.update(got)
    need = {k: min(v, depth) for k, v in need.items()}
    chosen, left = [r for r in runs if r[0].id in keep], [r for r in runs if r[0].id not in keep]
    for _, got, _ in chosen:
        for k in got:
            need[k] -= 1
    while True:
        best = max(left, key=lambda r: (sum(1 for k in r[1] if need[k] > 0) / (60 + r[0].ticks * r[0].segments), r[0].id), default=None)
        if best is None or not any(need[k] > 0 for k in best[1]):
            return chosen
        chosen.append(best)
        left.remove(best)
        for k in best[1]:
            need[k] -= 1


def case_text(sc, clock, expected):
    out = ["case %s" % sc.id, "about %s" % sc.purpose, "level %d %s" % (sc.level, "expert" if sc.expert else "beginner")]
    if sc.level in scenario.ENTRY:      # a bonus room or second part is entered from the stage before it
        src, expert, how = scenario.ENTRY[sc.level]
        out.append("from %d %s %s" % (src, "expert" if expert or sc.expert else "beginner", "warp" if len(how) == 1 else "exit"))
    if sc.spawn:
        out.append("hero %d %d" % sc.spawn)
    out.append("clock %d" % clock)
    out.append("ticks %d levels %d" % (sc.ticks, sc.segments))
    for t, vals in [(0, {"lives": 9, **sc.setup})] + list(sc.events):
        out.append("set %d %s" % (t, " ".join("%s=%d" % q for q in vals.items())))
    out += ["keys %d %d %s" % q for q in sc.keys if q[2]]
    return out + ["expect"] + expected + ["end", ""]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(engines.ROOT, "tests", "behaviour", "corpus"))
    ap.add_argument("--work", default=os.path.join(engines.ROOT, "build", "behaviour-record"))
    ap.add_argument("--ledger", default=None, help="default: ledger.tsv beside this file for a full record, else in --work")
    ap.add_argument("--data", default=os.environ.get("PRE2_GAME_DATA"))
    ap.add_argument("--jobs", type=int, default=max(2, (os.cpu_count() or 4) // 2))
    ap.add_argument("--depth", type=int, default=2)
    ap.add_argument("--sample", type=int, default=1)
    ap.add_argument("--fresh", action="store_true", help="choose anew; else every case now in the corpus stays and only what it lacks is added")
    a = ap.parse_args()
    os.makedirs(a.work, exist_ok=True)
    if a.ledger is None and a.sample == 1:
        a.ledger = os.path.join(os.path.dirname(os.path.abspath(__file__)), "ledger.tsv")
    cat = catalog.load(engines.ref_exe(), a.data, os.path.join(a.work, "catalog"))
    todo = list(generate.scenarios(cat))[::a.sample]
    runs, failed = [], []
    with ProcessPoolExecutor(a.jobs) as ex:
        for sc, got, exp, said in ex.map(job, [(s, cat[s.level, s.expert], a.work, a.data) for s in todo], chunksize=4):
            if got is None:
                failed.append((sc.id, said))
            else:
                runs.append((sc, got, exp))
    # What the names of the behaviours cannot tell apart: inputs a tick earlier or later.
    of = collections.Counter()
    keep = {sc.id for sc, *_ in runs} & KEEP_CASES
    assert a.sample > 1 or keep == KEEP_CASES, "no such scenario: %s" % (KEEP_CASES - keep)
    for sc, *_ in runs:
        if of[sc.family] % KEEP.get(sc.family, 1 << 30) == 0 and sc.family in KEEP:
            keep.add(sc.id)
        of[sc.family] += 1
    if not a.fresh and os.path.isdir(a.out):
        for f in os.listdir(a.out):
            with open(os.path.join(a.out, f), encoding="utf-8") as fh:
                keep |= {ln.split()[1] for ln in fh if ln.startswith("case ")}
    chosen = choose(runs, a.depth, keep)
    recon = subprocess.run(["git", "-C", os.environ.get("PRE2_RECON_DIR", os.path.join(engines.ROOT, "..", "pre2_recon")), "rev-parse", "HEAD"],
                           capture_output=True, text=True).stdout.strip()
    files = {os.path.basename(p).upper(): p for p in (os.path.join(a.data, n) for n in os.listdir(a.data))}
    head = ["# Prehistorik 2 behaviour corpus. Made by verification/behaviour/record.py: do not edit.",
            "# Every expectation comes from the reference, none from the native engine.",
            "# reference pre2_recon %s (C translation, 386, Sound Blaster), cells above the map empty" % recon[:12],
            "# recorded %s" % datetime.date.today().isoformat(),
            "status reference-verified"] + ["file %d %s %s" % (i, n, fnv64(files[n])) for i, n in enumerate(LEVEL_FILE)] + [""]
    os.makedirs(a.out, exist_ok=True)
    by = collections.defaultdict(list)
    for sc, got, (clock, exp) in sorted(chosen, key=lambda r: r[0].id):
        by[sc.family] += case_text(sc, clock, exp)
    for f in os.listdir(a.out):
        if f.endswith(".txt"):
            os.remove(os.path.join(a.out, f))
    for fam, text in by.items():
        with open(os.path.join(a.out, fam + ".txt"), "w", newline="\n") as f:
            f.write("\n".join(head + text))
    ledger = collections.defaultdict(list)
    picked = {sc.id for sc, *_ in chosen}
    for sc, got, _ in runs:
        for k in got:
            ledger[k].append(sc.id)
    with open(a.ledger or os.path.join(a.work, "ledger.tsv"), "w", newline="\n") as f:
        f.write("behaviour\tscenarios that show it\tcases of the corpus that show it (at most 6)\n")
        f.writelines("%s\t%d\t%s\n" % (k, len(v), " ".join(sorted(i for i in v if i in picked)[:6])) for k, v in sorted(ledger.items()))
    print("%d scenarios run, %d failed, %d behaviours, %d cases chosen, %d KiB" %
          (len(runs), len(failed), len(ledger), len(chosen), sum(os.path.getsize(os.path.join(a.out, f)) for f in os.listdir(a.out)) // 1024))
    for i, said in failed[:20]:
        print("failed", i, said)


if __name__ == "__main__":
    main()
