#!/usr/bin/env python3
"""Compare two pre2 semantic traces (verification/TRACE.md).

    python verification/compare.py REFERENCE CANDIDATE [options]

Reports the first divergent record (tick), the fields that differ, and the values of those
fields over N records of context on both sides. Exit status: 0 equal, 1 different, 2 error.

Options:
  --context N            records of context before and after the divergence (default 5)
  --max-diffs K          report up to K divergent records (default 1)
  --ignore PATTERN       ignore a field: NAME, SECTION.NAME, SECTION#INDEX.NAME, or a glob
                         (fnmatch) of any;
                         repeatable (e.g. --ignore SlowTickCount --ignore 'slot.raw')
  --ignore-section PAT   ignore whole sections (glob over the section name without #index)
  --ignore-at KEY=PAT    ignore a field (as --ignore) only in the records of key KEY (SEG:TICK);
                         repeatable
  --frontend-tolerant    tolerate differing front-end/load timing: ignores SlowTickCount,
                         SlowTickCount@begin, InputLogCursor, FrameKeptPace and the audio of
                         each segment's tick 0
  --strict               also compare phase/front-end markers, F (frame) and A (PCM) lines
  --frames               also compare F (frame hash) lines
  --frames-until SEG:TICK  compare F lines only up to this key (a documented renderer limit)
  --pcm                  also compare A (PCM block) lines
  --no-nested            skip N (nested frame) records
"""
import argparse
import fnmatch
import sys

GROUP_SECTIONS = {"slot", "dot", "ffly", "l5p", "ent", "ents", "terr", "cave", "prox", "cell", "src",
                  "boss", "bossws", "l5", "l9"}
# L markers that carry gameplay meaning (the rest are front-end/diagnostic and need --strict)
GAMEPLAY_MARKERS = {"levelstart", "sequence", "levelend", "respawn", "poke", "frontend-poke"}
# sections a nested (N) record carries only with --nested-full
NESTED_DETAIL = {"life", "prog", "misc"}
TOLERANT_FIELDS = ["SlowTickCount", "SlowTickCount@begin", "InputLogCursor", "FrameKeptPace"]


class Record:
    __slots__ = ("tag", "key", "sections", "line")

    def __init__(self, tag, key, line):
        self.tag, self.key, self.sections, self.line = tag, key, {}, line

    def ident(self):
        return f"{self.tag} {self.key}"


def parse_fields(tokens):
    out = {}
    for t in tokens:
        if "=" in t:
            k, v = t.split("=", 1)
        else:
            k, v = t, ""
        if k in out:                     # repeated names (audio commands) keep their order
            n = 2
            while f"{k}~{n}" in out:
                n += 1
            k = f"{k}~{n}"
        out[k] = v
    return out


def parse(path):
    header = {"level": "brief", "nested": "brief", "full-from": "-"}
    records = []
    cur = None
    with open(path, "r", encoding="utf-8", errors="replace") as f:
        for ln, raw in enumerate(f, 1):
            line = raw.rstrip("\n")
            if not line:
                continue
            if line.startswith("#"):
                for tok in line[1:].split():
                    if "=" in tok:
                        k, v = tok.split("=", 1)
                        header[k] = v
                continue
            parts = line.split(" ")
            if len(parts) < 3:
                raise SystemExit(f"{path}:{ln}: malformed line")
            tag, key = parts[0], parts[1]
            if tag == "L":
                rec = Record(tag, key, ln)
                rec.sections[parts[2]] = parse_fields(parts[3:])
                records.append(rec)
                cur = None
                continue
            if cur is None or cur.tag != tag or cur.key != key:
                cur = Record(tag, key, ln)
                records.append(cur)
            sec = parts[2]
            # the audio section lists commands as bare tokens: keep them in order
            if sec == "audio":
                cur.sections[sec] = {"cmds": " ".join(parts[3:])}
            else:
                cur.sections[sec] = parse_fields(parts[3:])
    return header, records


def key_tuple(key):
    """seg:tick[/kind:n] -> comparable tuple (for full-from)."""
    base = key.split("/")[0]
    try:
        s, t = base.split(":")
        return int(s), int(t)
    except ValueError:
        return (-99, -99)


def detailed(header, rec):
    if rec.tag not in ("T", "P", "N"):
        return False
    if rec.tag == "N" and header.get("nested") != "full":
        return False
    if header.get("level") == "full":
        return True
    ff = header.get("full-from", "-")
    if ff != "-":
        try:
            s, t = (int(x) for x in ff.split(":"))
            return key_tuple(rec.key) >= (s, t)
        except ValueError:
            return False
    return False


class Filter:
    def __init__(self, args):
        self.fields = list(args.ignore or [])
        self.at = {}
        for spec in args.ignore_at or []:
            key, _, pat = spec.partition("=")
            self.at.setdefault(key, []).append(pat)
        if args.frontend_tolerant:
            self.fields += TOLERANT_FIELDS
        self.sections = list(args.ignore_section or [])
        self.args = args

    def keep_record(self, rec):
        a = self.args
        if rec.tag == "L":
            name = next(iter(rec.sections))
            return a.strict or name in GAMEPLAY_MARKERS
        if rec.tag == "N":
            return not a.no_nested
        if rec.tag == "F":
            if a.frames_until and key_tuple(rec.key) > key_tuple(a.frames_until):
                return False
            return a.frames or a.strict
        if rec.tag == "A":
            return a.pcm or a.strict
        if rec.tag in ("D", "V"):        # V (picture sequence): tools/headless/pictures.py
            return False
        return True

    def keep_section(self, rec, sec):
        base = sec.split("#")[0]
        if any(fnmatch.fnmatchcase(base, p) for p in self.sections):
            return False
        if self.args.frontend_tolerant and base == "audio" and rec.tag == "T" and key_tuple(rec.key)[1] == 0:
            return False
        return True

    def keep_field(self, sec, name, key=None):
        base = sec.split("#")[0]
        plain = name.split("~")[0]
        for p in self.fields + self.at.get(key, []):
            if (fnmatch.fnmatchcase(plain, p) or fnmatch.fnmatchcase(f"{base}.{plain}", p)
                    or fnmatch.fnmatchcase(f"{sec}.{plain}", p)):
                return False
        return True


def diff_records(flt, ha, ra, hb, rb):
    """List of (section, field, value_a, value_b)."""
    out = []
    both_detailed = detailed(ha, ra) and detailed(hb, rb)
    nested_both = ra.tag != "N" or (ha.get("nested") == "full" and hb.get("nested") == "full")
    names = list(ra.sections)
    for s in rb.sections:
        if s not in ra.sections:
            names.append(s)
    for sec in names:
        base = sec.split("#")[0]
        if base in GROUP_SECTIONS and not both_detailed:
            continue
        if base in NESTED_DETAIL and not nested_both:
            continue
        if not flt.keep_section(ra, sec):
            continue
        fa, fb = ra.sections.get(sec), rb.sections.get(sec)
        if fa is None or fb is None:
            out.append((sec, "(section)", "present" if fa is not None else "absent",
                        "present" if fb is not None else "absent"))
            continue
        for k in list(fa) + [k for k in fb if k not in fa]:
            if not flt.keep_field(sec, k, ra.key):
                continue
            va, vb = fa.get(k, "(absent)"), fb.get(k, "(absent)")
            if va != vb:
                out.append((sec, k, va, vb))
    return out


def value_of(rec, sec, field):
    if rec is None:
        return "-"
    s = rec.sections.get(sec)
    if s is None:
        return "(no section)"
    return s.get(field, "(absent)")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("reference")
    ap.add_argument("candidate")
    ap.add_argument("--context", type=int, default=5)
    ap.add_argument("--max-diffs", type=int, default=1)
    ap.add_argument("--ignore", action="append")
    ap.add_argument("--ignore-section", action="append")
    ap.add_argument("--ignore-at", action="append")
    ap.add_argument("--frontend-tolerant", action="store_true")
    ap.add_argument("--strict", action="store_true")
    ap.add_argument("--frames", action="store_true")
    ap.add_argument("--frames-until")
    ap.add_argument("--pcm", action="store_true")
    ap.add_argument("--no-nested", action="store_true")
    args = ap.parse_args()

    try:
        ha, ra = parse(args.reference)
        hb, rb = parse(args.candidate)
    except OSError as e:
        print(f"compare: {e}", file=sys.stderr)
        return 2
    flt = Filter(args)
    ra = [r for r in ra if flt.keep_record(r)]
    rb = [r for r in rb if flt.keep_record(r)]

    diffs = 0
    n = min(len(ra), len(rb))
    for i in range(n):
        a, b = ra[i], rb[i]
        if a.ident() != b.ident():
            print(f"record sequence diverges at record {i}: reference {a.ident()} (line {a.line}), "
                  f"candidate {b.ident()} (line {b.line})")
            lo = max(0, i - args.context)
            for j in range(lo, min(n, i + args.context + 1)):
                print(f"  {'>' if j == i else ' '} {ra[j].ident():<28} | {rb[j].ident()}")
            return 1
        d = diff_records(flt, ha, a, hb, b)
        if not d:
            continue
        diffs += 1
        print(f"first divergence: {a.ident()} (reference line {a.line}, candidate line {b.line})" if diffs == 1
              else f"divergence {diffs}: {a.ident()}")
        for sec, field, va, vb in d:
            print(f"  {sec}.{field}: reference {va}  candidate {vb}")
        # context: the same fields over neighbouring records with the same tag
        fields = [(s, f) for s, f, _, _ in d if f != "(section)"][:8]
        if fields and args.context:
            lo, hi = max(0, i - args.context), min(n, i + args.context + 1)
            print("  context (reference | candidate):")
            for j in range(lo, hi):
                if ra[j].tag not in ("T", "P", "N"):
                    continue
                vals = "  ".join(f"{s}.{f}={value_of(ra[j], s, f)}|{value_of(rb[j], s, f)}" for s, f in fields)
                print(f"  {'>' if j == i else ' '} {ra[j].ident():<24} {vals}")
        if diffs >= args.max_diffs:
            return 1
    if len(ra) != len(rb):
        longer = "reference" if len(ra) > len(rb) else "candidate"
        extra = (ra if len(ra) > len(rb) else rb)[n]
        print(f"{longer} has more records: first extra {extra.ident()} (line {extra.line}); "
              f"{len(ra)} vs {len(rb)} records")
        return 1
    if diffs:
        return 1
    print(f"equal: {n} records compared")
    return 0


if __name__ == "__main__":
    sys.exit(main())
