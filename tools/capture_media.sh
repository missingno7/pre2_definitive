#!/usr/bin/env bash
# The README's pictures and gameplay clip, taken from the built program.
#
#   tools/capture_media.sh <game-folder> [program]
#
# <game-folder> holds the original game files. [program] is the built
# pre2-client-probe (default: build/src/shell/pre2-client-probe, with .exe on
# Windows). Needs ffmpeg on PATH. Writes docs/media/*.png and
# docs/media/gameplay.gif.
#
# Nothing here is played by hand. The clip and the two views are the game's own
# recorded demo, which comes up when the menu is left alone (--selftest-idle);
# the program renders every picture at a fixed game time (--selftest-frames),
# so the result does not depend on the machine's speed. The other pictures are
# the program's scripted self-test. Windows open briefly while it runs.
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
game="$(cd "${1:?usage: tools/capture_media.sh <game-folder> [program]}" && pwd)"
exe="${2:-$root/build/src/shell/pre2-client-probe}"
[ -x "$exe" ] || exe="$exe.exe"
[ -x "$exe" ] || { echo "capture_media: program not found: $exe" >&2; exit 1; }
out="$root/docs/media"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir -p "$out"

# Square pixels, so that an enlarged picture stays crisp; 1995, so that the game
# starts without its "oldies" page, which waits for a key.
common=(--data "$game" --no-settings-file --no-audio --no-vsync --year 1995 --pixel-aspect square)

run() { "$exe" "${common[@]}" "$@" > "$work/log.txt" 2>&1 || { cat "$work/log.txt" >&2; exit 1; }; }

# The demo from $2 seconds of game time for $3 seconds, 25 pictures a second,
# into $work/$1. Arguments after that: the display settings.
demo() {
    local name="$1" from="$2" length="$3"
    shift 3
    run --selftest "$(awk "BEGIN { print $from + $length }")" --selftest-idle \
        --selftest-frames "$work/$name" --selftest-fps 25 --selftest-from "$from" "$@"
}

# One picture of the demo at $2 seconds, enlarged twice, as docs/media/$1.png.
still() {
    local name="$1" at="$2"
    shift 2
    demo "$name" "$at" 0.04 "$@"
    ffmpeg -v error -y -i "$work/$name/frame-00000.png" -vf "scale=iw*2:ih*2:flags=neighbor" \
        -frames:v 1 -update 1 "$out/$name.png"
}

# The window as the player sees it, picture and interface, as docs/media/$1.png.
window() {
    local name="$1"
    shift
    run --window-scale 3 --selftest-window-shot "$work/$name.png" "$@"
    ffmpeg -v error -y -i "$work/$name.png" -frames:v 1 -update 1 "$out/$name.png"
}

wide=(--mode widescreen --aspect 16:9 --interpolate --smooth-transitions --smooth-fades)

# The clip: twelve seconds of the demo in the widescreen picture with smooth
# movement. 25 pictures a second is a GIF's 4/100 s frame exactly.
demo clip 68 12 "${wide[@]}"
ffmpeg -v error -y -framerate 25 -i "$work/clip/frame-%05d.png" \
    -vf "scale=iw*2:ih*2:flags=neighbor,split[a][b];[a]palettegen=stats_mode=full[p];[b][p]paletteuse=dither=none" \
    "$out/gameplay.gif"

# The same moment of the demo twice: the original picture, and the widescreen one.
still original 79 --mode faithful
still widescreen 79 "${wide[@]}"

# The settings over a paused game, and the touch controls in a game.
window settings --selftest 60 --selftest-idle --selftest-menu overlay "${wide[@]}"
window touch --selftest 9 --touch --level 0 "${wide[@]}"

ls -l "$out"
