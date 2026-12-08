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
4. the executable's own folder, when the game files lie in it (the program dropped into the
   folder of the original game: the program is `pre2_definitive.exe`, so it sits beside the
   original `PRE2.EXE` without replacing it)
5. `gamedata/` in the user data folder (below)
6. Android only: `gamedata/` in the app's external storage folder (`android/README.md`)

`--data` and `PRE2_GAME_DATA` are taken as given; for the others the first existing `gamedata`
folder wins (for 4: the folder must hold `SPRITES.SQZ`). If the files are missing or damaged the program says which and where it looked
(exit code 3).

The user data folder is SDL's preference folder: `%APPDATA%\Prehistorik2Definitive\Prehistorik2`
on Windows, `~/.local/share/Prehistorik2Definitive/Prehistorik2` on Linux,
`~/Library/Application Support/Prehistorik2Definitive/Prehistorik2` on macOS. The log
(`pre2.log`, and `pre2.old.log` for the run before) is written there.

## Run

```
pre2_definitive [options]
  --data DIR           the folder with the original game files
  --fullscreen         start fullscreen (Alt+Enter or F11 toggles)
  --f11-fire           F11 is the game's alternate fire key, not the fullscreen toggle
  --integer            integer scaling (= --integer-scaling on)
  --linear             linear filtering (= --filter linear)
  --no-vsync           do not wait for the display (= --vsync off)
  --no-audio           no sound
  --touch              on-screen touch controls; the mouse acts as one finger
  --settings FILE      read and save the settings there
  --no-settings-file   use the defaults; read and save no settings file
  --frames N           exit after N presented frames
  --year N             the calendar year the game sees (default: today's; see below)
  --<setting> VALUE    any setting below, for this run only
  --level N            testing: start a game at level N (0..15), skipping the start-up
  --expert             testing: with --level, in expert mode
  --camera-debug       testing: draw the modern camera's zone, bands and window and a box
                       for every sprite over the game (docs/CAMERA.md)
  --selftest SECONDS   run the real game for SECONDS of logical time with a scripted input
                       schedule (touch input with --touch), print statistics, exit 0 on success
  --selftest-shot FILE with --selftest: write the last presented picture (PNG)
  --selftest-window-shot FILE  with --selftest: the whole window, picture and UI layer
  --selftest-menu overlay|pause  with --selftest: open it at the end, keep it 30 frames and
                       check that the game stays paused
  --platform-selftest  headless check of the platform layer; exit code 0 on success
  --version            print the version
  --help, -h           print this list
```

(`pre2_definitive --help` prints the authoritative list; `src/shell/options.cpp`.)

Settings live in `settings.json` in the user data folder and are changed in the game with F10
(below). Precedence is defaults < file < command line; command-line values apply to that run
only and are never saved, and the settings overlay saves only the field it changed. Keys the
program does not know are kept. On the command line a key is written with `-` for `_`
(`--window-scale 4`); booleans take `on`/`off`, `true`/`false` or `1`/`0` and alone mean on.

| Key | Values | Default |
|---|---|---|
| `mode` | `faithful` (the original picture), `enhanced` (320 wide with the enhancements below), `widescreen` (enhanced and wider) | `faithful` (Android: `widescreen`) |
| `aspect` | widescreen shape: `16:9`, `16:10`, `21:9`, `window` | `16:9` (Android: `window`) |
| `interpolate`, `smooth_transitions`, `smooth_fades` | Boolean: smooth movement between the game's frames; the iris, wipes and map scroll drawn continuously; palette fades blended between the original's steps | off (Android: on) |
| `modern_camera` | Boolean: a dead-zone camera with look-ahead in place of the original's park-and-pan camera. It is the game's own camera, so enemies wake, weapons end and spawners work at the edge of the picture; play differs from the original (implies `interpolate`; demos keep the original camera: [docs/CAMERA.md](docs/CAMERA.md)) | off |
| `hud` | `anchored`, `left`, `centre`, `right`, `none` | `anchored` |
| `backdrop` | beyond the backdrop picture in widescreen: `black`, `mirror`, `stretch` | `black` |
| `fullscreen` | Boolean | off (Android: on) |
| `window_scale` | 1..6: window height 200 (240 with `crt`) times this | `3` |
| `vsync` | Boolean | on |
| `frame_cap` | presents per second, 0 = no cap | `0` |
| `integer_scaling` | Boolean | off |
| `filter` | `nearest`, `linear` | `nearest` |
| `pixel_aspect` | `crt`: 320x200 shown 4:3 as on the original's display; `square`: 16:10 | `crt` |
| `volume` | 0..100 | `100` |
| `mute` | Boolean | off |
| `audio` | `original` (the game's own 8-bit mono mix), `enhanced` (the same music and effects mixed in stereo at the device's quality) | `enhanced` |
| `music_volume`, `effects_volume` | 0..100, with `enhanced` audio | `100` |
| `spatial_effects` | Boolean, with `enhanced` audio: effects are placed left or right by where they happen on screen | on |
| `simulation` | `classic` (the original game), `widescreen` (the game itself plays on the wide view; changes gameplay, see below) | `classic` |
| `skip_intro` | Boolean: a fire key (or a tap) during the TITUS picture or the PREHISTORIK 2 title goes straight on to the menu; the original shows both for their fixed time. Read when the program starts | off (on for touch) |
| `pad_south`, `pad_east`, `pad_west`, `pad_north`, `pad_back`, `pad_start`, `pad_left_stick`, `pad_right_stick`, `pad_left_shoulder`, `pad_right_shoulder`, `pad_left_trigger`, `pad_right_trigger` | `none`, `jump`, `down`, `left`, `right`, `fire`, `enter`, `look`, `pause`, `escape`, `restart` (F1), `give_up` (F2), `sound` (F3) | see Keys |

In widescreen mode the picture is `ceil(200 * aspect / pixel shape / 2) * 2` columns (320..2048,
pixel shape 1 for `square`, 5/6 for `crt`): with `square` pixels 16:9 is 356 wide, 16:10 is 320
and 21:9 is 468; with `crt` pixels the displayed shape is the same and the picture is wider
(16:9: 428). Only the presentation widens: the game still plays on its original 320-column
screen, and the picture beside it shows what the level holds there (the map, and the pickups,
platforms and waiting creatures as they stand, [`docs/WIDESCREEN.md`](docs/WIDESCREEN.md)).
Rooms the original shows as one fixed screen stay 320 wide, centred. The world map and the
mode and code screens fill the wide picture too.

The smooth settings and the audio settings change only what you see and hear, and can be
changed during play. With `smooth_fades` each colour of a fade moves evenly between the
original's own steps and ends when the original's fade ends; palette changes the original does
at once stay instant.

`audio = enhanced` plays the original's music player note for note (same notes, tempo and song
changes at the same moments) through a modern mixer: stereo, no 8-bit noise, sound effects
that overlap and sit where they happen on screen. `audio = original` is the DOS game's mix,
exactly. Either way the game itself is not affected.

The game reads the calendar year, as the original does: from 1996 on it opens with its "ENJOY
OLDIES" page ("MY GAME IS STILL WORKING IN" and the year), which waits for a fire key.
`--year 1995` (any year before 1996) starts without it. On the original, waiting on that page
also damages the recorded attract demo; here the demo stays as shipped
([`docs/DEVIATIONS.md`](docs/DEVIATIONS.md)).

`simulation = widescreen` is the one setting that changes the game: with `mode = widescreen`
the game's own view is as wide as the picture (up to 640 columns), so creatures wake, move and
fight across all of it. It takes effect at the next level start; demos, menus, the level exit
and game over stay classic, and so do the rooms and the two levels that are one screen wide.
Passwords and progress are the same in both. `classic` is the default and is the original
game. Details and what is not established: [`docs/WIDESCREEN_SIMULATION.md`](docs/WIDESCREEN_SIMULATION.md).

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
| Settings overlay | F10 (the game is paused while it is open) |

The settings overlay has the tabs Display (picture shape and the smooth settings), Window,
Gameplay (the simulation), Audio and Controls. Up/Down select a row, Left/Right (or Enter) change it, Tab and
Shift+Tab (or Page Up/Down) change the tab, Esc or F10 close it; the mouse clicks rows and tabs.

Gamepads (plugged in at any time): D-pad and left stick move; by default A (south) jumps; B, X
and the right trigger fire; Y and the right shoulder look around; the left shoulder is Enter;
Start pauses the game; Back leaves. Every button but Guide can be rebound in the overlay's
Controls tab (the `pad_*` settings). Guide opens the pause dialog (Resume, Settings, Quit; on the main menu also Continue from a level); in
the dialog and the overlay the pad navigates: D-pad or stick, A changes, B closes, the
shoulders change the tab.

Touch controls (on Android, and with `--touch` on a desktop, where the mouse is one finger): in
a game, a stick appears where the thumb touches the left half and moves left, right and down
(up only while BASH is held, so walking up a slope never jumps); JUMP (low, at the edge) and
BASH (fire; above and inwards of it) are the round buttons on the right. On the other screens a tap is fire and, on the mode screen, a
vertical swipe is up or down. The main menu shows a PASSWORD button (the menu's key 2) and the
code screen a keypad of the sixteen characters a code is made of. Beside it, CONTINUE opens a level select: two columns,
BEGINNER and EXPERT, of the levels, where a level is unlocked once you have reached it in that
mode. Beginner has eight levels and Expert ten: as in the original, a Beginner game ends at the
castle picture after its eighth level, and only an Expert game goes on to levels 9 and 10.
Picking a level enters that level's own code on the code screen for you, as ordinary key
presses, and the game takes you there as if you had typed it. Expert's tenth level has no code
of its own in the original; it is started with the original's hidden code sequence (three
rejected codes, then the level's number), which takes about eight seconds longer. The furthest
level reached per mode is kept in
`progress.json` beside the settings file (in memory only with `--no-settings-file`; a direct
start with `--level` records nothing). On the menu the pause dialog offers the same level select
as "Continue from a level", so keyboard and gamepad players have it too. The corner button and
Android Back open the pause dialog.

## Build

Needs CMake 3.20 or newer, a C++20 compiler (GCC 12, Clang, MSVC 2022) and, for the program,
SDL3 (3.4.16 is the version used). The engine and the tests need no SDL.
[`docs/BUILDING.md`](docs/BUILDING.md) has the details, options and dependencies.

Windows (MinGW-w64, from a shell with GCC, CMake and Ninja on the path):

```
cmake -S . -B build -G Ninja -DSDL3_DIR=<SDL3 folder>/lib/cmake/SDL3
cmake --build build
build/src/shell/pre2_definitive.exe --data <folder with the game files>
```

Windows (MSVC): `cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DSDL3_DIR=<...>` then
`cmake --build build --config Release`; the program is `build\src\shell\Release\pre2_definitive.exe`.

Linux: install SDL3 development files (or build SDL3 and set `CMAKE_PREFIX_PATH`), then
`cmake -S . -B build -G Ninja && cmake --build build && build/src/shell/pre2_definitive`.

macOS: `brew install sdl3 ninja`, then as on Linux.

Without SDL3, build the engine and the tests only with `-DPRE2_BUILD_APP=OFF`.

`cmake --install build --prefix <dir>` produces a runnable folder (program, `SDL3.dll` on
Windows, `pre2_definitive.txt`, `pre2_definitive_licenses/`, an empty `gamedata/`). `tools/package_release.sh` (Windows ZIP) and
`tools/package_linux.sh` (tar.gz) make the release packages into `dist/`; both stage only a fixed
list of files and stop on anything else. Android: [`android/README.md`](android/README.md).

## Tests

```
cmake -S . -B build -G Ninja -DPRE2_GAME_DATA=<folder with the game files> ...
cmake --build build
ctest --test-dir build --output-on-failure
```

Tests that need the original files are skipped (or not registered) when `PRE2_GAME_DATA` is
empty, as on CI, so a plain checkout builds and tests without them. `pre2_definitive --selftest 3` plays
three seconds of the real game through the whole program and exits 0 on success.

## Documentation

* [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md): layers, build, the state, timing
* [`docs/DEVIATIONS.md`](docs/DEVIATIONS.md): every known difference from the original
* [`docs/WIDESCREEN.md`](docs/WIDESCREEN.md): what the widescreen picture shows beside the original screen
* [`docs/WIDESCREEN_SIMULATION.md`](docs/WIDESCREEN_SIMULATION.md): the optional widescreen simulation
* [`src/audio/README.md`](src/audio/README.md): the two audio engines and how the original's music player differs from a standard one
* [`docs/PROVENANCE.md`](docs/PROVENANCE.md): where the logic and the data tables come from
* [`docs/VERIFICATION.md`](docs/VERIFICATION.md): how the engine is checked against the reference
* [`docs/BUILDING.md`](docs/BUILDING.md): build notes, options, dependencies
* [`THIRD_PARTY.md`](THIRD_PARTY.md): third-party software (SDL3, zlib licence)
