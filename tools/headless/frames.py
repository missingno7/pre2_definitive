#!/usr/bin/env python3
"""Picture comparison helper (docs/VERIFICATION.md "Pictures").

Runs one scenario on both sides with frame hashes (pre2-ref-trace --frames, pre2-headless
--frames), lists the ticks whose F lines differ as ranges, and with --ppm dumps the pictures of
the first differing ticks of both sides plus a diff picture (differing pixels in red over a
dimmed reference) and the bounding box of the difference.

  python tools/headless/frames.py NAME [--ppm N] [--ticks S:T,...] [--extra ARGS]

Output under build/ht/frames/<name>/.
"""
import argparse
import os
import struct
import zlib
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import run_all  # noqa: E402

ROOT = run_all.ROOT
OUT = os.path.join(ROOT, "build", "ht", "frames")


def read_ppm(path):
    with open(path, "rb") as f:
        data = f.read()
    parts = data.split(b"\n", 3)
    w, h = (int(x) for x in parts[1].split())
    return w, h, parts[3]


def write_ppm(path, w, h, rgb):
    with open(path, "wb") as f:
        f.write(b"P6\n%d %d\n255\n" % (w, h))
        f.write(bytes(rgb))


def write_png(path, w, h, rows):
    def chunk(t, data):
        c = t + data
        return struct.pack(">I", len(data)) + c + struct.pack(">I", zlib.crc32(c) & 0xFFFFFFFF)
    raw = b"".join(b"\x00" + r for r in rows)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def frame_lines(path):
    out = {}
    order = []
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            if line.startswith("F "):
                p = line.split()
                out[p[1]] = " ".join(p[3:])
                order.append(p[1])
    return order, out


def ranges(keys):
    """Consecutive runs (same segment, consecutive ticks) as strings."""
    res = []
    start = prev = None
    nested = {}
    for k in keys:
        if "/" in k:                     # N record: "seg:tick/kind:n", grouped per tick and kind
            base, kind = k.split("/")
            nested.setdefault((base, kind.split(":")[0]), []).append(int(kind.split(":")[1]))
            continue
        s, t = (int(x) for x in k.split(":"))
        if prev and prev[0] == s and prev[1] + 1 == t:
            prev = (s, t)
            continue
        if start:
            res.append(f"{start[0]}:{start[1]}" + (f"..{prev[1]}" if prev != start else ""))
        start = prev = (s, t)
    if start:
        res.append(f"{start[0]}:{start[1]}" + (f"..{prev[1]}" if prev != start else ""))
    for (base, kind), ns in nested.items():
        res.append(f"{base}/{kind}:{min(ns)}..{max(ns)}({len(ns)})")
    return res


def diff_picture(name, key, d):
    f = key.replace(":", "_").replace("/", "_")
    s, t = f.split("_", 1)
    a = os.path.join(d, "ref", f"{name}_{f}.ppm")
    b = os.path.join(d, "nat", f"{name}_{f}.ppm")
    if not (os.path.exists(a) and os.path.exists(b)):
        return "missing ppm"
    wa, ha, pa = read_ppm(a)
    wb, hb, pb = read_ppm(b)
    if (wa, ha) != (wb, hb):
        return f"size {wa}x{ha} vs {wb}x{hb}"
    out = bytearray(len(pa))
    x0, y0, x1, y1, n = wa, ha, -1, -1, 0
    for i in range(0, len(pa), 3):
        if pa[i:i + 3] != pb[i:i + 3]:
            out[i:i + 3] = b"\xff\x00\x00"
            p = i // 3
            x, y = p % wa, p // wa
            x0, y0, x1, y1 = min(x0, x), min(y0, y), max(x1, x), max(y1, y)
            n += 1
        else:
            out[i], out[i + 1], out[i + 2] = pa[i] // 3, pa[i + 1] // 3, pa[i + 2] // 3
    write_ppm(os.path.join(d, f"diff_{s}_{t}.ppm"), wa, ha, out)
    # reference | native | diff side by side, 2x
    rows = []
    for y in range(ha):
        row = bytearray()
        for buf in (pa, pb, out):
            for x in range(wa):
                row += bytes(buf[(y * wa + x) * 3:(y * wa + x) * 3 + 3]) * 2
        rows += [bytes(row), bytes(row)]
    write_png(os.path.join(d, f"cmp_{s}_{t}.png"), wa * 6, ha * 2, rows)
    if not n:
        return "equal pictures"
    return f"{n} px in x {x0}..{x1} y {y0}..{y1}"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("name")
    ap.add_argument("--ppm", type=int, default=0, help="dump the first N differing ticks")
    ap.add_argument("--ticks", default="", help="dump these SEG:TICK keys (comma list)")
    ap.add_argument("--data", default=os.environ.get("PRE2_GAME_DATA"))
    a = ap.parse_args()
    d = os.path.join(OUT, a.name)
    os.makedirs(os.path.join(d, "ref"), exist_ok=True)
    os.makedirs(os.path.join(d, "nat"), exist_ok=True)
    ref = os.path.join(d, "ref.trace")
    nat = os.path.join(d, "nat.trace")
    scn = os.path.join(run_all.SCN, a.name + ".scn")

    def run_both(ticks):
        rc = [run_all.REF_EXE, "--assets", a.data, "--scenario", scn, "--out", ref, "--frames"]
        nc = [run_all.EXE, "--data", a.data, "--scenario", scn, "--trace", nat, "--ref", ref, "--frames"]
        if ticks:
            rc += ["--ppm-dir", os.path.join(d, "ref"), "--ppm-ticks", ticks]
            nc += ["--frame-ppm-dir", os.path.join(d, "nat"), "--frame-ppm-ticks", ticks]
        subprocess.run(rc, check=True, capture_output=True)
        subprocess.run(nc, check=True, capture_output=True)

    run_both(a.ticks)
    oa, fa = frame_lines(ref)
    _, fb = frame_lines(nat)
    bad = [k for k in oa if fa.get(k) != fb.get(k)]
    print(f"{a.name}: {len(oa)} frames, {len(bad)} differ" + (": " + " ".join(ranges(bad)) if bad else ""))
    want = a.ticks.split(",") if a.ticks else bad[:a.ppm]
    if want and not a.ticks:
        run_both(",".join(want))
    for k in want:
        if k:
            print(f"  {k}: {diff_picture(a.name, k, d)}")


if __name__ == "__main__":
    main()
