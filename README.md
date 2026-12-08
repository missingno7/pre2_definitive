# Prehistorik 2 Definitive

A complete native reimplementation of the DOS game Prehistorik 2 (Titus, 1993) in C++20 with
SDL3 and CMake. It reproduces the original's game logic, renderer and music player and plays the
game as the DOS program did by default; the places where it knowingly differs are listed in
[`docs/DEVIATIONS.md`](docs/DEVIATIONS.md), and anything not listed there is a defect.

It is an unofficial fan project and is not affiliated with the makers of the original.

**The original game files are required and are not included.** The repository, the release
packages and the Android APK contain no game data, and the build never fetches any. You need
your own copy of Prehistorik 2.

Licence: not yet chosen.

## Game files

The program reads 51 files of the original game: 39 `*.SQZ` files and 12 `*.TRK` music files. The
exact list is in [`docs/release/PUT_GAME_FILES_HERE.txt`](docs/release/PUT_GAME_FILES_HERE.txt)
(also in a release package, in its `gamedata/` folder). Names are matched without regard to case.
`PRE2.EXE` and `PRE2.SQZ` are not needed and are never read. The files are only read.

The program looks for the folder in this order and uses the first that applies:

1. `--data DIR`
2. the environment variable `PRE2_GAME_DATA`
3. `gamedata/` next to the executable
4. `gamedata/` in the user data folder (below)
5. Android only: `gamedata/` in the app's external storage folder (`android/README.md`)

`--data` and `PRE2_GAME_DATA` are taken as given; for the others the first existing `gamedata`
folder wins. If the files are missing or damaged the program says which and where it looked
(exit code 3).

The user data folder is SDL's preference folder: `%APPDATA%\Prehistorik2Definitive\Prehistorik2`
on Windows, `~/.local/share/Prehistorik2Definitive/Prehistorik2` on Linux,
`~/Library/Application Support/Prehistorik2Definitive/Prehistorik2` on macOS. The log
(`pre2.log`, and `pre2.old.log` for the run before) is written there.

## Run

```
pre2 [options]
  --data DIR           the folder with the original game files
  --fullscreen         start fullscreen (Alt+Enter or F11 toggles)
  --f11-fire           F11 is the game's alternate fire key, not the fullscreen toggle
  --integer            integer scaling
  --linear             linear filtering (default: nearest)
  --no-vsync           do not wait for the display
  --no-audio           no sound
  --frames N           exit after N presented frames
  --level N            testing: start a game at level N (0..15), skipping the start-up
  --expert             testing: with --level, in expert mode
  --selftest SECONDS   run the real game for SECONDS of logical time with a scripted key
                       schedule, print statistics, exit 0 on success
  --selftest-shot FILE with --selftest: write the last presented picture (PNG)
  --platform-selftest  headless check of the platform layer; exit code 0 on success
  --version            print the version
  --help, -h           print this list
```

(`pre2 --help` prints the authoritative list; `src/shell/options.cpp`.) The window is 4:3
(960x720 to start) and scales; the game's own picture is 320x200.

## Keys

The game reads the PC keyboard as the original did; the keys below are from the input code
(`src/game/input.cpp`, `src/platform/platform_input.cpp`).

| Action | Keys |
|---|---|
| Left / right | Left, Right arrows (also `\` or `L` for left, keypad `+` or `;` for right) |
| Up (jump) / down | Up, Down arrows (also `Q` or `` ` `` for up, `A` or keypad `-` for down) |
| Fire, confirm in menus | Space, Enter (F11 with `--f11-fire`) |
| Look around | keypad 5 |
| Pause | P |
| Leave | Esc |
| Main menu | 1, Space or Enter: new game (mode selection); 2: enter a level code |
| Fullscreen | Alt+Enter, F11 (F11 is left to the game with `--f11-fire`) |

Gamepads (the defaults, `GamepadMapping` in `src/platform/platform.hpp`): D-pad and left stick
move; A (south) jumps; B, X and the right trigger fire; Y and the right shoulder look around; the
left shoulder is Enter; Start pauses; Back leaves. Touch controls are not implemented yet.

## Build

Needs CMake 3.20 or newer, a C++20 compiler (GCC 12, Clang, MSVC 2022) and, for the program,
SDL3 (3.4.16 is the version used). The engine and the tests need no SDL.
[`docs/BUILDING.md`](docs/BUILDING.md) has the details, options and dependencies.

Windows (MinGW-w64, from a shell with GCC, CMake and Ninja on the path):

```
cmake -S . -B build -G Ninja -DSDL3_DIR=<SDL3 folder>/lib/cmake/SDL3
cmake --build build
build/src/shell/pre2.exe --data <folder with the game files>
```

Windows (MSVC): `cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DSDL3_DIR=<...>` then
`cmake --build build --config Release`; the program is `build\src\shell\Release\pre2.exe`.

Linux: install SDL3 development files (or build SDL3 and set `CMAKE_PREFIX_PATH`), then
`cmake -S . -B build -G Ninja && cmake --build build && build/src/shell/pre2`.

macOS: `brew install sdl3 ninja`, then as on Linux.

Without SDL3, build the engine and the tests only with `-DPRE2_BUILD_APP=OFF`.

`cmake --install build --prefix <dir>` produces a runnable folder (program, `SDL3.dll` on
Windows, README, notices, an empty `gamedata/`). `tools/package_release.sh` (Windows ZIP) and
`tools/package_linux.sh` (tar.gz) make the release packages into `dist/`; both stage only a fixed
list of files and stop on anything else. Android: [`android/README.md`](android/README.md).

## Tests

```
cmake -S . -B build -G Ninja -DPRE2_GAME_DATA=<folder with the game files> ...
cmake --build build
ctest --test-dir build --output-on-failure
```

Tests that need the original files are skipped (or not registered) when `PRE2_GAME_DATA` is
empty, as on CI, so a plain checkout builds and tests without them. `pre2 --selftest 3` plays
three seconds of the real game through the whole program and exits 0 on success.

## Documentation

* [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md): layers, build, the state, timing
* [`docs/DEVIATIONS.md`](docs/DEVIATIONS.md): every known difference from the original
* [`docs/PROVENANCE.md`](docs/PROVENANCE.md): where the logic and the data tables come from
* [`docs/VERIFICATION.md`](docs/VERIFICATION.md): how the engine is checked against the reference
* [`docs/BUILDING.md`](docs/BUILDING.md): build notes, options, dependencies
* [`THIRD_PARTY.md`](THIRD_PARTY.md): third-party software (SDL3, zlib licence)
