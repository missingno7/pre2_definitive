#!/usr/bin/env bash
# Repacks a folder made by tools/package_linux.sh for places without an installation:
#
#   tools/package_portable.sh appimage   FOLDER OUT.AppImage RUNTIME
#   tools/package_portable.sh portmaster FOLDER OUT.zip
#
# RUNTIME: the file runtime-<machine> of https://github.com/AppImage/type2-runtime; an AppImage is
# that file with the packed folder behind it. Neither package holds a game file.
set -euo pipefail
kind=$1 from=$2 out=$3 runtime=${4:-}
root="$(cd "$(dirname "$0")/.." && pwd)"
[ ! -e "$out" ] || { echo "$out is there already" >&2; exit 1; }
[ -x "$from/pre2_definitive" ] && [ -f "$from/libSDL3.so.0" ] || { echo "no program in $from" >&2; exit 1; }
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
case $kind in
appimage)
    dir="$work/AppDir"
    mkdir "$dir"
    cp "$from/pre2_definitive" "$from/libSDL3.so.0" "$from/pre2_definitive.png" "$dir/"
    cp -r "$from/pre2_definitive_licenses" "$dir/"
    cp "$root/packaging/appimage/AppRun" "$root/packaging/appimage/pre2_definitive.desktop" "$dir/"
    ln -s pre2_definitive.png "$dir/.DirIcon"
    chmod 755 "$dir/AppRun" "$dir/pre2_definitive"
    mksquashfs "$dir" "$work/fs" -root-owned -noappend -comp zstd -quiet
    cat "$runtime" "$work/fs" > "$out"
    chmod 755 "$out"
    ;;
portmaster)
    dir="$work/prehistorik2"
    mkdir -p "$dir/gamedata"
    cp "$from/pre2_definitive" "$from/libSDL3.so.0" "$root/packaging/portmaster/port.json" "$dir/"
    cp -r "$from/pre2_definitive_licenses" "$dir/"
    cp "$from/gamedata/PUT_GAME_FILES_HERE.txt" "$dir/gamedata/"
    cp "$root/packaging/portmaster/Prehistorik 2.sh" "$work/"
    chmod 755 "$work/Prehistorik 2.sh" "$dir/pre2_definitive"
    (cd "$work" && zip -qr out.zip "Prehistorik 2.sh" prehistorik2)
    mv "$work/out.zip" "$out"
    ;;
*) sed -n '2,9s/^# \{0,1\}//p' "$0"; exit 2 ;;
esac
ls -l "$out"
