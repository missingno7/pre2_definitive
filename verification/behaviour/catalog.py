"""What the shipped levels contain, read from the reference's own state at a level's first tick
(not from the native decoder, which is under test)."""
import os
import re
import subprocess
from concurrent.futures import ThreadPoolExecutor

from scenario import Scenario

EXPERT_ONLY = {8, 9, 14}      # level 0Eh follows level 9


def le16(h, i):
    return int(h[2 * i + 2:2 * i + 4] + h[2 * i:2 * i + 2], 16)


class Level:
    def __init__(self, level, expert, text):
        self.level, self.expert = level, expert
        self.items, self.entities, self.platforms, self.cells, self.caves, self.traps = [], [], [], [], [], []
        self.start = self.rows = self.right_limit = self.boss = self.flags = None
        first = "T %d:0 " % Scenario("", "", "", level, 1, expert).segment
        for ln in text.splitlines():
            if not ln.startswith(first):
                continue
            sec = ln.split(" ")[2]
            kv = dict(t.split("=", 1) for t in ln.split(" ")[3:] if "=" in t)
            name, _, idx = sec.partition("#")
            i = int(idx) if idx else 0
            if name == "src":
                self.items.append((i, int(kv["x"], 16), int(kv["y"], 16), int(kv["f"], 16) & 0x1FFF))
            elif name == "ent":
                p, kind = kv["pos"], int(kv["kind"], 16) & 0x7F
                if kind in (0, 10):     # tile box
                    x, y, w, h = (int(p[2 * k:2 * k + 2], 16) for k in range(4))
                    pos = ((x + w // 2) * 16 + 8, (y + h // 2) * 16 + 8)
                else:
                    pos = (le16(p, 0), le16(p, 2))
                self.entities.append((i, kind, pos[0], pos[1], int(kv["hp"], 16), int(kv["kind"], 16) >> 7))
            elif name == "terr":
                self.platforms.append((i, int(kv["x"], 16), int(kv["y"], 16), int(kv["flags"], 16)))
            elif name == "cell":
                c = int(kv["cell"], 16)
                self.cells.append((i, c & 0xFF, c >> 8, int(kv["timer"], 16)))
            elif name == "cave":
                r = kv["raw"]
                for k in range(20):
                    rec = r[14 * k:14 * k + 14]
                    if not rec.startswith("FFFF"):
                        self.caves.append((k, int(rec[0:2], 16), int(rec[2:4], 16)))
            elif name == "prox":
                t = int(kv["state"], 16)
                self.traps.append((i, t & 0xFF, t >> 8))
            elif name == "cam":
                self.rows, self.right_limit = int(kv["MapRows"], 16), int(kv["CameraRightLimitCol"], 16)
                self.flags = int(kv["LevelFlags"], 16)
                self.start = (int(kv["LevelStartX"], 16), int(kv["LevelStartY"], 16))
            elif name == "boss":
                self.boss = {k: int(v, 16) for k, v in kv.items()}


def load(ref_exe, data, work, *, jobs=12):
    """Every (level, expert) -> Level."""
    os.makedirs(work, exist_ok=True)

    def one(key):
        level, expert = key
        name = "cat_%X%s" % (level, "x" if expert else "b")
        scn, out = os.path.join(work, name + ".scn"), os.path.join(work, name + ".full")
        if not os.path.exists(out):
            with open(scn, "w", newline="\n") as f:
                f.write(Scenario(name, "catalog", "the level's content", level, 1, expert).to_scn())
            subprocess.run([ref_exe, "--assets", data, "--scenario", scn, "--trace-level", "full", "--out", out],
                           check=True, capture_output=True)
        with open(out) as f:
            return key, Level(level, expert, f.read())

    keys = [(l, x) for l in range(16) for x in (False, True) if x or l not in EXPERT_ONLY]
    with ThreadPoolExecutor(jobs) as ex:
        return dict(ex.map(one, keys))
