#!/usr/bin/env python3
"""Compare two raw PCM dumps (pre2-ref-trace --pcm, pre2-headless --pcm) block by block.

  python tools/headless/pcm.py REF.pcm NAT.pcm [--block 168] [--max N]

Both dumps hold every output block from boot (8-bit unsigned mono at the device rate, 168-byte
blocks of about 20 ms). The report gives the number of blocks on each side, the differing blocks
as ranges (with their time from boot), and whether a differing stretch is silence on one side.
Exit 0 when the dumps are byte-equal.
"""
import argparse
import sys

BLOCK_MS = 168 * 0.119


def blocks(path, n):
    data = open(path, "rb").read()
    return [data[i:i + n] for i in range(0, len(data), n)]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("ref")
    ap.add_argument("nat")
    ap.add_argument("--block", type=int, default=168)
    ap.add_argument("--max", type=int, default=10)
    a = ap.parse_args()
    r, n = blocks(a.ref, a.block), blocks(a.nat, a.block)
    print(f"{len(r)} reference blocks, {len(n)} native blocks")
    diffs, start = [], None
    for i in range(min(len(r), len(n))):
        if r[i] != n[i]:
            if start is None:
                start = i
        elif start is not None:
            diffs.append((start, i))
            start = None
    if start is not None:
        diffs.append((start, min(len(r), len(n))))
    silent = lambda b: all(x == 0x80 for x in b)
    for s, e in diffs[:a.max]:
        rs = all(silent(b) for b in r[s:e])
        ns = all(silent(b) for b in n[s:e])
        note = " (reference silent)" if rs else " (native silent)" if ns else ""
        print(f"  blocks {s}..{e - 1} differ, {s * BLOCK_MS / 1000:.2f} s .. {e * BLOCK_MS / 1000:.2f} s{note}")
    same = sum(1 for i in range(min(len(r), len(n))) if r[i] == n[i])
    print(f"{same} equal blocks, {len(diffs)} differing stretches")
    return 0 if not diffs and len(r) == len(n) else 1


if __name__ == "__main__":
    sys.exit(main())
