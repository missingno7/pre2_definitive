"""Compare an integration build with a frozen native port and its independent C control."""
import argparse
import os
from hashlib import sha256
from tempfile import TemporaryDirectory
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("--data", type=Path, default=root.parent / "pre2_recon/assets")
parser.add_argument("--alternate-data", type=Path, help="Compare native frame and PCM hashes on a second release")
parser.add_argument("--engine", type=Path, help="Override the engine tools directory's source checkout")
parser.add_argument("--peer", type=Path, help="Additional native build to check at each cadence")
parser.add_argument("--work", type=Path, default=root / "build/proof")
parser.add_argument("--reference", type=Path, default=root / "build/reference")
parser.add_argument("--native", type=Path, default=root / "build/native")
parser.add_argument("--all", action="store_true")
parser.add_argument("--application", action="store_true", help="compare fixed-step SDL output to the frozen application")
parser.add_argument("--presentation", action="store_true",
                    help="compare presenter probe output with the independent native port")
args = parser.parse_args()
if args.engine is None:
    fetched = args.native / "_deps/definitive_engine-src"
    args.engine = fetched if fetched.is_dir() else root.parent / "definitive_engine"
sys.path.insert(0, str(args.engine / "tools"))
sys.path.insert(0, str(root / "tools/headless"))
from observations import first_difference
from run_all import ignore_args, ORDER

proof = args.work
proof.mkdir(exist_ok=True, parents=True)
suffix = ".exe" if sys.platform == "win32" else ""
control = args.reference / ("verification/pre2-ref-trace" + suffix)
baseline = args.reference / ("tools/headless/pre2-headless" + suffix)
candidate = args.native / ("tools/headless/pre2-headless" + suffix)
compare = [sys.executable, "-B", root / "verification/compare.py"]
pilots = ("level00", "respawn", "warp_bonus", "level0A")


def run(*cmd, expected=0, env=None):
    p = subprocess.run(cmd, capture_output=True, text=True, timeout=100, env=env)
    if p.returncode != expected:
        raise RuntimeError(f"{cmd}: {p.returncode}\n{p.stdout[:700]} {p.stderr[:500]}")
    return p.stdout


def observations(path):
    with path.open() as stream:
        for line in stream:
            if not line.strip() or line.startswith("#"):
                continue
            parts = line.split()
            fields = {}
            for i, token in enumerate(parts[3:]):
                k, sep, v = token.partition("=")
                fields[k if sep and k not in fields else str(i)] = v if sep else token
            yield " ".join(parts[:3]), fields


def alternate_release(name, scenario):
    common = ["--data", args.alternate_data, "--scenario", scenario, "--frames", "--pcm-hash"]
    expected = None
    with TemporaryDirectory(dir=proof) as directory:
        for label, build in (("base", args.reference), ("native", args.native), ("peer", args.peer)):
            if build is None:
                continue
            trace = Path(directory) / label
            run(build / candidate.relative_to(args.native), *common, "--trace", trace)
            actual = trace.read_bytes()
            if not actual or (expected is not None and actual != expected):
                raise ValueError(f"{name}: {label} trace differs on alternate game data")
            expected = actual


def check(name):
    sc = root / "verification/scenarios" / (name + ".scn")
    ref, base = [proof / (name + ext) for ext in (".ref", ".base")]
    # These two routes have a known exact reference stream from boot. Other
    # routes have documented differences in the reference machine's timers.
    exact_audio = name in ("fe_beginner", "fe_expert")
    def audio_args(tag):
        return ["--pcm", proof / f"{name}.{tag}.pcm"] if exact_audio else []

    run(control, "--assets", args.data, "--scenario", sc, "--out", ref, *audio_args("ref"))
    common = ["--data", args.data, "--scenario", sc, "--ref", ref]
    run(baseline, *common, "--trace", base, *audio_args("base"))
    rates = ("60", "120", "irregular") if name in pilots else ("60",)
    for rate in rates:
        tick = proof / f"{name}.{rate}"
        run(candidate, *common, "--trace", tick, "--cadence", rate, *audio_args("native"))
        if args.peer:
            peer = proof / f"{name}.peer.{rate}"
            run(args.peer / candidate.relative_to(args.native), *common, "--trace", peer, "--cadence", rate, *audio_args("peer"))
            if peer.read_bytes() != tick.read_bytes():
                raise ValueError(f"{name} {rate} peer: {first_difference(observations(peer), observations(tick))}")
        if base.read_bytes() != tick.read_bytes():
            raise ValueError(f"{name} {rate}: {first_difference(observations(base), observations(tick))}")
    if exact_audio:
        pcm = (proof / f"{name}.ref.pcm").read_bytes()
        if len(pcm) != 1732 * 168:
            raise ValueError(f"{name}: unexpected reference PCM length {len(pcm)}")
        for tag in (["base", "native", "peer"] if args.peer else ["base", "native"]):
            if (proof / f"{name}.{tag}.pcm").read_bytes() != pcm:
                raise ValueError(f"{name}: {tag} PCM differs from reference")
    if name in pilots and first_difference(observations(base), observations(tick)):
        raise ValueError(name)
    result = run(*compare, ref, tick, *ignore_args(name))
    if args.alternate_data:
        alternate_release(name, sc)
    sound = " | PCM exact" if exact_audio else ""
    other = " | alternate exact" if args.alternate_data else ""
    return f"{name}: {result.strip()} | native exact {','.join(rates)}{sound}{other}"


def presentation(build, folder):
    probe = build / ("tools/presenter_probe/pre2-presenter-probe" + suffix)
    folder.mkdir()
    run(probe, args.data, folder)
    return {image.name: sha256(image.read_bytes()).digest() for image in folder.glob("*.png")}


def application(build, mode):
    # Compare identical logical instants. A real-time frame cap cannot ensure
    # that both processes cross the last tick boundary on the same side.
    env = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software", SDL_AUDIO_DRIVER="dummy")
    with TemporaryDirectory(dir=proof) as directory:
        folder = Path(directory)
        options = ["--data", args.data, "--no-settings-file", "--no-audio", "--no-vsync",
                   "--level", "0", "--mode", mode, "--selftest", "10", "--selftest-fps", "60",
                   "--selftest-frames", folder / "frames", "--selftest-screen", folder / "screen.png"]
        if mode != "faithful":
            options.extend(["--modern-camera", "--smooth-transitions", "--smooth-fades", "--interpolate"])
        if mode == "widescreen":
            options.extend(["--simulation", "widescreen"])
        program = build / "src/shell" / ("pre2-client-probe" + suffix)
        if not program.is_file():
            program = program.with_name("pre2_definitive" + suffix)
        run(program, *options, env=env)
        frames = {p.name: sha256(p.read_bytes()).digest() for p in (folder / "frames").iterdir()}
        if len(frames) != 601:
            raise ValueError(f"{mode}: expected 601 frames, got {len(frames)}")
        frames["final screen"] = sha256((folder / "screen.png").read_bytes()).digest()
        return frames


if args.application:
    for mode in ("faithful", "enhanced", "widescreen"):
        expected = application(args.reference, mode)
        actual = application(args.native, mode)
        for key in sorted(expected.keys() | actual.keys()):
            if expected.get(key) != actual.get(key):
                raise ValueError(f"{mode}: application differs at {key}")
        print(f"{mode}: 601 frames and final screen identical", flush=True)


if args.presentation:
    with TemporaryDirectory(dir=proof) as work:
        expected = presentation(args.reference, Path(work) / "reference")
        actual = presentation(args.native, Path(work) / "engine")
        if args.peer and presentation(args.peer, Path(work) / "peer") != actual:
            raise ValueError("Presenter output differs from additional native build")
        if len(expected) != 94:
            raise ValueError(f"Expected 94 reference PNGs, got {len(expected)}")
        for name in sorted(expected.keys() | actual.keys()):
            if expected.get(name) != actual.get(name):
                raise ValueError(f"Presenter output differs or is missing: {name}")
        print(f"Presenter: {len(expected)} byte-identical PNGs", flush=True)


with ThreadPoolExecutor(max_workers=3) as pool:
    for result in pool.map(check, ORDER if args.all else pilots):
        print(result, flush=True)

base = proof / "level00.base"
lines = base.read_text().splitlines(keepends=True)
i = next(i for i, line in enumerate(lines) if line.startswith("T 0:7 player "))
mutant = proof / "mutation.trace"
mutant.write_text("".join(lines[:i] + [lines[i].replace("PlayerX=", "PlayerX=F", 1)] + lines[i+1:]))
diff = first_difference(observations(base), observations(mutant))
report = run(*compare, base, mutant, expected=1)
if not diff or (diff.kind, diff.key, diff.field) != ("different", "T 0:7 player", "PlayerX") or (
        "first divergence: T 0:7 " not in report or "player.PlayerX" not in report):
    raise ValueError((diff, report[:400]))
missing = proof / "missing.trace"
missing.write_text("".join(lines[:i] + lines[i+1:]))
gap = first_difference(observations(base), observations(missing))
if not gap or gap.kind != "incomplete" or gap.key != diff.key:
    raise ValueError(gap)
print("Both comparators located T 0:7 player.PlayerX. Missing player observation classified incomplete.")
