"""The behaviour ledger: which gameplay facts a run really showed.

A scenario is only an attempt. behaviours() reads the reference's trace and names what happened:
an item of a type taken at some energy, a creature of a kind going from one state to the next, a
weapon killing it, the hero changing from one action to another. The names are the rows of the
coverage matrix (docs/BEHAVIOUR_COVERAGE.md) and the corpus is chosen to show each of them."""
import re

import semantic
from semantic import s16

ITEMS = {0x0D: "club (weapon 0)", 0xB6: "weapon 1", 0x2C: "weapon 2", 0xE0: "weapon 3", 0xE1: "closed exit", 0xE2: "exit", 0x102: "warp",
         0xE4: "checkpoint", 0xAE: "life", 0xAD: "heart", 0xA7: "scatter", 0xA8: "scatter 2", 0xA9: "bomb", 0xAA: "transmute", 0xB4: "lights on",
         0xB5: "lights off", 0x91: "water tap"}


PLATFORM_STATES = {0: "at rest", 1: "falls", 2: "landed"}


def item_name(t):
    if t in ITEMS:
        return ITEMS[t]
    for lo, hi, n in ((0, 0x14, "food"), (0x27, 0x2B, "letter"), (0x2D, 0x32, "key"), (0x33, 0x40, "big bonus"), (0x41, 0x4A, "wings")):
        if lo <= t <= hi:
            return n + (" %d" % (t - lo) if n in ("letter", "key") else "")
    return "score item"


def behaviours(trace, level, first_seg, origin):
    """-> {name}. `level`: the catalogue entry of the scenario's level (creature kinds, platforms)."""
    kinds = {i: k for i, k, *_ in level.entities}
    plat = {i: fl for i, x, y, fl in level.platforms}
    got, prev, lev, stage_since, stage_before = set(), None, level.level, 0, None
    found, taken = 0, {}        # secrets counted when the last level was left; items taken since the last death
    for what, seg, t, rest in semantic.ticks(trace):
        if what == "start":
            found = int(prev.event["secrets"]) if prev is not None and seg > first_seg else 0
            lev, prev, taken = t, None, {}
            if seg > first_seg:
                got.add("flow: level %X entered" % lev)
            continue
        if what == "menu":
            got.add("flow: game over to the menu")
            continue
        if seg < first_seg or (seg == first_seg and t < origin):
            continue
        tk, notes = rest
        e, m, tk.number = tk.event, tk.motion, t
        if "hero" not in m:
            got.add("flow: game over" + (", lives left" if prev is not None and prev.event["lives"] != "0" else ""))
            continue
        hx, hy, vx, vy = map(int, m["hero"].split(",")[:4])
        fly = "flying " if e["fly"] == "1" else ""
        got.add("level: %X %s" % (lev, "expert" if int(tk.s["core"]["ExpertMode"], 16) else "beginner"))
        for n in notes:
            k, _, v = n[1:].partition(":")
            if k == "sound":
                got.add("sound: %s" % v)
            elif k in semantic.SEQUENCES.values():
                got.add("flow: %s from level %X" % (k, lev) if k != "respawn" else "flow: respawn")
            elif k == "frames":
                got.add("flow: %s sequence" % v.split("=")[0])
        if int(tk.s["core"]["SlowTickCount"], 16) - int(tk.s["core"]["SlowTickCount@begin"], 16) >= 8 and not notes:
            got.add("flow: pause, %s%s" % (fly, "in the air" if e["air"] == "1" else "on the ground"))
        shots = sum(k.startswith("shot") for k in m)
        if shots > 1:
            got.add("shot: %d at once" % shots)
        if prev is None and found:
            got.add("flow: secrets found are %s on entering level %X" % ("forgotten" if e["secrets"] == "0" else "kept", lev))
        if prev is not None:
            pe = prev.event
            ch = {k: (pe.get(k), e.get(k)) for k in set(pe) | set(e) if pe.get(k) != e.get(k)}
            if "action" in ch:
                got.add("hero: %s%s > %s" % (fly, *ch["action"]))
            if "air" in ch:
                got.add("hero: %sair %s > %s" % (fly, *ch["air"]))
            if "fly" in ch:
                got.add("hero: wings %s" % ("taken" if e["fly"] == "1" else "lost"))
            if "glide" in ch:
                got.add("hero: gliding %s" % ("starts" if e["glide"] == "1" else "ends"))
            pvy = int(prev.motion["hero"].split(",")[3])
            if pe["glide"] == "1" and pvy > 0 and vy < -0x40:
                foes = [(abs(hx - int(v.split(",")[0])) + abs(hy - int(v.split(",")[1])), int(re.match(r"foe(\d+)", k)[1]))
                        for k, v in m.items() if k.startswith("foe")]
                if foes and min(foes)[0] < 70 and lev == level.level and kinds.get(min(foes)[1]) != 1:      # kind 1 is scenery
                    got.add("creature %d: glided onto%s" % (kinds.get(min(foes)[1], -1), ", fast" if pvy > 0x20 else ", slow"))
            if lev == 5 and "tree" in e and pvy >= 0 and -0x80 <= vy <= -0x3F:
                got.add("tree 5: bounced up off it%s" % (", high" if vy < -0x50 else ""))
            if "score" in ch and e["score"] != "0":
                got.add("score: %+d" % (int(e["score"]) - int(pe["score"])))
            if "energy" in ch:
                got.add("energy: %s > %s" % ch["energy"])
            if "lives" in ch:
                a, b = map(int, ch["lives"])
                got.add("lives: %+d" % (b - a) + (" at %d" % a if a >= 98 else ""))
            for k, n in (("transformed", "creatures transformed"), ("dark", "darkness"), ("locked", "locked room"), ("bonus-lives", "life for points")):
                if k in ch:
                    got.add("state: %s %s" % (n, "on" if e[k] != "0" else "off"))
            if "letters" in ch:
                got.add("state: letters complete" if pe["letters"] != "0" and e["letters"] == "0" else "state: letter taken")
            if "weapon" in ch:
                got.add("weapon: %s > %s" % ch["weapon"])
            if e["ride"] == "1":
                near = [(abs(hx - int(v.split(",")[0])) + abs(hy - int(v.split(",")[1])), k) for k, v in tk.hidden.items() if k.startswith("platform")]
                if near:
                    fl = plat.get(int(min(near)[1][8:]), 0)
                    got.add("platform: %s ridden%s" % ("falling" if fl & 15 == 8 else "direction %d" % (fl & 7), "" if "ride" not in ch else ", boarded"))
            if "!respawn" in notes:
                for k, a in taken.items():
                    got.add("item: %s %s after a death" % (item_name(int(a, 16)), "stays taken" if e.get(k) != a else "is back"))
                taken = {}
            for k, (a, b) in ch.items():
                if k.startswith("item") and k != "items" and a is not None:
                    taken[k] = a
                    ta = int(a, 16)
                    got.add("item: %s %s" % (item_name(ta), "taken" if b is None else "> " + item_name(int(b, 16))))
                    if b is None and s16(int(prev.s["src"][int(k[4:])]["y"], 16)) >> 4 == int(prev.s["cam"]["CameraRow"], 16):
                        got.add("item: taken in the view's top row")
                    if b is None and item_name(ta) in ("bomb", "transmute"):
                        gone = sum(q.startswith("foe") and ch[q][0] is not None and (ch[q][1] or "dying").startswith("dying") for q in ch)
                        got.add("item: %s clears %s" % (item_name(ta), "%d creatures" % gone if gone else "nothing"))
                    if b is None and pe["dark"] == "1" and item_name(ta).startswith("lights"):
                        got.add("item: %s taken in the dark" % item_name(ta))
                    if b is None and item_name(ta) in ("heart", "life", "food", "bomb", "scatter", "scatter 2"):
                        got.add("item: %s at energy %s" % (item_name(ta), pe["energy"]))
                elif k.startswith("block"):
                    got.add("block: level %X %s > %s" % (lev, re.sub(r"\d", "", a or "-"), re.sub(r"\d", "", b or "-")))
                elif k.startswith("cell"):
                    got.add("secret: %s > %s" % (re.sub(r"\d", "", a) if a else "gone", re.sub(r"\d", "", b) if b else "gone"))
                elif k.startswith("foe") and lev == level.level:
                    kd = kinds.get(int(re.match(r"foe(\d+)", k)[1]), -1)
                    (sa, ha), (sb, hb) = ((q or "-,hp0").split(",hp") for q in (a, b))
                    if sa != sb:
                        got.add("creature %d: %s > %s" % (kd, sa, sb))
                    if a and b and ha != hb:
                        got.add("creature %d: hit with %s%s" % (kd, fly, "weapon " + pe["weapon"]))
                    if sb == "dying" and sa != "dying":
                        got.add("creature %d: killed, %s%s" % (kd, fly, "stomped" if vy < 0 and e["action"] in ("jump", "idle", "run") else "weapon " + e["weapon"]))
                elif k in ("boss", "tree", "idol"):
                    (sa, ha), (sb, hb) = ((q or "-,hp0").split(",hp") for q in (a, b))
                    if sa != sb:
                        waited = k == "boss" and tk.number - stage_since >= 0x6D
                        got.add("%s %X: stage %s > %s%s" % (k, 9 if k == "idol" else lev, sa, sb, " after a long wait" if waited else ""))
                        if k == "boss" and stage_before is not None:
                            got.add("boss %X: stages %s > %s > %s" % (lev, stage_before, sa, sb))
                        stage_since, stage_before = tk.number, sa
                    if a and b and ha != hb:
                        got.add("%s %X: hit in stage %s" % (k, lev, sa))
                        if k == "boss" and hb == "0":
                            got.add("boss %X: fights on with energy 0" % lev)
            if "hurt" in ch and e["hurt"] == "1" and lev == 5 and "tree" in e and hx > 0x3C0:
                got.add("tree 5: thrown back by the right wall")
            if e["ride"] == "1" and not any(q.startswith("action") for q in ch) and tk.s["input"]["InputLook"] != "00":
                got.add("platform: looking around on it")
            if "hurt" in ch and e["hurt"] == "1":
                foes = [(abs(hx - int(v.split(",")[0])) + abs(hy - int(v.split(",")[1])), int(re.match(r"foe(\d+)", k)[1]))
                        for k, v in m.items() if k.startswith("foe")]
                near = min(foes, default=(999, 0))
                got.add("hero: hurt by creature %d" % kinds.get(near[1], -1) if near[0] < 60 else "hero: hurt by something else")
            if lev == level.level:
                for i, fl in plat.items():
                    a, b = (int(q.s["terr"][i]["b7"][6:8], 16) if i in q.s["terr"] else 0 for q in (prev, tk))
                    if fl & 15 == 8 and a != b and not notes:
                        got.add("platform: falling, %s > %s" % (PLATFORM_STATES[a], PLATFORM_STATES[b]))
            va, vb = (tuple(map(int, q["view"].split(","))) for q in (prev.motion, m))
            if va != vb:
                got.add("view: follows %s" % ("right" if vb[0] > va[0] else "left" if vb[0] < va[0] else "down" if vb[1] > va[1] else "up"))
        for k in m:
            if k.startswith("shot"):
                got.add("shot: kind %s%s" % (m[k].split(":")[0], ", flying" if fly else ""))
            elif k.startswith("leaf"):
                got.add("tree: leaf falls")
        prev = tk
    return got
