#!/usr/bin/env bash
# Builds a Linux release of Prehistorik 2 Definitive and packs it into a tar.gz.
#
#   tools/package_linux.sh [--system-sdl]
#
# A clean Release build of the program alone (no tools, no tests) in
# build/package-linux/, installed (cmake --install) into
# dist/Prehistorik2Definitive-<version>-linux-<machine>/ and packed beside it.
# <machine> is the one it runs on: x86_64 or aarch64.
# The package holds the program, libSDL3.so.0 beside it (found through
# $ORIGIN), the player's README (pre2_definitive.txt), the icon
# (pre2_definitive.png) and a launcher entry to adapt (pre2_definitive.desktop), the notices
# (pre2_definitive_licenses/), the SDL licence text and an
# empty gamedata/ folder with PUT_GAME_FILES_HERE.txt. It never contains game
# data: the script compares the staged files with the list below and stops on
# anything else.
#
# SDL is the pinned version, built from its source archive: the archive is
# taken from build/deps/ when it is there and fetched from SDL's releases
# otherwise, and must match the digest below either way. With --system-sdl the
# system's SDL3 is used and bundled instead (a quick local package; not what a
# release is made with). Building SDL needs its usual development packages
# (X11/Wayland, ALSA/PulseAudio, ... see .github/workflows/release.yml).
#
# The program is linked against the C library of the build machine, so build a
# release on the oldest distribution it should run on.
set -euo pipefail

sdl_version=3.4.16
sdl_sha256=7322236cd12090c3eb40b9728be4d49c76f66ad17d04369584d4ecad5cf77c68
sdl_url="https://github.com/libsdl-org/SDL/releases/download/release-$sdl_version/SDL3-$sdl_version.tar.gz"

root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"
system_sdl=0
[ "${1:-}" = "--system-sdl" ] && system_sdl=1

# The only files a package may hold (paths relative to its folder).
allowed=(
    "pre2_definitive"
    "libSDL3.so.0"
    "pre2_definitive.txt"
    "pre2_definitive.png"
    "pre2_definitive.desktop"
    "pre2_definitive_licenses/LICENSE.txt"
    "pre2_definitive_licenses/THIRD_PARTY.md"
    "gamedata/PUT_GAME_FILES_HERE.txt"
    "pre2_definitive_licenses/SDL3.txt"
)

sdl_args=()
sdl_licence=""
if [ "$system_sdl" = 0 ]; then
    deps="$root/build/deps"
    mkdir -p "$deps"
    archive="$deps/SDL3-$sdl_version.tar.gz"
    [ -f "$archive" ] || curl -fsSL -o "$archive" "$sdl_url"
    echo "$sdl_sha256  $archive" | sha256sum -c -
    src="$deps/SDL3-$sdl_version"
    prefix="$deps/sdl3-linux"
    if [ ! -f "$prefix/lib/cmake/SDL3/SDL3Config.cmake" ]; then
        rm -rf "$src" "$prefix"
        tar -xzf "$archive" -C "$deps"
        cmake -S "$src" -B "$src/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
            -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF \
            -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_INSTALL_LIBDIR=lib > /dev/null
        cmake --build "$src/build"
        cmake --install "$src/build" > /dev/null
    fi
    sdl_args=(-DSDL3_DIR="$prefix/lib/cmake/SDL3")
    sdl_licence="$src/LICENSE.txt"
fi

build="$root/build/package-linux"
rm -rf "$build"   # always a clean build
cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DPRE2_BUILD_APP=ON -DPRE2_BUILD_TOOLS=OFF -DPRE2_BUILD_TESTS=OFF \
    -DPRE2_BUILD_VERIFICATION=OFF -DPRE2_GAME_DATA= \
    -DCMAKE_EXE_LINKER_FLAGS="-static-libstdc++ -static-libgcc" "${sdl_args[@]}" > /dev/null
cmake --build "$build" --target pre2

info="$build/generated/pre2_build_info.hpp"
version="$(sed -n 's/^#define PRE2_VERSION "\(.*\)"$/\1/p' "$info")"
describe="$(sed -n 's/^#define PRE2_GIT_DESCRIBE "\(.*\)"$/\1/p' "$info")"
[ -n "$version" ] || { echo "error: no version in $info" >&2; exit 1; }
case "$describe" in
    *-modified) echo "warning: built from a working tree with changes ($describe)" >&2 ;;
esac

name="Prehistorik2Definitive-$version-linux-$(uname -m)"
out="$root/dist"
stage="$out/$name"
rm -rf "$stage" "$out/$name.tar.gz"
mkdir -p "$out"
cmake --install "$build" --prefix "$stage" > /dev/null

# SDL beside the program.
needed="$(objdump -p "$stage/pre2_definitive" | sed -n 's/^\s*NEEDED\s*//p')"
case "$needed" in
    *libSDL3.so.0*) ;;
    *) echo "error: the program does not use libSDL3.so.0" >&2; exit 1 ;;
esac
if [ "$system_sdl" = 0 ]; then
    # The installed program looks beside itself ($ORIGIN), where the library is not yet.
    sdl_lib="$prefix/lib/libSDL3.so.0"
else
    sdl_lib="$(ldd "$stage/pre2_definitive" | sed -n 's/^\s*libSDL3\.so\.0 => \(\/\S*\).*/\1/p')"
fi
[ -f "$sdl_lib" ] || { echo "error: libSDL3.so.0 was not found (${sdl_lib:-no path})" >&2; exit 1; }
cp -L "$sdl_lib" "$stage/libSDL3.so.0"
if [ -z "$sdl_licence" ]; then
    sdl_licence="$(ls /usr/share/doc/libsdl3-0*/copyright 2> /dev/null | head -1 || true)"
fi
[ -f "$sdl_licence" ] || { echo "error: SDL's licence text was not found" >&2; exit 1; }
mkdir -p "$stage/pre2_definitive_licenses"
cp "$sdl_licence" "$stage/pre2_definitive_licenses/SDL3.txt"

# Nothing but what is listed (no game data can slip in).
actual="$(cd "$stage" && find . -type f | sed 's|^\./||' | LC_ALL=C sort)"
expected="$(printf '%s\n' "${allowed[@]}" | LC_ALL=C sort)"
if [ "$actual" != "$expected" ]; then
    echo "error: the staged files are not the listed ones." >&2
    echo "expected:" >&2; echo "$expected" | sed 's/^/  /' >&2
    echo "found:" >&2; echo "$actual" | sed 's/^/  /' >&2
    exit 1
fi
if echo "$actual" | grep -qiE '\.(sqz|trk)$'; then
    echo "error: a game data file is in the package" >&2
    exit 1
fi

# Every library the program needs is in the package, or is the C library or
# a driver-provided one.
missing=0
for f in "$stage/pre2_definitive"; do
    while read -r lib; do
        case "$lib" in
            libc.so.6|libm.so.6|libdl.so.2|libpthread.so.0|librt.so.1|ld-linux-x86-64.so.2|ld-linux-aarch64.so.1|libgcc_s.so.1) continue ;;
        esac
        if [ ! -f "$stage/$lib" ]; then
            echo "error: $(basename "$f") needs $lib, which is not in the package" >&2
            missing=1
        fi
    done < <(objdump -p "$f" | sed -n 's/^\s*NEEDED\s*//p')
done
[ "$missing" = 0 ] || exit 1
objdump -p "$stage/pre2_definitive" | grep -E 'R(UN)?PATH +\$ORIGIN *$' > /dev/null || {
    echo "error: the program does not look for its libraries beside itself" >&2
    exit 1
}

tar -C "$out" -czf "$out/$name.tar.gz" "$name"
echo "Prehistorik 2 Definitive $version ($describe)"
tar -tzf "$out/$name.tar.gz" | sed 's/^/  /'
echo "package: $out/$name.tar.gz"
(cd "$out" && sha256sum "$name.tar.gz")
