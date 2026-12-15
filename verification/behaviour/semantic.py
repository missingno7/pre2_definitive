"""From a full trace of the oracle to gameplay facts: what the corpus stores and the native replay
(tests/behaviour/replay_test.cpp, the same rules in C++) must reproduce.

Nothing of the original's layout survives here: creatures are named by the level's creature list,
items, hidden cells and platforms by their place in the level's lists, positions are pixels,
speeds 1/16 pixel per tick. Slot numbers, pointers, animation frames, random numbers, timers of
the presentation, the picture and the sound data are left out (README.md, "What is kept").

A run becomes lines:
    S:T k=v ...  !event ...   facts that changed in this tick (S = level visited, T = tick in it)
    S:T > k=v ...             every KEYTICK ticks: where everything is
    S:T # hhhhhhhh            with it: a hash over every fact of every tick since the last one
"""
import re

KEYTICK = 10
ACTIONS = ("idle", "run", "jump", "strike", "creep", "crouch", "strike-up", "strike-low", "hurt")
SEQUENCES = {"exit": "exit", "warp": "warp", "warpreturn": "warp-back", "respawn": "respawn", "lifelost": "life-lost", "ending": "ending"}
WATCH = 160          # platforms are listed when this near to the hero (all of them are hashed)


def s16(v):
    return v - 0x10000 if v & 0x8000 else v


def itype(frame):
    """The item's type: what it is and does (items-and-scoring.md). Sprite numbers start at 35h."""
    return ((frame & 0x1FFF) - 0x35) & 0x1FFF


class Tick:
    """One T record: the facts as {key: value}, split by how the corpus shows them."""
    def __init__(self, sections, over=False, ending=False):
        s = self.s = sections
        h = lambda sec, k: int(s[sec][k], 16)      # noqa: E731
        ev, mo, hi = self.event, self.motion, self.hidden = {}, {}, {}
        px, py = s16(h("player", "PlayerX")), s16(h("player", "PlayerY"))
        action = h("player", "CurrentAnimId")
        ev["action"] = ACTIONS[action] if action < len(ACTIONS) else "none"
        ev["air"] = {0: "0", 1: "1", 2: "0"}.get(h("life", "AirborneFlag"), "above")
        ev["ride"] = str(h("life", "PlayerOnPlatform"))
        ev["fly"] = str(h("life", "PlayerAltModeFlag"))
        ev["glide"] = str(int(h("life", "PlayerAirFlags") != 0))      # soaring: speed and pitch instead of actions
        ev["hurt"] = str(int(h("player", "PlayerHurtTimer") != 0))
        ev["lives"], ev["energy"], ev["food"] = (str(h("prog", "Lives")), str(h("prog", "Energy")), str(h("life", "EnergyPieces")))
        ev["score"] = str(h("prog", "ScoreHigh") << 16 | h("prog", "ScoreLow"))
        ev["bonus-lives"] = str(h("prog", "ExtraLifeBlocks"))
        ev["weapon"] = str(h("prog", "PlayerWeaponType"))
        ev["letters"], ev["keys"] = ("%X" % h("prog", "BonusLetterMask"), "%X" % h("prog", "SpecialItemMask"))
        ev["items"], ev["secrets"] = (str(h("prog", "LevelItemsCollected")), str(h("prog", "SecretCellsRevealed")))
        ev["totals"] = "%d,%d" % (h("prog", "LevelItemTotal"), h("prog", "SecretCellTotal"))     # what the tally counts against
        ev["checkpoint"] = "%d,%d" % (h("prog", "CheckpointX"), h("prog", "CheckpointY"))
        ev["transformed"] = str(int(h("life", "EnemyTransformTimer") != 0))
        ev["dark"] = str(h("life", "LightsOffFlag"))
        ev["locked"] = str(h("life", "ScrollFollowGate"))
        mo["hero"] = "%d,%d,%d,%d,%s" % (px, py, s16(h("player", "PlayerVelX")), s16(h("player", "PlayerVelY")),
                                         "L" if h("player", "PlayerFacing") & 0x80 else "R")
        mo["view"] = "%d,%d" % (h("cam", "CameraCol") * 16, h("cam", "CameraRow") * 16 + h("life", "FineScroll"))
        hi["timers"] = ",".join(str(h(*k)) for k in (("player", "PlayerHurtTimer"), ("life", "AttackRecoveryTimer"), ("life", "ChargeLevel"),
                                                     ("life", "EnemyTransformTimer"), ("life", "LandingBlockTimer"), ("life", "JumpCooldown")))
        hi["flight"] = ",".join(str(h(*k)) for k in (("prog", "AltMomentumStep"), ("life", "MomentumCounter"), ("life", "StrokeCounter")))
        for i, f in s["src"].items():
            ev["item%d" % i] = "%X" % itype(int(f["f"], 16))
        for i, f in s["cell"].items():
            t = int(f["timer"], 16)
            ev["cell%d" % i] = "%s%d" % ("armed" if t & 0x80 else "closed", t & 0x3F if t & 0x80 else 0)
        for i, f in s["prox"].items():
            ev["block%d" % i] = {"FFFF": "done", "FFFE": "rising%d" % int(f["steps"], 16)}.get(f["state"], "armed")
        if not over and not ending:
            hi["map"] = s["hash"]["map"]            # every tile of the level: secret cells, risen blocks
        for i, f in s["ent"].items():
            hi["creature%d" % i] = "%s:%s" % (f["flags"], f["hp"])
        foes, shots, loot = [], [], []
        # The game-over screen draws its letters and items with the play field's sprite records (the
        # hero's too) and its own view, bobbing until a key: after it there is no play field.
        if over:
            mo.clear()
        for i, f in ({} if over else s["slot"]).items():
            x, y = s16(int(f["x"], 16)), s16(int(f["y"], 16))
            fr = int(f["f"], 16) & 0x1FFF
            if 11 <= i <= 22 and "owner" in f:
                foes.append((int(f["owner"][1:]) if f["owner"][0] == "E" else 999, x, y, f))
            elif 2 <= i <= 5 and "kind" in f:
                shots.append((int(f["kind"], 16), x, y, s16(int(f["vx"], 16)), s16(int(f["vy"], 16))))
            elif 23 <= i <= 54 and s16(int(f["life"], 16)) > 0:
                loot.append(("food" if 0x46 <= fr <= 0x49 else "%X" % itype(fr), x, y))
            elif 98 <= i <= 102:
                mo["leaf%d" % (i - 98)] = "%d,%d" % (x, y)
            elif 103 <= i <= 107:
                hi["part%d" % (i - 103)] = "%d,%d" % (x, y)
        seen = {}
        for e, x, y, f in sorted(foes, key=lambda q: q[:3]):
            n = seen[e] = seen.get(e, 0) + 1
            name = "foe%d%s" % (e, "" if n == 1 else "." + str(n))
            state = int(f["state"], 16)
            ev[name] = "%s,hp%d" % ("dying" if state == 0xFF else state, int(f["hp"], 16))
            mo[name + "@"] = "%d,%d,%s" % (x, y, "L" if int(f["vx"], 16) & 0x8000 else "R")
        for n, q in enumerate(sorted(shots)):
            mo["shot%d" % n] = "%d:%d,%d,%d,%d" % q
        if loot:
            mo["loot"] = str(len(loot))
            hi["loot"] = " ".join("%s:%d,%d" % q for q in sorted(loot))
        for i, f in s["terr"].items():
            x, y = s16(int(f["x"], 16)), s16(int(f["y"], 16))
            hi["platform%d" % i] = "%d,%d" % (x, y)
            if not over and abs(x - px) <= WATCH:
                mo["platform%d" % i] = "%d,%d" % (x, y)
        if h("boss", "BossState") != 0xFF:
            ev["boss"] = "%d,hp%d" % (h("boss", "BossState"), s16(h("boss", "BossEnergy")))
            mo["boss@"] = "%d,%d" % (s16(h("boss", "BossX")), s16(h("boss", "BossY")))
        if h("core", "CurrentLevel") == 5 and h("l5", "Level5HitsLeft"):     # set when the fight starts
            ev["tree"] = "%d,hp%d" % (h("l5", "Level5Phase"), h("l5", "Level5HitsLeft"))
            mo["tree@"] = "%d,%d,%d" % (h("l5", "Level5StepTimer"), h("l5", "Level5StepsLeft"), h("l5", "Level5HitRecoil"))
        if h("core", "CurrentLevel") == 9:
            stage = s["l9"]["Level9ScheduleCursor"].partition("+")[2]
            ev["idol"] = "%d,hp%d" % (int(stage or "0", 16) // 4, h("l9", "Level9BossEnergy"))
            hi["idol"] = "%d,%d" % (h("l9", "Level9RepeatsLeft"), h("l9", "Level9HitCycle"))


_INDEXED = ("slot", "ent", "terr", "cell", "src", "prox")


def ticks(trace):
    """The trace's events in order: ("start", seg, level, lives) and ("tick", seg, tick, Tick, notes)."""
    secs, notes, sounds, frames = None, [], [], {}
    for raw in trace.splitlines():
        ln = raw.decode()
        tag = ln[:2]
        if tag == "L ":
            _, key, what, *rest = ln.split(" ", 3)
            f = dict(p.split("=", 1) for p in rest[0].split() if "=" in p) if rest else {}
            if what == "levelstart":
                yield "start", int(key.split(":")[0]), int(f["CurrentLevel"], 16), int(f["ExpertMode"], 16)
            elif what == "sequence":
                notes.append("!" + SEQUENCES[f["kind"]])
            elif what == "levelend":
                notes.append("!leave:%d" % int(f["CurrentLevel"], 16))
            elif what == "end" and f["reason"] == "frontend":
                yield "menu", 0, 0, 0
        elif tag == "N " and " core " in ln:
            kind = ln.split(" ", 2)[1].split("/")[1].split(":")[0]
            frames[kind] = frames.get(kind, 0) + 1
        elif tag in ("N ", "P ") and " audio n=" in ln:
            sounds += ln.split()[4:]
        elif tag == "T ":
            _, key, name, *rest = ln.split(" ", 3)
            rest = rest[0] if rest else ""
            base, _, idx = name.partition("#")
            if name == "core":
                secs = {k: {} for k in _INDEXED}
            if base in _INDEXED:
                secs[base][int(idx)] = dict(p.split("=", 1) for p in rest.split())
            elif name == "audio":
                sounds += rest.split()[1:]
            elif name == "hash":
                secs["hash"] = dict(p.split("=", 1) for p in rest.split())
                for a in sounds:
                    kind, _, arg = a.partition(":")
                    if kind == "SFX":
                        notes.append("!sound:%d" % int(arg.split("@")[0], 16))
                    elif kind == "SONG_BEGIN":
                        notes.append("!music:%d" % int(arg, 16))
                over = "gameover" in frames         # it lasts until a key: no length to compare
                notes += ["!game-over"] if over else []
                notes += ["!frames:%s=%d" % q for q in sorted(frames.items()) if q[0] != "gameover"]
                seg, tick = key.split(":")
                yield "tick", int(seg), int(tick), (Tick(secs, over, "!ending" in notes), notes)
                notes, sounds, frames = [], [], {}
            elif name in ("core", "input", "player", "life", "prog", "cam", "boss", "l5", "l9"):
                secs[name] = dict(p.split("=", 1) for p in rest.split() if "=" in p)


def fnv(h, text):
    for b in text.encode():
        h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF
    return h


def lines(trace, first_seg, origin, facts=False):
    """The corpus lines of a trace (facts: every fact of every tick, as replay_test --facts). Ticks before (first_seg, origin) are the way in, not the scenario."""
    out, before, shown, h, menu = [], None, {}, 0x811C9DC5, False
    for what, seg, t, rest in ticks(trace):
        if what == "start":
            if seg > first_seg:
                out.append("%d:- !enter:%d" % (seg - first_seg, t))
                before, shown = None, {}
            continue
        if what == "menu":
            menu = True
            continue
        if seg < first_seg or (seg == first_seg and t < origin):
            continue
        tk, notes = rest
        s, n = seg - first_seg, t - (origin if seg == first_seg else 0)
        if before is None:      # the first tick: the level's lists are the level's, not the scenario's
            before = {k: v for k, v in tk.event.items() if re.match(r"item\d|cell\d|block\d", k)}
        new = ["%s=%s" % (k, v) for k, v in sorted(tk.event.items()) if before.get(k) != v] + \
              ["%s=-" % k for k in sorted(before) if k not in tk.event] + notes
        before = tk.event
        if new:
            out.append("%d:%d %s" % (s, n, " ".join(new)))
        every = {**tk.event, **{k + "~": v for k, v in tk.motion.items()}, **{k + "^": v for k, v in tk.hidden.items()}}
        if facts:
            out.append("%d:%d = %s" % (s, n, "; ".join("%s=%s" % q for q in sorted(every.items()))))
        for k in sorted(every):
            h = fnv(h, "%s=%s\n" % (k, every[k]))
        if n % KEYTICK == 0:
            moved = ["%s=%s" % (k, v) for k, v in sorted(tk.motion.items()) if shown.get(k) != v] + \
                    ["%s=-" % k for k in sorted(shown) if k not in tk.motion]
            shown = tk.motion
            out.append("%d:%d > %s" % (s, n, " ".join(moved)))
            out.append("%d:%d # %08x" % (s, n, h))
            h = 0x811C9DC5
        last = s, n
    if h != 0x811C9DC5:         # the ticks after the last key tick
        out.append("%d:%d # %08x" % (*last, h))
    return out + (["- !menu"] if menu else [])


if __name__ == "__main__":      # semantic.py <trace> <segment> <origin> [--facts]
    import sys
    with open(sys.argv[1], "rb") as f:
        print("\n".join(lines(f.read(), int(sys.argv[2]), int(sys.argv[3]), "--facts" in sys.argv)))
