#!/usr/bin/env bash
# Builds a Windows release of Prehistorik 2 Definitive and packs it into a ZIP.
#
#   tools/package_release.sh            (from Git Bash, in the repository)
#
# A clean Release build of the program alone (no tools, no tests) in
# build/package-release/, installed (cmake --install) into
# dist/Prehistorik2Definitive-<version>-windows-x64/ and zipped beside it.
# The package holds the program, SDL3.dll, the player's README (pre2_definitive.txt),
# the notices (pre2_definitive_licenses/), the SDL licence text and an empty gamedata/ folder with
# PUT_GAME_FILES_HERE.txt. It never contains game data: the script compares
# the staged files with the list below and stops on anything else.
#
# Needs: a MinGW-w64 GCC toolchain, CMake, Ninja, Python 3 and SDL3 (set
# PRE2_SDL3_DIR or SDL3_DIR to the folder with SDL3Config.cmake; for a
# private machine setup tools/dev/env.sh is sourced when it exists).
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"
if [ -f tools/dev/env.sh ]; then
    # shellcheck disable=SC1091
    source tools/dev/env.sh
fi
if [ -z "${SDL3_DIR:-}" ] && [ -n "${PRE2_SDL3_DIR:-}" ]; then
    export SDL3_DIR="$PRE2_SDL3_DIR"
fi
[ -n "${SDL3_DIR:-}" ] || { echo "error: set PRE2_SDL3_DIR or SDL3_DIR to the folder with SDL3Config.cmake" >&2; exit 1; }
py="$(command -v python3 || command -v python || true)"
[ -n "$py" ] || { echo "error: Python 3 is needed (for the ZIP)" >&2; exit 1; }

# The only files a package may hold (paths relative to its folder).
allowed=(
    "pre2_definitive.exe"
    "SDL3.dll"
    "pre2_definitive.txt"
    "pre2_definitive_licenses/LICENSE.txt"
    "pre2_definitive_licenses/THIRD_PARTY.md"
    "gamedata/PUT_GAME_FILES_HERE.txt"
    "pre2_definitive_licenses/SDL3.txt"
)
# DLLs the program may import besides the ones in the package.
system_dlls='^(kernel32|user32|gdi32|msvcrt|advapi32|shell32|ole32|oleaut32|imm32|winmm|version|setupapi|cfgmgr32|ws2_32|shlwapi|comdlg32|ntdll|bcrypt|crypt32|dwmapi|uxtheme|hid|dinput8|xinput1_4|d3d9|d3d11|dxgi|api-ms-win-.*)\.dll$'

build="$root/build/package-release"
rm -rf "$build"   # always a clean build
cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DPRE2_BUILD_APP=ON -DPRE2_BUILD_TOOLS=OFF -DPRE2_BUILD_TESTS=OFF \
    -DPRE2_BUILD_VERIFICATION=OFF -DPRE2_GAME_DATA= -DSDL3_DIR="$SDL3_DIR" > /dev/null
cmake --build "$build" --target pre2

info="$build/generated/pre2_build_info.hpp"
version="$(sed -n 's/^#define PRE2_VERSION "\(.*\)"$/\1/p' "$info")"
describe="$(sed -n 's/^#define PRE2_GIT_DESCRIBE "\(.*\)"$/\1/p' "$info")"
[ -n "$version" ] || { echo "error: no version in $info" >&2; exit 1; }
case "$describe" in
    *-modified) echo "warning: built from a working tree with changes ($describe)" >&2 ;;
esac

name="Prehistorik2Definitive-$version-windows-x64"
out="$root/dist"
stage="$out/$name"
rm -rf "$stage" "$out/$name.zip"
mkdir -p "$out"
cmake --install "$build" --prefix "$stage" > /dev/null

# Nothing but what is listed (no game data can slip in).
actual="$(cd "$stage" && find . -type f | sed 's|^\./||' | LC_ALL=C sort)"
expected="$(printf '%s\n' "${allowed[@]}" | LC_ALL=C sort)"
if [ "$actual" != "$expected" ]; then
    echo "error: the staged files are not the listed ones." >&2
    echo "expected:" >&2; echo "$expected" | sed 's/^/  /' >&2
    echo "found:" >&2; echo "$actual" | sed 's/^/  /' >&2
    exit 1
fi
if echo "$actual" | grep -qiE '\.(sqz|trk)$|(^|/)pre2\.sqz$'; then
    echo "error: a game data file is in the package" >&2
    exit 1
fi

# The program carries its icon (cmake/pre2.ico is in its resources: they are larger than the .ico).
ico_size="$(wc -c < "$root/cmake/pre2.ico")"
rsrc_hex="$(objdump -h "$stage/pre2_definitive.exe" | awk '$2 == ".rsrc" { print $3 }')"
if [ "$((16#${rsrc_hex:-0}))" -le "$ico_size" ]; then
    echo "error: pre2_definitive.exe does not carry the icon (cmake/pre2.ico)" >&2
    exit 1
fi

# Every DLL the program imports is in the package or part of Windows.
missing=0
for f in "$stage/pre2_definitive.exe" "$stage/SDL3.dll"; do
    while read -r dll; do
        lower="$(echo "$dll" | tr 'A-Z' 'a-z')"
        if echo "$lower" | grep -qE "$system_dlls"; then continue; fi
        if [ ! -f "$stage/$dll" ]; then
            echo "error: $(basename "$f") needs $dll, which is not in the package" >&2
            missing=1
        fi
    done < <(objdump -p "$f" | sed -n 's/^\s*DLL Name: //p')
done
[ "$missing" = 0 ] || exit 1

"$py" - "$out" "$name" <<'PYEOF'
import os, sys, zipfile
out, name = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(os.path.join(out, name + '.zip'), 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for base, dirs, files in os.walk(os.path.join(out, name)):
        dirs.sort()
        for f in sorted(files):
            p = os.path.join(base, f)
            z.write(p, os.path.relpath(p, out).replace(os.sep, '/'))
PYEOF

echo "Prehistorik 2 Definitive $version ($describe)"
"$py" -c "import sys, zipfile; [print('  ' + n) for n in zipfile.ZipFile(sys.argv[1]).namelist()]" "$out/$name.zip"
echo "package: $out/$name.zip ($(du -h "$out/$name.zip" | cut -f1))"
(cd "$out" && sha256sum "$name.zip")
