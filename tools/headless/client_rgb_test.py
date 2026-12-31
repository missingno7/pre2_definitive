"""Read the original RGB hashes from saved VGA traces and compare settled SDL output."""
import argparse
from pathlib import Path
import subprocess
import sys


# Each row binds the native publication ordinal to the original VGA observation.
# Match by ordinal and tick, independently of the picture hash.
CASES = (
    ("menu and MODE", "fe_beginner", "fe_beginner.vga", 480, 480, 205),
    ("world-map scroll", "level00", "level00.trace", 100, 755, 31),
    ("play at the left camera limit", "level00", "level00.trace", 656, 1312, 19),
    ("normal play", "level00", "level00.trace", 720, 1376, 90),
    ("exit transition", "exit_tally", "exit_tally.trace", 974, 1631, 12),
    ("level 8 boss", "boss08", "boss08.trace", 1267, 1926, 19),
    ("boss foreground endpoint", "boss08", "boss08.trace", 923, 1581, 2),
    ("boss gauge during camera shake", "boss08", "boss08.trace", 821, 1479, 1),
    ("boss gauge while settled", "boss08", "boss08.trace", 876, 1534, 1),
)


def read(path):
    pictures, readbacks = {}, {}
    with path.open(encoding="utf-8") as source:
        for line in source:
            if line.startswith("V "):
                _, key, _, ordinal, checksum, *_ = line.split()
                pictures[int(ordinal[2:])] = (key, checksum[5:])
            elif line.startswith("R "):
                _, ordinal, checksum = line.split()
                readbacks[int(ordinal)] = checksum
    return pictures, readbacks


def verify(args):
    if not (args.references / "level00.trace").is_file():
        print("Saved original VGA traces are unavailable")
        return 77
    native = {}
    total = 0
    for label, scenario, ref, start, original_start, count in CASES:
        if scenario not in native:
            path = args.output / f"{scenario}.trace"
            subprocess.run([str(args.probe), "--data", str(args.data), "--scenario",
                            str(args.scenarios / f"{scenario}.scn"), "--ref",
                            str(args.references / ref), "--trace", str(path),
                            "--client-readback", args.path], check=True)
            native[scenario] = read(path)
        expected, _ = read(args.references / ref)
        publications, pixels = native[scenario]
        for n in range(start, start + count):
            original_tick, checksum = expected[original_start + n - start]
            if publications.get(n, (None,))[0] != original_tick or pixels.get(n) != checksum:
                raise ValueError(f"{args.path} {label} {original_tick}, publication {n}: "
                                 f"original RGB {checksum}, SDL RGB {pixels.get(n)}")
        print(f"{label}: {count} original RGB hashes matched")
        total += count
    print(f"{args.path}: {total} matched SDL readbacks")
    return 0


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("probe", "data", "references", "scenarios", "output"):
        parser.add_argument(f"--{field}", type=Path, required=True)
    parser.add_argument("--path", choices=("desktop", "touch"), required=True)
    sys.exit(verify(parser.parse_args()))
