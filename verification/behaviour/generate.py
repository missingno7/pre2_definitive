"""Scenario families. Each family turns one mechanic into parameterised scenarios over what the
shipped levels contain (catalog.py). A family says why it exists; the boundaries it walks are the
comparisons the original makes (docs of pre2_recon, docs/specification)."""
import random

from scenario import Scenario

FAMILIES = {}


def family(fn):
    FAMILIES[fn.__name__] = fn
    return fn


def hx(level, expert):
    return "%X%s" % (level, "x" if expert else "b")


def itype(frame):
    return frame - 0x35


# Item types that do something other than score (items-and-scoring.md, section 3)
SPECIAL = {0x0D: "club", 0xB6: "weapon1", 0x2C: "weapon2", 0xE0: "weapon3", 0xE2: "exit", 0x102: "warp",
           0xE4: "checkpoint", 0xAE: "life", 0xAD: "energy", 0xA7: "scatter", 0xA8: "scatter2", 0xA9: "bomb",
           0xAA: "transmute", 0xB4: "lights_on", 0xB5: "lights_off", 0x91: "water_tap",
           **{t: "letter%d" % (t - 0x27) for t in range(0x27, 0x2C)}, **{t: "key%d" % (t - 0x2D) for t in range(0x2D, 0x33)},
           **{t: "wings" for t in range(0x41, 0x4B)}, **{t: "big_bonus" for t in range(0x33, 0x41)}}

PLAY = [(0, 11, ""), (12, 45, "right"), (46, 85, "left"), (86, 92, "up right"), (93, 120, "right"), (121, 126, "fire")]


@family
def item(cat):
    """Every placed item in every level: the hero stands on it, then plays on around it."""
    for (lv, ex), L in cat.items():
        for i, x, y, f in L.items:
            t = itype(f)
            yield Scenario("item_%s_%02d_%03X" % (hx(lv, ex), i, f), "item",
                           "level %X item %d, type %02Xh (%s)" % (lv, i, t, SPECIAL.get(t, "score")),
                           lv, 130, ex, (x, y), keys=PLAY, segments=1)


@family
def item_state(cat):
    """One of each special item, met with every state its rule branches on. (Not with more than 99
    lives: play cannot reach that, and the original then crashes itself on purpose, see
    increment_player_lives.)"""
    seen = set()
    grid = [{"energy": e, "energy_pieces": p} for e in (0, 1, 2, 3) for p in (0, 5)] + \
           [{"lives": v} for v in (0, 98, 99)] + [{"flying": 1}] + [{"weapon": w} for w in (1, 2, 3)] + \
           [{"bonus_letters": m} for m in (0x1E, 0x1D, 0x1B, 0x17, 0x0F, 0x1F)] + \
           [{"key_items": m} for m in (0x30, 0x28, 0x18, 0x38, 0x3F, 0x07)] + [{"lights_off": 1}] + \
           [{"score_low": 0x61A7, "score_high": 0}, {"score_low": 0x61A8 - 5, "score_high": 0}, {"score_low": 0xC34F, "extra_life_blocks": 1},
            {"score_low": 0x423F, "score_high": 0x000F, "extra_life_blocks": 39}]
    for (lv, ex), L in sorted(cat.items()):
        for i, x, y, f in L.items:
            kind = SPECIAL.get(itype(f), "food" if itype(f) <= 0x14 else "score")
            if kind in seen or lv >= 0x0D:
                continue
            seen.add(kind)
            for k, g in enumerate(grid):
                yield Scenario("itemst_%s_%s_%02d" % (kind, hx(lv, ex), k), "item_state", "%s with %s" % (kind, g),
                               lv, 90, ex, (x, y), setup=g, keys=[(8, 40, "right"), (41, 60, "left"), (61, 66, "up")])


APPROACH = {
    "wait": ((-56, 0), [(0, 5, "")]),
    "walkin": ((-72, 0), [(0, 60, "right"), (61, 110, "left"), (111, 150, "right")]),
    "strike": ((-40, 0), [(k, k + 1, "fire right") for k in range(4, 150, 9)]),
    "strikeup": ((8, 40), [(k, k + 1, "fire up") for k in range(4, 150, 9)]),
    "stomp": ((4, -72), [(30, 36, "up"), (60, 66, "up"), (90, 120, "left")]),
    "high": ((0, -200), [(k, k + 2, "up") for k in range(0, 160, 5)]),       # it stays far below him
    "rise": ((0, 0), [(k, k + 2, "up") for k in range(20, 160, 4)]),         # it drops, and he leaves upwards
    "behind": ((48, 0), [(k, k + 2, "fire left") for k in range(6, 150, 12)] + [(100, 150, "left")]),
}


@family
def enemy(cat):
    """Every placed creature in both modes, approached six ways."""
    for (lv, ex), L in cat.items():
        for i, kind, x, y, hp, only in L.entities:
            if ex and not only and lv not in (8, 9) and (lv + i) % 3:
                continue        # the same record as in beginner mode: a third of them is enough
            for a, ((dx, dy), keys) in APPROACH.items():
                if a in ("high", "rise"):
                    continue
                yield Scenario("enemy_%s_%02d_k%d_%s" % (hx(lv, ex), i, kind, a), "enemy",
                               "level %X creature %d, kind %d, hp %02Xh: %s" % (lv, i, kind, hp, a),
                               lv, 160, ex, (max(x + dx, 8), max(y + dy, 24)), keys=keys)


@family
def enemy_state(cat):
    """One creature of each kind against each weapon, flight, transformation and last life."""
    seen = {}
    for (lv, ex), L in sorted(cat.items()):
        for i, kind, x, y, hp, only in L.entities:
            if seen.setdefault(kind, 0) >= 2 or lv >= 0x0D:
                continue
            seen[kind] += 1
            for n, g in {"w1": {"weapon": 1}, "w2": {"weapon": 2}, "w3": {"weapon": 3}, "fly": {"flying": 1},
                         "xf": {"transform_timer": 0x294}, "xfend": {"transform_timer": 40}, "e0": {"energy": 0},
                         "last": {"energy": 0, "lives": 0}, "e1": {"energy": 1, "energy_pieces": 5}}.items():
                for a in ("walkin", "strike", "stomp") + (("high", "rise") if n == "fly" else ()):
                    (dx, dy), keys = APPROACH[a]
                    yield Scenario("enemyst_k%d_%s_%02d_%s_%s" % (kind, hx(lv, ex), i, n, a), "enemy_state",
                                   "kind %d, %s, %s" % (kind, g, a), lv, 160, ex, (max(x + dx, 8), max(y + dy, 24)),
                                   setup=g, keys=keys)


@family
def glide(cat):
    """Soaring onto a creature: slowly (a bounce) and diving (three hits kill), for two creatures of each kind."""
    seen = {}
    for (lv, ex), L in sorted(cat.items()):
        for i, kind, x, y, hp, only in L.entities:
            if seen.setdefault(kind, 0) >= 2 or lv >= 0x0D:
                continue
            seen[kind] += 1
            for dx, dy in ((0, -70), (0, -130), (-60, -100), (60, -100)):
                side = "" if not dx else " right" if dx < 0 else " left"
                for n, keys in {"dive": [(0, 160, "down" + side)], "pull": [(0, 30, "down" + side), (31, 60, "up"), (61, 160, "down")],
                                "float": [(0, 160, side.strip())]}.items():
                    yield Scenario("glide_k%d_%s_%02d_%+d_%d_%s" % (kind, hx(lv, ex), i, dx, -dy, n), "glide",
                                   "kind %d soared onto from (%d,%d): %s" % (kind, dx, dy, n), lv, 160, ex, (max(x + dx, 8), max(y + dy, 24)),
                                   setup={"flying": 1}, events=[(2, {"gliding": 1})], keys=keys)


@family
def platform(cat):
    """Every moving or falling platform: ride it, walk off, jump back, hang under it."""
    for (lv, ex), L in cat.items():
        if ex and lv not in (8, 9):
            continue
        for i, x, y, fl in L.platforms:
            for n, (dx, dy, keys) in {"ride": (8, -24, []), "walk": (-8, -24, [(40, 70, "right"), (71, 120, "left")]),
                                      "hop": (8, -24, [(k, k + 3, "up") for k in range(30, 250, 30)]),
                                      "edge": (-24, -20, [(30, 33, "right"), (60, 63, "right"), (90, 99, "left up")]),
                                      "look": (8, -24, [(40, 60, "look"), (80, 84, "look right")]),
                                      "under": (8, 48, [(k, k + 5, "up") for k in range(8, 200, 22)])}.items():
                yield Scenario("plat_%s_%02d_f%02X_%s" % (hx(lv, ex), i, fl, n), "platform",
                               "level %X platform %d (flags %02Xh): %s" % (lv, i, fl, n), lv, 500 if n == "hop" and fl & 15 == 8 else 260, ex,
                               (max(x + dx, 8), max(y + dy, 24)), keys=keys)
            if fl & 15 == 8:        # ride it down, then leave it lying there
                for t in (70, 110, 150, 190):
                    for k in ("left", "right"):
                        yield Scenario("plat_%s_%02d_f%02X_off%d%s" % (hx(lv, ex), i, fl, t, k[0]), "platform",
                                       "level %X falling platform %d, left to the %s at tick %d" % (lv, i, k, t), lv, 300, ex,
                                       (max(x + 8, 8), max(y - 24, 24)), keys=[(t, t + 20, k)])


@family
def secret(cat):
    """Every secret cell that stands alone and one of each group, struck from each side, with each weapon."""
    for (lv, ex), L in cat.items():
        if ex and lv not in (8, 9):
            continue
        groups, left = [], {(c, r): t for _, c, r, t in L.cells}
        while left:
            k = next(iter(left))
            todo, g = [k], []
            while todo:
                c = todo.pop()
                if c in left:
                    g.append((c, left.pop(c)))
                    todo += [(c[0] + a, c[1] + b) for a in (-1, 0, 1) for b in (-1, 0, 1)]
            groups.append(g)
        for gi, g in enumerate(groups):
            (c, r), t = max(g, key=lambda q: q[0][1])
            for n, (dx, dy, keys) in {"l": (-20, 16, "fire right"), "r": (34, 16, "fire left"), "below": (8, 56, "fire up"),
                                      "top": (8, 0, "fire down")}.items():
                w = (gi + len(n)) % 4
                yield Scenario("cell_%s_%02d_%s_w%d" % (hx(lv, ex), gi, n, w), "secret",
                               "level %X secret group %d (%d cells, mode %02Xh) struck: %s, weapon %d" % (lv, gi, len(g), t, n, w),
                               lv, 200, ex, (max(c * 16 + dx, 8), max(r * 16 + dy, 24)), setup={"weapon": w},
                               keys=[(k, k + 2, keys) for k in range(6, 200, 10)])


@family
def cave(cat):
    """Every cave passage, entered by crouching; and the same cell without crouching, or flying."""
    for (lv, ex), L in cat.items():
        if ex and lv not in (8, 9):
            continue
        for k, c, r in L.caves:
            for n, (setup, keys, dx) in {"enter": ({}, [(4, 12, "down"), (20, 70, "right"), (71, 120, "left"), (121, 126, "up")], 8),
                                         "stand": ({}, [(10, 14, "up")], 8), "fly": ({"flying": 1}, [(4, 20, "down")], 8),
                                         "edge": ({}, [(4, 12, "down")], 0), "past": ({}, [(4, 12, "down")], 16),
                                         "walk": ({}, [(0, 8, "right"), (9, 20, "down right")], -10)}.items():
                yield Scenario("cave_%s_%02d_%s" % (hx(lv, ex), k, n), "cave", "level %X passage %d: %s" % (lv, k, n),
                               lv, 130, ex, (c * 16 + dx, r * 16), setup=setup, keys=keys)


@family
def trap(cat):
    """Every rising block: the trigger's first and last column and one past it, ridden, struck under."""
    for (lv, ex), L in cat.items():
        if ex and lv not in (8, 9):
            continue
        for i, c, r in L.traps:
            for d in (-1, 0, 1, 4, 8, 9):
                yield Scenario("trap_%s_%d_%+d" % (hx(lv, ex), i, d), "trap", "level %X block %d, %d columns from its trigger" % (lv, i, d),
                               lv, 160, ex, ((c + d) * 16 + 8, r * 16), keys=[(60, 110, "left"), (111, 150, "right up")])
            for t in (20, 60, 110):
                yield Scenario("trap_%s_%d_die%d" % (hx(lv, ex), i, t), "trap", "level %X block %d, a life lost %d ticks after it starts" % (lv, i, t),
                               lv, 220, ex, (c * 16 + 8, r * 16), keys=[(t, t, "f1")])


# What touching the open exit does to the level number (ProcessPlayerContacts, type E2h): stages 2
# and 6 have a second part, which starts at once; the tally comes after the second part.
EXIT_REMAP = {2: 0x0C, 0x0D: 2, 6: 0x0E, 0x0F: 6}


@family
def ending_of_level(cat):
    """What follows an exit or warp of every level, with nothing collected, with items, in the dark
    and while flying. The end itself is set up here, the stage after it included; that the exit leads
    there is the subject of the family `leave`."""
    for (lv, ex) in cat:
        if lv == 0x0E:
            continue
        for n, mode, setup in (("exit", 1, {}), ("exitdark", 1, {"lights_off": 1}), ("exitfly", 1, {"flying": 1}), ("warp", 0xFF, {}), ("exitscore", 1, {"score_low": 0x61A0})):
            if mode == 0xFF and lv >= 0x0D:
                continue        # no warp object exists there, and the original reads past its table
            if mode == 0xFF and lv < 10 and lv not in (1, 2, 3, 9):
                continue        # the same: no warp destination
            end = {"level_end": mode}
            if mode == 1 and lv in EXIT_REMAP:
                end["exit_level"] = EXIT_REMAP[lv]
            yield Scenario("end_%s_%s" % (hx(lv, ex), n), "ending_of_level", "level %X: %s" % (lv, n), lv, 60, ex, None, setup=setup,
                           events=[(30, end)], keys=[(0, 25, "right"), (26, 60, "up right")], segments=2)


@family
def clearing(cat):
    """The two items that clear the screen of creatures, taken when there are some: the hero waits
    beside the item until they have come, then walks onto it."""
    for (lv, ex), L in cat.items():
        for i, x, y, f in L.items:
            n = {0xA9: "bomb", 0xAA: "transmute"}.get(itype(f))
            if not n:
                continue
            for dx in (-120, -72, -40, 40, 72, 120):
                if lv == 0x0E and dx == 120:
                    continue        # outside the wall of the shaft, where no player gets
                for wait in (15, 40, 70):
                    k = "right" if dx < 0 else "left"
                    yield Scenario("clear_%s_%s_%+d_%d" % (n, hx(lv, ex), dx, wait), "clearing", "level %X: %s taken from %+d after %d ticks" % (lv, n, dx, wait),
                                   lv, wait + 110, ex, (x + dx, y), setup={"energy": 3}, keys=[(wait, wait + abs(dx) // 4 + 6, k)])


@family
def leave(cat):
    """Every exit and warp, touched: the game alone decides which level comes next. A closed exit is
    opened first, by the key or by beating the boss, who drops it; the hero then restarts beside the
    exit, or in level 5, where the exit is in the arena, walks there."""
    def at(t, x, y):
        return (t, {"checkpoint_x": x, "checkpoint_y": y, "respawn": 2})
    play = [(0, 25, "right"), (26, 50, "left")]
    for (lv, ex), L in cat.items():
        of = {}
        for i, x, y, f in L.items:
            of.setdefault(itype(f), []).append((x, y))
        for n, t in (("open", 0xE2), ("warp", 0x102)):
            for j, (x, y) in enumerate(of.get(t, [])):
                yield Scenario("leave_%s_%s%d" % (hx(lv, ex), n, j), "leave", "level %X: %s %d touched" % (lv, n, j),
                               lv, 60, ex, (x, y), keys=play, segments=2)
        for j, (x, y) in enumerate(of.get(0xE1, [])):
            for k, p in enumerate(of.get(0x2E, [])):
                yield Scenario("leave_%s_key%d_exit%d" % (hx(lv, ex), k, j), "leave", "level %X: key %d opens exit %d" % (lv, k, j),
                               lv, 90, ex, p, events=[at(30, x, y)], keys=[(a + 45, b + 45, q) for a, b, q in play], segments=2)
            if lv in (2, 8):
                dx, style = (0, "jumpleft") if lv == 2 else (-150, "jumpstrike")
                yield Scenario("leave_%s_boss" % hx(lv, ex), "leave", "level %X: the beaten boss opens the exit" % lv, lv, 450, ex,
                               (L.boss["BossX"] + dx, L.boss["BossY"]), setup={"weapon": 3, "boss_energy": 2}, events=[at(400, x, y)],
                               keys=fight_keys(style), segments=2)
            if lv == 5:
                k, c, r = L.caves[0]
                yield Scenario("leave_%s_boss" % hx(lv, ex), "leave", "level 5: the beaten tree opens the exit", lv, 450, ex, (c * 16 + 8, r * 16),
                               setup={"weapon": 2}, events=[(24, {"level5_phase": 2, "level5_hits_left": 1})] + [(t, {"energy": 3}) for t in (120, 240, 340)],
                               keys=[(4, 12, "down"), (20, 110, "right")] + [(a + 111, b + 111, q) for a, b, q in fight_keys("up") if b < 80]
                               + [(200, 290, "left"), (291, 380, "right"), (381, 450, "left")], segments=2)


@family
def death(cat):
    """Every way to lose a life, at each number of lives and energies."""
    for lv, ex in ((0, False), (4, False), (8, True), (0x0A, False), (0x0D, False)):
        for lives in (0, 1, 2):
            for n, ev in {"f1": [(10, 10, "f1")], "f2": [(10, 10, "f2")]}.items():
                yield Scenario("death_%s_%s_l%d" % (hx(lv, ex), n, lives), "death", "%s with %d lives" % (n, lives), lv, 90, ex,
                               setup={"lives": lives}, keys=ev + [(40, 60, "right")])
    for (lv, ex), L in cat.items():          # below the map and at its sides
        for n, (x, y) in {"pit": (L.right_limit * 8, L.rows * 16 - 8), "bottom": (200, L.rows * 16 + 40),
                          "left": (2, L.start[1]), "right": (L.right_limit * 16 + 316, L.start[1]), "top": (L.start[0] + 64, 8)}.items():
            for k in ("", "left", "right", "up right"):
                yield Scenario("edge_%s_%s_%s" % (hx(lv, ex), n, k.replace(" ", "") or "still"), "death", "level %X at the %s of the map, %s" % (lv, n, k or "still"),
                               lv, 120, ex, (x, y), keys=[(0, 100, k)])


COMBOS = ["", "left", "right", "up", "down", "fire", "look", "right up", "right down", "right fire", "left fire", "up fire",
          "down fire", "left right", "up down", "right up fire", "right down fire", "look fire", "left down"]


@family
def controls(cat):
    """Every pair of held-key combinations in sequence: the transitions of the hero's state machine."""
    for lv, ex, surf in ((0, False, "ground"), (3, False, "ice"), (6, False, "level6")):
        for a, ka in enumerate(COMBOS):
            for b, kb in enumerate(COMBOS):
                if lv and (a * 7 + b) % 4:
                    continue
                yield Scenario("ctl_%s_%02d_%02d" % (surf, a, b), "controls", "%s then %s on %s" % (ka or "nothing", kb or "nothing", surf),
                               lv, 110, ex, None, keys=[(0, 33, "right"), (34, 59, ka), (60, 85, kb)])


@family
def timing(cat):
    """One-tick inputs: presses and releases of one tick at each phase of a jump, a strike, a landing, a hit."""
    for w in (0, 1, 2, 3):
        for d in range(0, 30):
            yield Scenario("tim_strike_w%d_%02d" % (w, d), "timing", "jump, then a one-tick strike %d ticks later, weapon %d" % (d, w), 0, 80,
                           setup={"weapon": w}, keys=[(0, 14, "right"), (15, 18, "right up"), (19 + d, 19 + d, "fire")])
        for p in range(2, 13):
            yield Scenario("tim_rapid_w%d_%02d" % (w, p), "timing", "a strike every %d ticks, weapon %d" % (p, w), 0, 120,
                           setup={"weapon": w}, keys=[(k, k, "fire") for k in range(5, 60, p)] + [(k, k, "fire up") for k in range(65, 120, p)])
    for h in range(1, 30):
        yield Scenario("tim_jump_%02d" % h, "timing", "jump held %d ticks" % h, 0, 80, keys=[(10, 9 + h, "up")])
        yield Scenario("tim_rejump_%02d" % h, "timing", "second press %d ticks after the first" % h, 0, 90, keys=[(10, 12, "up"), (13 + h, 14 + h, "up")])
        yield Scenario("tim_charge_%02d" % h, "timing", "crouch-walk %d ticks, then strike" % h, 0, 90, keys=[(0, 12, "right"), (13, 12 + h, "right down"), (13 + h, 16 + h, "fire right")])


@family
def pause(cat):
    """P in the middle of everything: the tick it falls in must go on as if nothing had happened."""
    for n, setup, keys, at in (("stand", {}, [], (20, 21)), ("run", {}, [(0, 80, "right")], (20, 40)), ("jump", {}, [(10, 30, "right up")], (14, 22)),
                               ("strike", {}, [(10, 60, "fire")], (12, 14)), ("fly", {"flying": 1}, [(0, 60, "right up")], (15, 35)),
                               ("last", {"lives": 0, "energy": 0}, [(0, 80, "right")], (25, 50))):
        for lv, ex in ((0, False), (2, False), (9, True)):
            yield Scenario("pause_%s_%s" % (n, hx(lv, ex)), "pause", "level %X, paused at ticks %d and %d: %s" % (lv, *at, n), lv, 90, ex, None, setup=setup,
                           keys=[(a, min(b, t - 1), k) for a, b, k in keys for t in (at[0],)] + [(t, t, "p") for t in at] +
                                [(at[0] + 1, at[1] - 1, k) for _, _, k in keys] + [(at[1] + 1, b, k) for _, b, k in keys])


@family
def flight(cat):
    """Flying in every level: climb, dive, pull out, bounce, stall, land, strike, through the map."""
    for (lv, ex) in cat:
        if ex and lv not in (8, 9):
            continue
        for n, keys in {"climb": [(0, 60, "up right"), (61, 120, "right"), (121, 200, "down right")],
                        "dive": [(0, 30, "up right"), (31, 70, "down right"), (71, 110, "up right"), (111, 200, "left")],
                        "loop": [(k, k + 12, ("up right", "down right", "up left", "down left")[k // 13 % 4]) for k in range(0, 200, 13)],
                        "fire": [(0, 40, "up right")] + [(k, k + 1, "fire right") for k in range(41, 200, 9)],
                        "flap": [(k, k + 2, "up right") for k in range(0, 200, 7)], "glide": [(0, 30, "right up"), (31, 200, "")]}.items():
            for m in (0, 1):
                if m and lv > 4:
                    continue
                yield Scenario("fly_%s_%s%d" % (hx(lv, ex), n, m), "flight", "level %X flying: %s" % (lv, n), lv, 200, ex,
                               None if not m else (cat[lv, ex].right_limit * 8, 120), setup={"flying": 1}, keys=keys)


def fight_keys(style):
    return {"stand": [], "strike": [(k, k + 1, "fire right") for k in range(5, 400, 9)],
            "strikeleft": [(k, k + 1, "fire left") for k in range(5, 400, 9)],
            "jumpstrike": [(k, k + 4, "up right") for k in range(5, 400, 30)] + [(k + 7, k + 8, "fire") for k in range(5, 400, 30)],
            "jumpleft": [(k, k + 4, "up left") for k in range(5, 400, 30)] + [(k + 7, k + 8, "fire left") for k in range(5, 400, 30)],
            "run": [(0, 120, "right"), (121, 260, "left"), (261, 400, "right")],
            "over": [(k, k + 9, "right up") for k in range(5, 400, 11)],
            "up": [(k, k + 1, "fire up") for k in range(5, 400, 11)]}[style]


@family
def boss(cat):
    """The bosses of levels 2 and 8, each side, each weapon, at full and at last energy."""
    for lv, ex in ((2, False), (2, True), (8, True)):
        b = cat[lv, ex].boss
        for side, dx in (("l", -90), ("ll", -150), ("r", 70), ("on", 0)):
            for style in ("stand", "strike", "strikeleft", "jumpstrike", "jumpleft", "run"):
                for w, en in ((0, None), (3, 2), (1, 0x15)):
                    setup = {"weapon": w}
                    if en is not None:
                        setup["boss_energy"] = en
                    yield Scenario("boss_%s_%s_%s_w%d" % (hx(lv, ex), side, style, w), "boss", "boss of level %X: %s from %s, weapon %d, energy %s" % (lv, style, side, w, en),
                                   lv, 400, ex, (b["BossX"] + dx, b["BossY"]), setup=setup, keys=fight_keys(style))


@family
def boss_leap(cat):
    """The weakened bosses' aimed jump: it needs the hero 4Bh..4Fh pixels away at one certain tick."""
    for lv, ex in ((2, False), (8, True)):
        b = cat[lv, ex].boss
        for d in range(75, 250, 3):
            for s in (-1, 1):
                for en in (0x27, 0x28):
                    if en == 0x28 and d % 2:
                        continue
                    yield Scenario("leap_%s_%+d_e%02X" % (hx(lv, ex), s * d, en), "boss_leap", "boss of level %X with energy %02Xh, hero %+d pixels away" % (lv, en, s * d),
                                   lv, 200, ex, (b["BossX"] + s * d, b["BossY"]), setup={"boss_energy": en})


@family
def boss_zero(cat):
    """The hit that leaves a gorilla exactly 0 energy: he fights on, only less than 0 defeats him.
    25 is what three club hits leave of level 2's 100 and one of level 8's 50."""
    for lv, ex in ((2, False), (2, True), (8, True)):
        b = cat[lv, ex].boss
        for dx in (-125, -100, 0, 70):
            for style in ("strikeleft", "jumpstrike", "jumpleft"):
                yield Scenario("zero_%s_%+d_%s" % (hx(lv, ex), dx, style), "boss_zero", "boss of level %X with one club hit's energy: %s from %+d" % (lv, style, dx),
                               lv, 300, ex, (b["BossX"] + dx, b["BossY"]), setup={"weapon": 0, "boss_energy": 25}, keys=fight_keys(style))


@family
def boss_calm(cat):
    """A gorilla provoked, left alone until he calms down, and visited again: he must have forgotten."""
    for lv, ex in ((2, False), (8, True)):
        b = cat[lv, ex].boss
        for dx, n, away, back in ((-125, 34, 30, 85), (-85, 28, 50, 40), (180, 31, 20, 30), (190, 37, 55, 75), (-150, 22, 40, 60), (150, 40, 40, 50)):
            to, fro = ("right", "left") if dx < 0 else ("left", "right")
            yield Scenario("calm_%s_%+d_%d" % (hx(lv, ex), dx, n), "boss_calm", "boss of level %X provoked for %d ticks from %+d, left, visited again" % (lv, n, dx),
                           lv, 300, ex, (b["BossX"] + dx, b["BossY"]), setup={"weapon": 0},
                           keys=[(k, k + 1, "fire " + to) for k in range(2, n, 6)] + [(n + 2, n + away, fro), (n + away + 1, n + away + back, to)] +
                                [(k, k + 1, "fire " + to) for k in range(n + away + back + 2, 300, 6)])


@family
def wind(cat):
    """The wind of the snow level's second part. It starts at frame 440 and grows in three steps
    until frame 1320 and after, so these runs are long."""
    refill = [(t, {"energy": 3}) for t in range(150, 1500, 150)]
    for n, keys in {"stand": [], "walk": [(0, 1500, "right")], "walkleft": [(0, 420, "right"), (421, 1500, "left")],
                    "turn": [(k, k + 60, ("left", "right")[k // 61 % 2]) for k in range(0, 1500, 61)],
                    "jump": [(k, k + 9, "right up") for k in range(0, 1500, 24)], "creep": [(0, 1500, "right down")]}.items():
        yield Scenario("wind_%s" % n, "wind", "level F until the wind is strong: %s" % n, 15, 1500, False, None, events=refill, keys=keys)
    for t in (25, 90, 141):         # the wind starts over with the restart
        yield Scenario("wind_die%d" % t, "wind", "level F: a life lost at tick %d, then the wind" % t, 15, 1000, False, None, events=refill,
                       keys=[(0, 20, "right"), (t, t, "f1"), (t + 200, 1000, "right")])


@family
def restart(cat):
    """An item taken, then a life lost: what stays taken and what comes back. One item of each kind,
    and the first record of each level's list."""
    seen = set()
    for (lv, ex), L in sorted(cat.items()):
        for i, x, y, f in L.items:
            kind = SPECIAL.get(itype(f), "food" if itype(f) <= 0x14 else "score")
            if kind in ("exit", "warp") or (kind in seen and i) or (ex and lv not in (8, 9)):
                continue
            seen.add(kind)
            yield Scenario("restart_%s_%02d_%s" % (hx(lv, ex), i, kind), "restart", "level %X item %d (%s) taken, then a life lost" % (lv, i, kind),
                           lv, 110, ex, (x, y), keys=[(12, 24, "right"), (30, 30, "f1"), (70, 90, "left")])


@family
def carry(cat):
    """A secret uncovered, then the level left: the next stage and level 0Ah forget it, the other
    bonus rooms (0Bh and up) go on counting."""
    for lv, mode in ((0, 1), (1, 1), (3, 1), (4, 1), (7, 1), (1, 0xFF), (2, 0xFF), (3, 0xFF)):
        done = 0
        for _, c, r, t in cat[lv, False].cells:
            for n, (dx, dy, k) in {"l": (-20, 16, "fire right"), "below": (8, 56, "fire up")}.items():
                if done < (6 if lv not in (1, 2) else 24):
                    done += 1
                    yield Scenario("carry_%s_%s_%02X%02X_%s" % (hx(lv, False), "exit" if mode == 1 else "warp", c, r, n), "carry",
                                   "level %X: a secret at (%d,%d) struck, then the %s" % (lv, c, r, "exit" if mode == 1 else "warp"), lv, 110, False,
                                   (max(c * 16 + dx, 8), max(r * 16 + dy, 24)), events=[(100, {"level_end": mode})],
                                   keys=[(q, q + 2, k) for q in range(6, 90, 10)], segments=2)


@family
def flee(cat):
    """The wandering bird flees from a strike nearer than 100 pixels, faster from one nearer than 60:
    the hero strikes at just about these distances."""
    for (lv, ex), L in cat.items():
        for i, kind, x, y, hp, only in L.entities:
            if kind != 6 or (ex and lv == 0x0D):
                continue
            for dx, dy in ((-105, 0), (105, 0), (-102, 31), (53, 39), (-51, 34), (-48, -39), (48, 36), (96, -28)):
                for p in (4, 5, 7):
                    yield Scenario("flee_%s_%02d_%+d_%+d_p%d" % (hx(lv, ex), i, dx, dy, p), "flee", "level %X creature %d, struck at every %d ticks from (%d,%d)" % (lv, i, p, dx, dy),
                                   lv, 160, ex, (max(x + dx, 8), max(y + dy, 24)), keys=[(k, k + 1, "fire") for k in range(2, 160, p)])


@family
def tree(cat):
    """The level 5 fight, through its cave passage: every phase, hit and contact, and beside the arena."""
    for ex in (False, True):
        k, c, r = cat[5, ex].caves[0]
        for style in ("stand", "strike", "jumpstrike", "run", "up", "strikeleft", "jumpleft", "over"):
            for n, ev in {"full": [], "hit1": [(24, {"level5_hits_left": 1})], "ph1": [(24, {"level5_phase": 1, "level5_hits_left": 2})],
                          "ph2": [(24, {"level5_phase": 2, "level5_hits_left": 1})]}.items():
                for w in (0, 2, 3):
                    for start in (0, 1, 2):
                        walk = [(20, 20 + 45 * start, "right")] if start else []
                        o = 21 + 45 * start
                        yield Scenario("tree_%s_%s_%s_w%d_%d" % (hx(5, ex), style, n, w, start), "tree", "level 5 fight %s, %s, weapon %d, walk-in %d" % (n, style, w, start),
                                       5, 420, ex, (c * 16 + 8, r * 16), setup={"weapon": w}, events=ev + [(t, {"energy": 3}) for t in (120, 240, 340)],
                                       keys=[(4, 12, "down")] + walk + [(a + o, b + o, q) for a, b, q in fight_keys(style) if a + o < 420])


@family
def level9(cat):
    """The level 9 script to its end: every stage, the hit cycle and the finale."""
    for n, setup in {"full": {}, "last": {"level9_boss_energy": 1}, "low": {"level9_boss_energy": 3}}.items():
        for w in (0, 1, 2, 3):
            for style in ("stand", "strike", "strikeleft", "jumpstrike", "jumpleft", "up", "run"):
                yield Scenario("l9_%s_%s_w%d" % (n, style, w), "level9", "level 9 %s, %s, weapon %d" % (n, style, w), 9, 420, True, None,
                               setup={"weapon": w, **setup}, events=[(t, {"energy": 3}) for t in (100, 200, 300)], keys=fight_keys(style), segments=2)


@family
def idle(cat):
    """Standing still at each phase of the slow clock: the idle animations, and looking around."""
    for lv in (0, 3, 6):
        for s in range(0, 0x200, 0x20):
            yield Scenario("idle_%X_%03X" % (lv, s), "idle", "level %X idle from slow tick %03Xh" % (lv, s), lv, 90, keys=[(60, 80, "look")], setup={"slow_ticks": s})


KEYSETS = ["right", "left", "right fire", "left fire", "right up", "left up", "up", "down", "fire", "", "right down", "look", "left down", "up fire", "down fire"]


@family
def anywhere(cat):
    """Random places, states and keys: for what no other family thought of."""
    for (lv, ex), L in cat.items():
        for n in range(24):
            rnd = random.Random("anywhere %d %d %d" % (lv, ex, n))
            x, y = rnd.randrange(16, L.right_limit * 16 + 300), rnd.randrange(24, L.rows * 16)
            setup = {"energy": rnd.choice((0, 1, 2, 3, 3)), "weapon": rnd.randrange(4), "lives": rnd.choice((0, 1, 9)), "random_seed": rnd.randrange(65536)}
            if rnd.random() < .2:
                setup["flying"] = 1
            if rnd.random() < .15:
                setup["transform_timer"] = rnd.randrange(1, 0x295)
            keys, t = [], 0
            while t < 300:
                k = rnd.choice((1, 2, 3, 6, 12, 25))
                keys.append((t, t + k - 1, rnd.choice(KEYSETS)))
                t += k
            yield Scenario("any_%s_%02d" % (hx(lv, ex), n), "anywhere", "level %X at (%d,%d), random play" % (lv, x, y), lv, 300, ex, (x, y),
                           setup=setup, keys=keys, seed=n, segments=2)


def scenarios(cat, only=None):
    for name, fn in FAMILIES.items():
        if only and name not in only:
            continue
        yield from fn(cat)
