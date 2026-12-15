"""Run a scenario on the reference and on the native engine and compare the complete traces."""
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools", "headless"))


def _find(trees, *parts):
    for t in trees:
        for suffix in (".exe", ""):
            p = os.path.join(ROOT, "build", t, *parts) + suffix
            if os.path.exists(p):
                return p
    return None


def ref_exe():
    return os.environ.get("PRE2_REF_EXE") or _find(["verification"], "verification", "pre2-ref-trace")


def native_exe():
    return os.environ.get("PRE2_HEADLESS_EXE") or _find(["main", "audit", "headless"], "tools", "headless", "pre2-headless")


# Fields that are not behaviour (docs/VERIFICATION.md, "Ignores"): the reference machine's timer
# phase, two bytes of tick scratch, and the unread body of slot 0 left by a fill through a stale
# segment register. The slots hash covers slot 0, so full traces (every live slot printed) are
# compared instead of that one hash.
# InputLogCursor: the game records its input as (value, repeat count) pairs, the attract demos'
# format. A pair closes after 255 equal polls, and the key waits between levels poll as fast as the
# machine runs, so the number of pairs is the machine's, not the player's.
_MASKS = [(re.compile(rb"\bInputLogCursor=[0-9A-F]+"), b"InputLogCursor=-"),
          (re.compile(rb"\bSlowTickCount=[0-9A-F]+"), b"SlowTickCount=-"),
          (re.compile(rb"\bFrameKeptPace=[0-9A-F]+"), b"FrameKeptPace=-"),
          (re.compile(rb"\bWanderStep([XY])=[0-9A-F]+"), b"WanderStep\\1=-"),
          (re.compile(rb"(hash) slots=[0-9A-F]+"), b"\\1 slots=-"),
          (re.compile(rb"( slot#0 .*?) raw=[0-9A-F]+"), b"\\1 raw=-")]
_KEEP = re.compile(rb"^(?:[TPNF] .*|L \S+ (?:levelstart|sequence|levelend|respawn) ?.*)$", re.M)


_FADING = re.compile(rb"^T (\S+) life .*\bFade(?:Out|In)Active=01")
_DARK = re.compile(rb"^T (\S+) life .*\bLightsOffFlag=01")
_FINE = re.compile(rb"^T (\S+) life FineScroll=(?!0[0-9A-F]\b)")
_OVER_SLOT = re.compile(rb"^([TN] \S+ slot#(?:1[1-9]|2[0-2]|3[1-3]) .*)$")
_OVER_FIELDS = re.compile(rb"\b(owner|script|link|vx|vy)=\S+")


def legacy(lines):
    """Remove what the original takes from memory it never meant to read. Each rule names its cause;
    what it removes decides nothing later in either engine.

    - The colour fade of the dark zones steps after the frame's wait, just before the next page flip.
      The reference hashes its picture in that moment: the old page in the new colours, which nobody
      sees for longer than the machine takes to make the next page. Natively the new colours come
      with the next page. The picture is left out while a fade runs. Its step counter stays compared. Leaving a level in
      the dark fades the colours back in under the closing circle: its pictures are left out too.
    - A FineScroll outside 0..15 makes the original show video memory beside its page
      (docs/DEVIATIONS.md, "Display with FineScroll of 16 or more"): that frame's picture is left out.
    - The game-over and ending screens decode their pictures over the level map, and place its letters and
      items in slots whose other fields keep what the level left there. The map is not used
      again before the next load: its hash and those fields are left out on that screen.
    """
    fading, over, out = set(), False, []
    torn = {m[1] for m in map(_FINE.match, lines) if m}
    for m in map(_FADING.match, lines):
        if m:
            fading.add(m[1])
    dark = {m[1] for m in map(_DARK.match, lines) if m}
    for ln in lines:
        if ln.startswith(b"F "):
            seg, _, tick = ln.split(b" ", 2)[1].partition(b"/")[0].partition(b":")
            if seg + b":" + tick in torn or {seg + b":" + tick, seg + b":%d" % (int(tick) - 1)} & fading:
                continue
            if b"/exit:" in ln and seg + b":%d" % (int(tick) - 1) in dark:
                continue
        if ln.startswith(b"L ") and b" levelstart" in ln:
            over = False
        elif b"/gameover:" in ln or ln.startswith(b"L ") and b" sequence kind=ending" in ln:
            over = True
        if over and ln[:2] in (b"N ", b"T "):
            ln = re.sub(rb" map=[0-9A-F]+", b" map=-", ln)
            if _OVER_SLOT.match(ln):
                ln = _OVER_FIELDS.sub(rb"\1=-", ln)
        out.append(ln)
    return out


def normalise(data):
    lines = legacy([m.rstrip(b"\r") for m in _KEEP.findall(data)])
    data = b"\n".join(lines)
    for rx, to in _MASKS:
        data = rx.sub(to, data)
    return data


TIMEOUT = 120       # seconds: a scenario takes well under one; an endless loop of the original is a result


def _run(cmd):
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, timeout=TIMEOUT)
        return p.returncode, (p.stderr or p.stdout).strip()[-300:]
    except subprocess.TimeoutExpired:
        return -1, "no end after %d s" % TIMEOUT


def run_pair(scn, work, data, frames=True, nested=False, keep=False):
    """-> (status, detail, reference text). status: equal | known (a documented deviation) | differs | ref-failed | native-failed"""
    name = os.path.basename(scn)[:-4]
    ref, nat = os.path.join(work, name + ".ref"), os.path.join(work, name + ".nat")
    flags = ["--trace-level", "full"] + (["--frames"] if frames else []) + (["--nested-full"] if nested else [])
    code, said = _run([ref_exe(), "--assets", data, "--scenario", scn, "--out", ref, "--empty-above-map"] + flags)
    if code != 0:
        return "ref-failed", said, b""
    code, said = _run([native_exe(), "--data", data, "--scenario", scn, "--trace", nat, "--ref", ref] + flags)
    with open(ref, "rb") as f:
        rt = f.read()
    if code != 0:
        return "native-failed", said, rt
    with open(nat, "rb") as f:
        nt = f.read()
    a, b = normalise(rt), normalise(nt)
    if a == b:
        if not keep:
            os.remove(ref), os.remove(nat)
        return "equal", "", rt
    said = first_difference(a, b)
    return ("known" if _NULL_WALK.search(said) else "differs"), said, rt


# docs/DEVIATIONS.md, "Null animation walk": from its second step on the original reads its animation
# from address 0, natively the hero plays the animation he should. Everything after that may differ.
_NULL_WALK = re.compile(r" player ref/native (PlayerFrameWord=\S+ )?PlayerAnimPtr=ScreenFirstFrame\+\w+/InputAnimTable\+\w+$")


def first_difference(a, b):
    la, lb = a.split(b"\n"), b.split(b"\n")
    for x, y in zip(la, lb):
        if x != y:
            tx, ty = x.decode().split(" "), y.decode().split(" ")
            if tx[:3] == ty[:3]:
                d = ["%s/%s" % (p, q.split("=", 1)[-1]) for p, q in zip(tx[3:], ty[3:]) if p != q]
                return " ".join(tx[:3]) + " ref/native " + " ".join(d[:6])
            return "ref: %s | native: %s" % (" ".join(tx)[:140], " ".join(ty)[:140])
    return "length %d / %d records" % (len(la), len(lb))
