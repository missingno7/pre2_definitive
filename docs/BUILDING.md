# Building

## Requirements

| What | Version | For |
|---|---|---|
| CMake | 3.20 or newer | everything |
| C++ compiler | C++20: GCC 12+, Clang, MSVC 2022 | everything. No compiler extensions are used; warnings are `-Wall -Wextra -pedantic` (`/W4`) |
| Ninja | any | recommended generator |
| SDL3 | 3.4.16 is what is tested | the program only (`PRE2_BUILD_APP`) |
| Python 3 | 3.8+ | the table generator, `tools/gen_tables.py` (not needed to build: its output is committed), and the packaging scripts |

The engine targets (`pre2-core`, `pre2-assets`, `pre2-game`, `pre2-audio`, `pre2-runtime`,
`pre2-render`, `pre2-app`) and the tests need only the compiler (`docs/ARCHITECTURE.md`, Layers).
Only `pre2-platform` and `pre2` (the program) need SDL3.

## Definitive Engine

All builds link the static C++20 library. On first configure CMake downloads the
public source archive of [804e87a9](https://github.com/missingno7/definitive_engine/commit/804e87a9d925b9abe3a484b17d150811ea3fdb94)
and checks its SHA-256 against `cmake/engine.cmake`. No sibling project is
searched. The game has no separate engine DLL, runtime download or font requirement.

For development or an offline build, point `-DDEF_ENGINE=/path/to/definitive_engine`
at an unpacked source tree. Use the same revision to reproduce the pinned build.
An override bypasses archive verification. Use a separate build directory when
testing another revision. An SDL-free build works with either source selection.

```sh
cmake -S . -B build/core -G Ninja -DPRE2_BUILD_APP=OFF -DPRE2_WERROR=ON
cmake --build build/core
ctest --test-dir build/core --output-on-failure --no-tests=error
```

The standard packages use the built-in bitmap font. For an output-resolution UI
build use `-DPRE2_TTF=ON -DSDL3_ttf_DIR=/path/to/lib/cmake/SDL3_ttf` with
SDL3_ttf 3.2 or newer. The engine stages Barlow Condensed SemiBold and its licence.
Check the additional library dependencies before distributing a custom build.
See [Android](../android/README.md) for the corresponding Gradle properties.

## Options

| Option | Default | Meaning |
|---|---|---|
| `PRE2_BUILD_APP` | ON | the SDL3 program `pre2` and `pre2-platform` |
| `PRE2_BUILD_TOOLS` | ON | the headless tools (`tools/`) |
| `PRE2_BUILD_TESTS` | ON | the tests (`tests/`, CTest) |
| `PRE2_BUILD_VERIFICATION` | OFF | the offline oracle; needs a checkout of the reconstruction (`PRE2_RECON_DIR`) |
| `PRE2_WERROR` | OFF | warnings are errors (`-Werror`, `/WX`); CI sets it |
| `PRE2_GAME_DATA` | empty | folder with the original game files; the tests that need them run only when it is set |
| `PRE2_RECON_DIR` | `../pre2_recon` | the reconstruction checkout, for `PRE2_BUILD_VERIFICATION` and table generation |

The build type defaults to Release. On Android (`ANDROID` set by the NDK toolchain) tools, tests
and verification are switched off.

## SDL3

The SDL3 CMake package is searched in this order:

1. `-DSDL3_DIR=<prefix>/lib/cmake/SDL3` (the folder with `SDL3Config.cmake`)
2. the environment variable `PRE2_SDL3_DIR`, with the same meaning (convenient in a shell profile)
3. CMake's normal package search: `-DCMAKE_PREFIX_PATH=<prefix>`, or the system's installation.

The program links SDL3 dynamically: `SDL3.dll` is copied beside `pre2_definitive.exe` after the build
(Windows), and the install step and the packaging scripts put it in the package. SDL3 releases
publish MinGW and MSVC development archives for Windows; for MinGW use the
`x86_64-w64-mingw32` folder of the `-mingw` archive, for MSVC the `cmake` folder of the `-VC`
archive. CI uses the pinned MinGW archive (version and SHA-256 are in
`.github/workflows/ci.yml`).

## Per platform

Windows, MinGW-w64 (the Windows release is built this way):

```
cmake -S . -B build -G Ninja -DSDL3_DIR=C:/path/to/SDL3/x86_64-w64-mingw32/lib/cmake/SDL3
cmake --build build
```

The executable is linked statically against the compiler runtime (`-static`), so only
`SDL3.dll` is needed beside it. It is a Windows-subsystem program (no console window); started
from a terminal it attaches to the terminal, and its output also goes to the log.

Windows, MSVC:

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DSDL3_DIR=C:/path/to/SDL3/cmake
cmake --build build --config Release
ctest --test-dir build -C Release
```

Linux: install SDL3 (a distribution package when there is one, or build it from the release
source archive and `cmake --install` it to a prefix), then
`cmake -S . -B build -G Ninja [-DCMAKE_PREFIX_PATH=<prefix>] && cmake --build build`.
The program finds a `libSDL3.so` beside itself (`INSTALL_RPATH` is `$ORIGIN`) after
`cmake --install`.

macOS: `brew install sdl3 ninja`, then as on Linux. Not tested by the author; CI builds the
engine and the tests there.

Android: `android/README.md`.

## Tests

`ctest --test-dir build --output-on-failure` (`-C Release` with a multi-configuration generator).
Tests that need the game files take them from `PRE2_GAME_DATA`: either they are not registered
when it is empty or they report "skipped" (exit code 77). CI has no game files. The headless
platform check, `pre2_definitive --platform-selftest`, needs no game files and may be run with
`SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy` on a machine without a display.

## Install and release packages

`cmake --install <build> --prefix <dir>` installs into `<dir>`:

```
pre2_definitive(.exe)  SDL3.dll (Windows)  pre2_definitive.txt
gamedata/PUT_GAME_FILES_HERE.txt              (no game file, ever)
pre2_definitive_licenses/THIRD_PARTY.md
pre2_definitive_licenses/SDL3.txt             (when SDL's licence text is next to the SDL3 package)
```

`tools/package_release.sh` (Git Bash with MinGW, Python 3) makes
`dist/Prehistorik2Definitive-<version>-windows-x64.zip` from a clean Release build in
`build/package-release`; `tools/package_linux.sh [--system-sdl]` makes the Linux `tar.gz`
(it builds the pinned SDL 3.4.16 from its source archive, fetched once into `build/deps` and
checked against its SHA-256, unless `--system-sdl`). Both compare the staged files with a fixed
list, refuse anything else (and any `*.SQZ` / `*.TRK`), and check that every imported or needed
library is in the package or part of the system. The version comes from `project(... VERSION)`.

## Version stamp

Configuring writes `<build>/generated/pre2_build_info.hpp` (`cmake/build_info.cmake`):

```c
#define PRE2_VERSION        "0.1.2"
#define PRE2_GIT_DESCRIBE   "<git describe --tags --always>[-modified]"
#define PRE2_VERSION_FULL   "0.1.2 (<describe>)"
```

A target that wants it links `pre2-build-info` (include directory and a dependency that refreshes
the header at every build, rewriting it only when its content changes) and includes
`pre2_build_info.hpp`. `-modified` means tracked files had uncommitted changes; `unknown` means
the build is not in a git checkout.

## Windows resources and the icon

`pre2_definitive.exe` carries version information (`cmake/pre2.rc.in`) and the icon
`cmake/pre2.ico`. Elsewhere the window gets its icon from `src/platform/icon_data.hpp`, the Linux
package ships `pre2_definitive.png` with a launcher entry to adapt, and the Android app has
launcher icons under `android/app/src/main/res`.

The icon's master is `tools/icon_grid.png`, a 19x16 pixel picture. `python tools/make_icon.py`
(Python 3 with Pillow, development only) regenerates every file above from it; the generated
files are committed, so a build needs neither Python nor Pillow.
