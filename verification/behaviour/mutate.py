#!/usr/bin/env python3
"""Does the corpus notice a wrong game? Changes one thing in the gameplay sources, builds, replays.

  python verification/behaviour/mutate.py --count 200 [--seed 1] [--jobs 8] [--match player]

A change that no case notices ("survived") is either without effect on gameplay (presentation, the
widescreen simulation, a value that the next line overwrites) or a behaviour that the corpus does
not hold: each survivor is worth a look. The working tree is never touched: every job has its own
copy under --work. Result: <work>/mutants.tsv.
"""
import argparse
import filecmp
import os
import queue
import random
import re
import shutil
import subprocess
import threading

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
COPY = ["CMakeLists.txt", "cmake", "src", "tests", "assets", "tools"]
# Pictures and the project's own additions are not what the corpus is about.
SKIP_FILE = re.compile(r"present_|/view\.cpp|/pools\.cpp|follow_camera|screens_|play_wipes|/game\.cpp|scheduler")
# The modern camera's functions, which live beside the original's in camera.cpp.
SKIP_FUNCTION = re.compile(r"modern|camera_band_row|move_camera_[xy]")
SKIP_LINE = re.compile(r"^\s*(//|#|using|namespace|inline|constexpr|static|case|return;|\}|struct|template)|unreachable_quirk|static_assert|[Ww]ide|[Mm]odern|generation|"
                       r"scene|publish|view\.|palette|g\.out|source|present|joy|variant|fade|shake|follow::|capture|audio|pool_grow|has_region|trace_only")
RULES = [(r"(?<![<>=!-])<(?![<=])(?= )", "<="), (r"(?<![<>=!-])>(?![>=])(?= )", ">="), (r" <= ", " < "), (r" >= ", " > "), (r" == ", " != "), (r" != ", " == "),
         (r" && ", " || "), (r" \+ ", " - "), (r" - ", " + "), (r" & ", " | ")]


def mutants():
    """Every possible single change: (file, line number, old line, new line)."""
    out = []
    for d in ("game", "runtime"):
        for f in sorted(os.listdir(os.path.join(ROOT, "src", d))):
            p = "src/%s/%s" % (d, f)
            if not f.endswith(".cpp") or SKIP_FILE.search(p):
                continue
            with open(os.path.join(ROOT, p), encoding="utf-8") as fh:
                function = ""
                for n, full in enumerate(fh.read().split("\n")):
                    code, c, comment = full.partition("//")
                    if re.match(r"[A-Za-z].*\(", code):
                        function = code
                    if SKIP_LINE.search(code) or SKIP_FUNCTION.search(function) or not code.strip():
                        continue
                    for pat, to in RULES:
                        for m in re.finditer(pat, code):
                            out.append((p, n, full, code[:m.start()] + to + code[m.end():] + c + comment))
                    for m in re.finditer(r"(?<![\w.])(0x[0-9A-Fa-f]+|\d+)(?![\w.])", code):
                        v = int(m[1], 0) + 1
                        out.append((p, n, full, code[:m.start()] + ("0x%X" % v if "x" in m[1] else str(v)) + code[m.end():] + c + comment))
                    if re.match(r"\s*(if \(.*\) )?[\w.\[\]>-]+(\([\w., ]*\)| [-+|&]?= .*);\s*$", code):
                        out.append((p, n, full, re.sub(r"[\w.\[\]>-]+(\([\w., ]*\)| [-+|&]?= .*);\s*$", "{}", code) + c + comment))
    return out


def copy_changed(s, t):
    """Copy a file only when it differs, and then with today's date: with the original's date the
    build would keep the object file of the last mutant of an earlier run."""
    if not (os.path.exists(t) and filecmp.cmp(s, t, shallow=False)):
        shutil.copyfile(s, t)
    return t


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--count", type=int, default=100)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--jobs", type=int, default=8)
    ap.add_argument("--match", default="")
    ap.add_argument("--again", metavar="TSV", help="instead: the survivors of an earlier result")
    ap.add_argument("--corpus", default=os.path.join(ROOT, "tests", "behaviour", "corpus"))
    ap.add_argument("--work", default=os.path.join(ROOT, "build", "behaviour-mutants"))
    ap.add_argument("--data", default=os.environ.get("PRE2_GAME_DATA"))
    a = ap.parse_args()
    a.work = os.path.abspath(a.work)        # its programs are started by this path
    todo = [m for m in mutants() if re.search(a.match, m[0])]
    print("%d possible changes" % len(todo))
    if a.again:
        with open(a.again, encoding="utf-8") as f:
            old = {tuple(ln.rstrip("\n").split("\t")[1:5]) for ln in f if ln.startswith("survived")}
        todo = [m for m in todo if (m[0], str(m[1] + 1), m[2].strip(), m[3].strip()) in old]
    else:
        todo = random.Random(a.seed).sample(todo, min(a.count, len(todo)))
    work, done, lock = queue.Queue(), [], threading.Lock()
    for m in todo:
        work.put(m)
    cases = [os.path.join(a.corpus, f) for f in sorted(os.listdir(a.corpus)) if f.endswith(".txt")]

    def job(k):
        tree, build = os.path.join(a.work, "tree%d" % k), os.path.join(a.work, "build%d" % k)
        for c in COPY:
            s, t = os.path.join(ROOT, c), os.path.join(tree, c)
            if os.path.isdir(s):
                shutil.copytree(s, t, dirs_exist_ok=True, copy_function=copy_changed)
            elif os.path.exists(s):
                os.makedirs(tree, exist_ok=True)
                copy_changed(s, t)
        sh = lambda *c, **kw: subprocess.run(c, capture_output=True, text=True, errors="replace", **kw)     # noqa: E731
        r = sh("cmake", "-S", tree, "-B", build, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release", "-DPRE2_BUILD_APP=OFF", "-DPRE2_BUILD_TOOLS=OFF")
        make = ("cmake", "--build", build, "--target", "pre2-behaviour-test", "-j", "4")
        exe = os.path.join(build, "tests", "behaviour", "pre2-behaviour-test" + (".exe" if os.name == "nt" else ""))
        if r.returncode or sh(*make).returncode or sh(exe, a.data, *cases, timeout=600).returncode:
            print("the unchanged game does not build or does not match the corpus (job %d)\n%s" % (k, r.stderr[-500:]), flush=True)
            os._exit(1)
        while True:
            try:
                p, n, old, new = work.get_nowait()
            except queue.Empty:
                return
            path = os.path.join(tree, p)
            with open(path, encoding="utf-8") as f:
                before = f.read()
            ls = before.split("\n")
            ls[n] = new
            with open(path, "w", encoding="utf-8", newline="\n") as f:
                f.write("\n".join(ls))
            how = ""
            if sh(*make).returncode:
                verdict = "no-build"
            else:
                try:
                    t = sh(exe, a.data, *cases, "--quick", timeout=300)
                    verdict = "survived" if t.returncode == 0 else "noticed"
                    how = (t.stdout.splitlines() or [""])[0].rpartition(" ")[2]
                except subprocess.TimeoutExpired:
                    verdict = "noticed"
                    how = "hangs"
            with open(path, "w", encoding="utf-8", newline="\n") as f:
                f.write(before)
            with lock:
                done.append((verdict, p, n + 1, old.strip(), new.strip(), how))
                print("%4d/%d %-9s %s:%d %s" % (len(done), len(todo), verdict, p, n + 1, new.strip()[:100]), flush=True)

    os.makedirs(a.work, exist_ok=True)
    ts = [threading.Thread(target=job, args=(k,)) for k in range(min(a.jobs, len(todo)))]
    [t.start() for t in ts], [t.join() for t in ts]
    with open(os.path.join(a.work, "mutants.tsv"), "w", encoding="utf-8", newline="\n") as f:
        f.writelines("\t".join(map(str, d)) + "\n" for d in sorted(done, key=lambda d: (d[0] != "survived", d[1], d[2])))
    n = {v: sum(d[0] == v for d in done) for v in ("noticed", "survived", "no-build")}
    print("noticed %(noticed)d, survived %(survived)d, not built %(no-build)d" % n)


if __name__ == "__main__":
    main()
