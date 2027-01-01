#!/usr/bin/env python3
"""Run generated behaviour scenarios on the reference and on the native engine (both must be
built: verification/README.md) and report every difference.

  python verification/behaviour/discover.py [--family NAME...] [--match REGEX] [--sample N]
      [--jobs N] [--work DIR] [--keep] [--list] [--nested]

Compared per tick: the full state (every live object), the picture, the sound commands, the order
of events. The result goes to WORK/result.tsv; traces of scenarios that differ stay in WORK.
"""
import argparse
import collections
import os
import re
import sys
import time
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import catalog
import engines
import generate


def job(a):
    sc, work, data, nested, keep = a
    scn = os.path.join(work, sc.id + ".scn")
    with open(scn, "w", newline="\n") as f:
        f.write(sc.to_scn())
    status, detail, _ = engines.run_pair(scn, work, data, nested=nested, keep=keep)
    return sc, status, detail


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--family", nargs="*")
    ap.add_argument("--match")
    ap.add_argument("--sample", type=int, default=1, help="run every Nth scenario")
    ap.add_argument("--jobs", type=int, default=max(2, (os.cpu_count() or 4) * 5 // 8),
                    help="maximum simultaneous runs, including catalogue setup")
    ap.add_argument("--work", default=os.path.join(engines.ROOT, "build", "behaviour"))
    ap.add_argument("--data", default=os.environ.get("PRE2_GAME_DATA"))
    ap.add_argument("--keep", action="store_true")
    ap.add_argument("--nested", action="store_true", help="compare the whole state in nested frames too")
    ap.add_argument("--list", action="store_true")
    a = ap.parse_args()
    if not a.data or not engines.ref_exe() or not engines.native_exe():
        sys.exit("needs PRE2_GAME_DATA, pre2-ref-trace and pre2-headless (verification/behaviour/README.md)")
    cat = catalog.load(engines.ref_exe(), a.data, os.path.join(a.work, "catalog"), jobs=a.jobs)
    todo = [s for s in generate.scenarios(cat, a.family) if not a.match or re.search(a.match, s.id)][::a.sample]
    assert len({s.id for s in todo}) == len(todo), "duplicate scenario id"
    if a.list:
        for s in todo:
            print("%-40s %s" % (s.id, s.purpose))
        print(len(todo), "scenarios", dict(collections.Counter(s.family for s in todo)))
        return
    os.makedirs(a.work, exist_ok=True)
    t0, count, bad = time.time(), collections.Counter(), []
    # Each worker waits for the reference and native executables in turn.
    with ThreadPoolExecutor(a.jobs) as ex, open(os.path.join(a.work, "result.tsv"), "w") as out:
        for sc, status, detail in ex.map(job, [(s, a.work, a.data, a.nested, a.keep) for s in todo]):
            count[sc.family, status] += 1
            out.write("%s\t%s\t%s\t%s\n" % (sc.id, sc.family, status, detail.replace("\n", " ")))
            if status not in ("equal", "known"):
                bad.append((sc, status, detail))
    for fam in sorted({f for f, _ in count}):
        print("%-16s %s" % (fam, "  ".join("%s %d" % (s, count[fam, s]) for s in ("equal", "known", "differs", "native-failed", "ref-failed") if count[fam, s])))
    for sc, status, detail in bad[:40]:
        print("%-9s %s: %s" % (status, sc.id, detail[:260]))
    print("%d scenarios, %d not equal, %.0f s" % (len(todo), len(bad), time.time() - t0))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
