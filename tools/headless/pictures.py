#!/usr/bin/env python3
"""Compare the picture sequences (V lines, verification/TRACE.md "Picture sequence lines") of a
reference trace and a native trace.

  python tools/headless/pictures.py REF NAT [--max N] [--from-key SEG:TICK] [--until-key SEG:TICK] [--latch]
                                    [--skip-ring | --ring-only]

Both sides list the distinct visible pictures in the order they appear (the reference samples
at every displayed CRT frame, the native side at every publication). The sequences are aligned
(difflib); the report lists the differing stretches with their keys and logical times. Exit 0
when the hash sequences are equal.

A picture the program shows for less than one CRT frame can be absent from the reference
sequence and present in the native one; such a stretch is reported as "native only".

--latch tolerates short stretches present on one side only (docs/VERIFICATION.md "Picture
sequences"): the reference latches the CRTC start at the retrace, so it can show for a CRT frame a
page the program had not finished (or not yet flipped to), or a state the program presents for no
logical time (the native side keeps the last publication of each instant), and it never shows a
publication that lasted less than a frame. One picture anywhere; two consecutive pictures inside
a gameplay tick (in=1), where a game frame lasts three timer ticks, about three CRT frames, and
every page is checked exactly by the F lines. Those are counted and listed but do not fail. A
differing picture ("differ") or a longer one-sided stretch always fails.

--skip-ring / --ring-only select by the time windows of the native MODE and ENTER CODE screens
(RunCallbackMapScreen; the windows assume both clocks agree, i.e. timing fast). Their frame loops wait with WaitVerticalRetraceStart, which returns at once
while the retrace is still on: the tracer with a free VGA bus (timing fast) runs several frames
inside one retrace, so those screens are compared against a tracer run with --vga-bus, whose
clock in turn drifts by whole frames over the fades (docs/VERIFICATION.md "Picture sequences").
"""
import argparse
import difflib
import sys


def read(path, from_key=None, until_key=None):
    out = []
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            if not line.startswith("V "):
                continue
            p = line.split()
            fields = dict(t.split("=", 1) for t in p[3:] if "=" in t)
            out.append((p[1], fields.get("hash"), fields.get("t"), fields.get("phase", "-"), fields.get("ring") in ("mode", "code"),
                        fields.get("in") == "1"))
    if from_key:
        s0, t0 = (int(x) for x in from_key.split(":"))
        def after(k):
            s, t = (int(x) for x in k.split(":"))
            return (s, t) >= (s0, t0)
        out = [v for v in out if after(v[0])]
    if until_key:
        s1, t1 = (int(x) for x in until_key.split(":"))
        out = [v for v in out if tuple(int(x) for x in v[0].split(":")) <= (s1, t1)]
    return out


def ring_windows(nat):
    """The time windows of the native MODE / ENTER CODE screens (native V lines with ring=mode or
    ring=code), each up to the next picture that is not one of them."""
    wins, begin = [], None
    for v in nat:
        t = float(v[2])
        if v[4] and begin is None:
            begin = t
        elif not v[4] and begin is not None:
            wins.append((begin - 1.0, t))
            begin = None
    if begin is not None:
        wins.append((begin - 1.0, float("inf")))
    return wins


def select(seq, wins, inside):
    def within(t):
        return any(a <= t < b for a, b in wins)
    return [v for v in seq if within(float(v[2])) == inside]


def describe(v):
    return f"{v[0]} t={v[2]} {v[1]}" + (f" {v[3]}" if v[3] != "-" else "")


def compare(ref, nat, max_report=5, latch=False):
    a = [v[1] for v in ref]
    b = [v[1] for v in nat]
    sm = difflib.SequenceMatcher(a=a, b=b, autojunk=False)
    bad = 0
    tolerated = 0
    lines = []
    for op, i1, i2, j1, j2 in sm.get_opcodes():
        if op == "equal":
            continue
        side = ref[i1:i2] if op == "delete" else nat[j1:j2]
        if latch and op in ("delete", "insert") and (len(side) == 1 or (len(side) == 2 and all(v[5] for v in side))):
            tolerated += 1
            for v in side:
                lines.append(f"  latch: {'reference' if op == 'delete' else 'native'} only {describe(v)}")
            continue
        bad += 1
        if bad > max_report:
            continue
        kind = {"replace": "differ", "delete": "reference only", "insert": "native only"}[op]
        lines.append(f"  {kind}: ref [{i1}..{i2}) nat [{j1}..{j2})")
        for v in ref[i1:min(i2, i1 + 3)]:
            lines.append(f"    ref {describe(v)}")
        for v in nat[j1:min(j2, j1 + 3)]:
            lines.append(f"    nat {describe(v)}")
    head = f"{len(ref)} reference pictures, {len(nat)} native pictures, {bad} differing stretches"
    if latch:
        head += f", {tolerated} latch stretches"
    return bad, head, lines


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("ref")
    ap.add_argument("nat")
    ap.add_argument("--max", type=int, default=5)
    ap.add_argument("--from-key")
    ap.add_argument("--until-key")
    ap.add_argument("--latch", action="store_true", help="tolerate single-picture one-sided stretches")
    g = ap.add_mutually_exclusive_group()
    g.add_argument("--skip-ring", action="store_true", help="leave out the ring-screen windows")
    g.add_argument("--ring-only", action="store_true", help="only the ring-screen windows")
    a = ap.parse_args()
    ref, nat = read(a.ref, a.from_key, a.until_key), read(a.nat, a.from_key, a.until_key)
    if a.skip_ring or a.ring_only:
        wins = ring_windows(nat)
        ref, nat = select(ref, wins, a.ring_only), select(nat, wins, a.ring_only)
    bad, head, lines = compare(ref, nat, a.max, a.latch)
    print(head)
    for ln in lines:
        print(ln)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
