<h1 align="center">Prehistorik 2 Definitive</h1>

<p align="center"><b>The same game, tick for tick. Now native, smooth and in widescreen.</b></p>

<p align="center">
A native reimplementation of <b>Prehistorik 2</b> (Titus, 1993) that plays the original game exactly as it played,<br>
in its own 320x200 picture or in a smooth widescreen one, with stereo sound,<br>
gamepad and touch controls, and a modern camera if you want one.
</p>

<p align="center">
  <a href="https://github.com/missingno7/pre2_definitive/actions/workflows/ci.yml"><img src="https://github.com/missingno7/pre2_definitive/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
  <img src="https://img.shields.io/badge/platform-Windows%20%7C%20Linux-3fd0ff" alt="Platforms: Windows and Linux">
  <a href="LICENSE"><img src="https://img.shields.io/badge/licence-MIT%20%2B%20original%20rights%20reserved-ff3fa4" alt="Licence: MIT, original rights reserved"></a>
</p>

<p align="center">
  <img src="docs/media/gameplay.gif" width="100%" alt="The first level in the widescreen picture: the caveman runs over rocks and grass, clubs a bear and collects what it drops, with mountains scrolling behind">
</p>

<p align="center"><sub>The game's own recorded demo on the first level, in the widescreen picture with smooth movement.</sub></p>

Prehistorik 2 Definitive is an unofficial fan project. It contains none of
the game's data files: you give it your own copy of Prehistorik 2, which it
only reads.

## Download

The current release is **0.1.1**, on the
[releases page](https://github.com/missingno7/pre2_definitive/releases/latest):

| | |
|---|---|
| **Windows** x64 | `Prehistorik2Definitive-0.1.1-windows-x64.zip` |
| **Linux** x86-64 | `Prehistorik2Definitive-0.1.1-linux-x86_64.tar.gz` |
| **Android** arm64, x86-64 | `Prehistorik2Definitive-0.1.1-android.apk` |

`SHA256SUMS.txt` beside them holds their checksums. The game can also be
[built from source](#build-from-source).

1. Unpack it anywhere. There is nothing to install.
2. Copy the files of your Prehistorik 2 into the `gamedata` folder beside the
   program: the `*.SQZ` and `*.TRK` files,
   [51 in all](docs/release/PUT_GAME_FILES_HERE.txt). Or do it the other way
   round and put the program into the folder of your game; it sits beside the
   original `PRE2.EXE` without replacing anything.
3. Start `pre2_definitive.exe` (Windows) or `./pre2_definitive` (Linux).

If files are missing or damaged, the program says which ones and where it
looked.

- **Windows:** 64-bit Windows 10 or later. It is developed and tested on
  Windows 11; Windows 10 has not been tested yet. The program is not signed,
  so Windows SmartScreen may ask once.
- **Linux:** x86-64 with glibc 2.39 or newer (Ubuntu 24.04, Fedora 40,
  Debian 13) and a graphics driver with OpenGL or OpenGL ES. SDL 3 comes in
  the package. This is the first Linux build: it is built and started by the
  automated checks, but has not yet been played on a Linux desktop. Expect
  rough edges and please report them.
- **Android:** Android 5.0 or later. The standard APK is for 64-bit devices.
  An experimental [ARMv7 build](android/README.md#32-bit-armv7-tablets)
  is available from source for older tablets. The APK is installed
  by hand; your device asks you to allow that. From 0.1.2 on the app asks
  for your game when it starts: choose a ZIP file or a folder with it on the
  device, and it copies the files in. (0.1.1 needs them copied into
  `Android/data/org.pre2.definitive/files/gamedata`, over USB.) Uninstalling
  the app deletes its copy, so keep your own. The build is new: it has been
  played on an emulator and an ARMv7 tablet, and started on an arm64 phone.
  [android/README.md](android/README.md) has more.

## Two pictures of the same game

<p align="center">
  <img src="docs/media/widescreen.png" width="100%" alt="A moment of the first level in the 16:9 picture: the caveman faces a bear on a rope bridge, with the cliff to the left and more of the level to the right than the original screen shows">
</p>

**The widescreen picture** shows more of the level to both sides: 16:9, 16:10,
21:9 or the shape of your window. Movement is smooth between the game's ticks,
at your display's refresh rate; the iris, the wipes and the scroll over the
world map are drawn continuously, and palette fades are blended between the
original's steps. Each of these can be switched on its own.

<p align="center">
  <img src="docs/media/original.png" width="78%" alt="The same moment in the original 320x200 picture">
</p>

**The original picture** is the game's own 320x200 image, pixel for pixel,
shown with square pixels or 4:3 as on the monitors of its time, scaled up
cleanly. It is the default on a desktop.

Whichever you choose, the game underneath is the same: the original's logic
at the original's 24.28 ticks a second, on its original 320-pixel-wide view.
What the wide picture shows beside that view is what the level holds there.
The picture never changes how the game plays, and you can switch at any time
from the settings (F10).

<p align="center">
  <img src="docs/media/settings.png" width="78%" alt="The settings over a paused game, on the Display tab: mode, wide aspect, interpolation, modern camera, smooth transitions, smooth palette fades, run-ahead, HUD layout, wide backdrop and pixel shape">
</p>

## If you want more than the original

Two settings change the game itself. Both are off by default, and both leave
the recorded demos, the passwords and your progress as they are.

- **Modern camera.** The original camera parks, and pans when the hero
  comes near the edge of the screen. The modern one follows him closely and
  shows more of what lies ahead in the direction he runs. It is the game's
  own camera, not an effect on the picture: enemies
  wake, weapons end and spawners work at the edge of what you see. It keeps
  every restriction the levels were built with: fixed rooms, boss arenas,
  the forced scroll, the limits of each level.
  [docs/CAMERA.md](docs/CAMERA.md)
- **Widescreen simulation.** With the widescreen picture the game normally
  still plays on its 320-pixel view, so creatures beside it wait as they
  stand. With this setting the game's own view is as wide as the picture
  (up to 640 pixels): creatures wake, move and fight across all of it.
  [docs/WIDESCREEN_SIMULATION.md](docs/WIDESCREEN_SIMULATION.md)

## Controls that answer at once

Two settings are about how the game answers your keys. Both are on by default
and can be switched off:

- **Run-ahead.** The smooth settings show every picture one game frame (41 ms)
  late. With run-ahead that delay is gone: the game works out its own next
  frame and the picture moves toward it, so the hero reacts in the very next
  picture after a key. The game itself is not changed in any way.
- **Responsive controls.** Quick taps always count, a jump or a blow asked for
  a moment too early still happens, and the newer of two opposite directions
  wins. The hero can do nothing a perfectly timed player of the original
  could not.

With both off the keys are read as the original read them.
[docs/CONTROLS.md](docs/CONTROLS.md) has the details.

## Sound

The music and the effects are the original's. **Enhanced** audio (the
default) plays the original's music player note for note, with the same tempo
and the same song changes at the same moments, through a modern mixer: stereo,
without the 8-bit noise, with effects that overlap and come from where they
happen on screen. **Original** audio is the DOS game's own 8-bit mono mix,
exactly. Either way the game itself is not affected.

## Controls and platforms

| | |
|---|---|
| Arrow keys | move; Up jumps |
| Space or Enter | fire, confirm |
| Keypad 5 | look around |
| P | pause |
| Esc | leave the game |
| F10 | settings (the game is paused meanwhile) |
| Alt+Enter or F11 | window or fullscreen |

The original's other keys work as they did (`Q` `A` `L` `;`, keypad `+` and
`-`) unless you give them to something else. On the main menu, 1 starts a game
and 2 takes a level code.

**Your own keys and buttons.** The settings have a page for the keyboard and one
for the gamepad. Each lists what the hero can do, with a primary and a
secondary key or button; choose a field and press the new one. If something
else had it, the two change places, so nothing is lost by accident.

<p align="center">
  <img src="docs/media/controls.png" width="78%" alt="The gamepad page of the settings: jump, strike, strike up, look around, pause and menu, each with a primary and a secondary button">
</p>

A **gamepad** can be plugged in at any time, and the whole program can be used
with it, level codes included. The D-pad or the left stick moves:

| Xbox | PlayStation | Nintendo | |
|---|---|---|---|
| A | Cross | B | jump; go on in the game's screens |
| X, RT | Square, R2 | Y, ZR | strike |
| B, LB | Circle, L1 | A, L | strike upwards |
| Y, RB | Triangle, R1 | X, R | look around |
| Start | Start | Plus | the pause dialog, with the settings |
| Back | Select | Minus | the original's pause |

The stick pushed up aims a strike and climbs with the hang glider, but does not
jump (*Stick up jumps* changes that; the D-pad always jumps, as the original's
Up key does). The menus show the names on your gamepad's buttons. If the
gamepad is unplugged in play, the game waits.

<p align="center">
  <img src="docs/media/touch.png" width="78%" alt="The touch controls over a game: BASH and JUMP under the right thumb, the strike upwards and LOOK above them, the menu button in the left corner">
</p>

**Touch controls** are there on Android, and on a desktop with `--touch`,
where the mouse is one finger: a stick where your left thumb lands (down
crouches), and on the right JUMP, BASH and a second BASH that strikes upwards;
the thumb can roll from one to another. LOOK, which shows what lies ahead,
appears when the hero stands still. With the hang glider the strikes go away
and the stick steers up and down. The button in the left corner opens the
pause dialog and closes it.

<p align="center">
  <img src="docs/media/touch_editor.png" width="78%" alt="The editor of the touch controls: JUMP is chosen, a panel in the middle has its size, Hide, how solid the buttons are, Left-handed, Fixed stick, LOOK always, Reset, Cancel and Done">
</p>

*Touch buttons* in the pause dialog (also *Settings, Touch*) lets you arrange
them over your game: drag a button to its place, tap it to change its size or
hide it. Hidden ones stay faintly visible there, also a PAUSE button that is
hidden at first. The panel has more: how solid the buttons are, everything
mirrored for the left hand, a stick that stays in one place, LOOK at all times,
and *Reset*. The panel itself can be dragged out of the way.

In a game the pause dialog can also give up the life or end the game, the
original's F1 and F2. The menu gains a level select for the levels you have
reached, in Beginner and in Expert; a pick types that level's own code into
the game's code screen for you, so nothing about the game is bypassed.
Keyboard and gamepad players find the same level select in the pause dialog
on the menu, and Y on a gamepad opens it there.

**Windows** is the platform the game is developed and tested on. The
**Linux** build is new and little tested. The **Android** build, with the touch
controls, is new and little tested as well
([android/README.md](android/README.md)). Builds
for **macOS**, the **Raspberry Pi**, the **Steam Deck** and other handhelds,
the **Nintendo Switch** and the **PlayStation Vita** (homebrew) are being
prepared and have not been played on any of these yet
([docs/PLATFORMS.md](docs/PLATFORMS.md)).

Settings, progress and a log are kept in
`%APPDATA%\Prehistorik2Definitive\Prehistorik2` on Windows and in
`~/.local/share/Prehistorik2Definitive/Prehistorik2` on Linux.

One oddity is the original's own: from 1996 on, the game opens with a page
that says it still works in the current year and waits for a fire key.
`--year 1995` starts without it.

<details>
<summary><b>Where the program looks for the game files</b></summary>

<br>

The program reads 51 files of the original game: 39 `*.SQZ` files and 12
`*.TRK` music files, listed in
[docs/release/PUT_GAME_FILES_HERE.txt](docs/release/PUT_GAME_FILES_HERE.txt).
Names are matched without regard to case. `PRE2.EXE` and `PRE2.SQZ` are not
needed and are never read. The files are only read.

It uses the first of these that applies:

1. `--data DIR`
2. the environment variable `PRE2_GAME_DATA`
3. `gamedata/` beside the program
4. the program's own folder, when the game files lie in it (it must hold
   `SPRITES.SQZ`)
5. `gamedata/` in the user data folder named above
   (on Android that is where the app copies the files you choose)
6. Android only: `gamedata/` in the app's external storage folder

`--data` and `PRE2_GAME_DATA` are taken as given. If files are missing or
damaged the program names all of them and where it looked, and ends with exit
code 3. A damaged music file does not stop it: as in the original, the music
plays as far as it can be read, or is silent.

Two releases have been compared and both work: the GOG one and the floppy one
as cracked by Hybrid. They differ in four level files only (`LEVEL4`, `LEVEL5`,
`LEVEL8`, `LEVELE`); with either, the program plays by the rules of the GOG
release's `PRE2.EXE`. The log names every file that is in neither release. It
may be from another one, or it may be damaged although its size is right.

</details>

<details>
<summary><b>All settings</b></summary>

<br>

Settings live in `settings.json` in the user data folder, which holds only what
you have changed, and are changed in the game with F10. Each can also be given for one run on the command line,
with `-` for `_` (`--window-scale 4`); such a value is never saved. Booleans
take `on`/`off`, `true`/`false` or `1`/`0`, and alone mean on.

| Key | Values | Default |
|---|---|---|
| `mode` | `faithful` (the original picture), `enhanced` (320 wide with the smooth settings), `widescreen` (enhanced and wider) | `faithful` (Android: `widescreen`) |
| `aspect` | widescreen shape: `16:9`, `16:10`, `21:9`, `window` | `16:9` (Android: `window`) |
| `interpolate`, `smooth_transitions`, `smooth_fades` | smooth movement between the game's frames; the iris, wipes and map scroll drawn continuously; palette fades blended between the original's steps | off (Android: on) |
| `modern_camera` | the modern camera (above); implies `interpolate`; demos keep the original camera | off |
| `run_ahead` | the smooth settings without their delay of one game frame (above) | on |
| `responsive_controls` | taps and early presses count (above); demos keep the original controls | on |
| `simulation` | `classic` (the original game), `widescreen` (above); takes effect at the next level start | `classic` |
| `hud` | `anchored`, `left`, `centre`, `right`, `none` | `anchored` |
| `backdrop` | beyond the backdrop picture in widescreen: `black`, `mirror`, `stretch` | `mirror` |
| `pixel_aspect` | `crt`: 320x200 shown 4:3 as on the original's display; `square`: 16:10 | `square` |
| `fullscreen` | Boolean | off (Android: on) |
| `window_scale` | 1..6: window height 200 (240 with `crt`) times this | `3` |
| `vsync` | Boolean | on |
| `frame_cap` | presents per second, 0 = no cap | `0` |
| `integer_scaling` | Boolean | off |
| `filter` | `nearest`, `linear` | `nearest` |
| `audio` | `enhanced`, `original` | `enhanced` |
| `volume`, `music_volume`, `effects_volume` | 0..100 (the last two with `enhanced` audio) | `100` |
| `mute` | Boolean | off |
| `spatial_effects` | with `enhanced` audio: effects are placed left or right by where they happen on screen | on |
| `skip_intro` | a fire key or a tap during the two title pictures goes straight on to the menu; the original shows both for their fixed time | off (on for touch) |
| `key_left`, `key_right`, `key_down`, `key_jump`, `key_strike`, `key_strike_up`, `key_look`, `key_pause`; each also with `_2` for the secondary key | a letter or digit (its place on a US keyboard), `space`, `enter`, `ctrl`, `alt`, `left_shift`, `up`, `keypad_5`, `f1` and so on, or `none` | as described above |
| `button_jump`, `button_strike`, `button_strike_up`, `button_look`, `button_pause`, `button_menu`; each also with `_2` | `south`, `east`, `west`, `north`, `back`, `start`, `left_stick`, `right_stick`, `left_shoulder`, `right_shoulder`, `left_trigger`, `right_trigger`, `none` | as described above |
| `stick_jumps` | the gamepad's stick jumps when pushed up | off |
| `touch_opacity` | 20..100: how solid the touch controls are | `60` |
| `touch_left_handed`, `touch_look_always`, `touch_fixed_stick` | the touch controls mirrored; LOOK at all times; the stick in one place | off |
| `touch_jump`, `touch_bash`, `touch_bash_up`, `touch_look`, `touch_pause`, `touch_menu`, `touch_stick` | the nearest corner (`top_left`, `bottom_right`...), the distance from it across and down in thousandths of the screen's shorter side, the size in percent (60..200), and `hidden` if it is: `bottom_right 200 250 100`. Easier with the editor | as in the picture above |

In widescreen the picture is 200 rows high and as wide as the shape asks: 356
columns for 16:9 with square pixels, 428 with `crt` pixels, up to 2048. Rooms
the original shows as one fixed screen stay 320 wide, centred.
[docs/WIDESCREEN.md](docs/WIDESCREEN.md) says what the picture shows beside
the original screen.

</details>

## How accurate is it?

The engine is compared, tick by tick and picture by picture, with a
reconstruction of the original program that rebuilds `PRE2.EXE` byte for
byte. The details matter, so here they are without rounding up:

<details>
<summary><b>What is verified, and what is not</b></summary>

<br>

- **The reference is a reconstruction, not a recording.**
  [pre2_recon](https://github.com/missingno7/pre2_recon) is assembly source
  that assembles to the original `PRE2.EXE` byte for byte, with a C
  translation shown equal to it in 5864 differential cases. This engine is
  compared with that translation, run under a model of the original machine.
- **35 scenarios compare equal**: every level, the start-up and the menus,
  level codes, the recorded demo (2842 ticks), boss fights, a checkpoint and
  a respawn, the level exit and tally, game over and the ending. Compared in
  each: the game's whole state at every tick, the picture of every frame, and
  the sequence of pictures shown, fades and screens included.
- **Random input**: with seeded random key presses, 15 of 16 levels stay
  equal for thousands of ticks. One differs: a particle above the top of the
  screen takes another path, because in the original its path depends on what
  was in memory before the level loaded.
- **Sound**: which song and which effect starts when is compared at every
  tick of every scenario. The mixed output of the original audio mode is
  byte-identical with the reference from start-up through the first level in
  two scenarios; in the others the reference's clock runs a few milliseconds
  apart, and they are not identical.
- **Not reproduced on purpose**: loading takes no game time, and nothing
  depends on the machine's speed. Where the original reads memory it does
  not own, the program either reproduces what the reference machine held
  there or, on paths no shipped level reaches, stops with a message.
  [docs/DEVIATIONS.md](docs/DEVIATIONS.md) lists every known difference;
  anything not listed there is a defect.
- **No original to compare with**: the widescreen picture, smooth movement,
  the enhanced audio, the modern camera and the widescreen simulation. What
  is checked is that with the default settings the picture is the original's.
  The picture is drawn from finished copies of the game's state, so the
  picture settings cannot reach the game.
- **Where it was checked**: the comparison needs the original files, so it
  runs on a developer's machine, on Windows. The automated checks have no
  game data; they build the project on Windows, Linux and macOS and run the
  tests that need none.

The full account is in [docs/VERIFICATION.md](docs/VERIFICATION.md).

</details>

## Build from source

You need CMake 3.20 or later, a C++20 compiler (GCC 12, Clang or MSVC 2022)
and, for the program, SDL 3 (3.4.16 is the version used). The engine and the
tests need no SDL. [docs/BUILDING.md](docs/BUILDING.md) has the details.

<details>
<summary><b>Windows</b></summary>

<br>

With MinGW-w64, from a shell with GCC, CMake and Ninja on the path:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DSDL3_DIR=<SDL3 folder>/lib/cmake/SDL3
cmake --build build
build/src/shell/pre2_definitive.exe --data <folder with the game files>
```

With MSVC: `cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DSDL3_DIR=<...>`,
then `cmake --build build --config Release`; the program is
`build\src\shell\Release\pre2_definitive.exe`.

| Option | Default | |
|---|---|---|
| `PRE2_BUILD_APP` | `ON` | the program; `OFF` builds the engine, tools and tests with no SDL 3 present |
| `PRE2_BUILD_TOOLS` | `ON` | the development tools |
| `PRE2_BUILD_TESTS` | `ON` | the tests |
| `PRE2_BUILD_VERIFICATION` | `OFF` | the reference side of the comparison; needs a checkout of pre2_recon |
| `PRE2_GAME_DATA` | empty | the folder with the game files, for the tests that need them |
| `PRE2_WERROR` | `OFF` | warnings are errors |

`tools/package_release.sh` makes the Windows release ZIP into `dist/`. It
stages a fixed list of files and stops on anything else, so a package can
never hold game data.

</details>

<details>
<summary><b>Linux and macOS</b></summary>

<br>

Install the SDL 3 development files (or build SDL 3 and set
`CMAKE_PREFIX_PATH`); on macOS `brew install sdl3 ninja`.

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
build/src/shell/pre2_definitive --data <folder with the game files>
```

`tools/package_linux.sh` makes the Linux release: it builds the pinned SDL
from its source archive, bundles it beside the program and packs a `tar.gz`.
Pushing a tag `v<version>` runs both packaging scripts in CI and opens a
draft release with the two packages
([release.yml](.github/workflows/release.yml)).

The program has not been tried on macOS.

</details>

<details>
<summary><b>Command line</b></summary>

<br>

```text
pre2_definitive                    the game
pre2_definitive --data DIR         the folder with the original game files
pre2_definitive --fullscreen       start fullscreen
pre2_definitive --<setting> VALUE  any setting, for this run only
pre2_definitive --touch            on-screen touch controls; the mouse is one finger
pre2_definitive --year N           the calendar year the game sees
pre2_definitive --f11-fire         F11 is the game's alternate fire key, not fullscreen
pre2_definitive --no-audio         no sound
pre2_definitive --settings FILE    read and save the settings there
pre2_definitive --no-settings-file use the defaults; read and save no settings
pre2_definitive --level N          testing: start at level N (0..15); --expert
pre2_definitive --selftest SECONDS testing: play the real game from a script and report
pre2_definitive --help | --version
```

`pre2_definitive --help` prints the whole list, with the testing options.

</details>

<details>
<summary><b>Tests and tools</b></summary>

<br>

```bash
cmake -S . -B build -G Ninja -DPRE2_GAME_DATA=<folder with the game files>
cmake --build build
ctest --test-dir build --output-on-failure
```

Tests that need the original files are skipped, or not registered, when
`PRE2_GAME_DATA` is empty, so a plain checkout builds and tests without them.
A skipped test has checked nothing.

```text
pre2_definitive --selftest 3             three seconds of the real game through the whole
                                         program; exit code 0 on success
python tools/headless/run_all.py         the comparison with the reconstruction: 35 scenarios
                                         (needs a checkout of pre2_recon; docs/VERIFICATION.md)
ctest --test-dir build -L behaviour      the recorded behaviour of the original: 528 short scenes,
                                         a few seconds, needs only the game files
tools/capture_media.sh <game-folder>     this page's pictures and clip, from the game's own
                                         demo and the scripted self-test
python tools/make_icon.py                the icon files, from tools/icon_grid.png
```

</details>

<details>
<summary><b>Source layout and documentation</b></summary>

<br>

```text
src/core      integers, keys, exact logical time
src/assets    the original's file formats and their decoders
src/game      the game's own logic and state: one typed state, one simulation
src/audio     the original's music player and mixer; the enhanced mixer
src/runtime   the game's course: start-up, menus, screens, levels, timing
src/render    the original picture, and the presenter: smooth movement and widescreen
src/app       settings, the overlay, the pause dialog, level select, touch controls
src/platform  the window, input, sound output and files, on SDL 3
src/shell     the program
tests/        the test suite
tools/        development tools, packaging, the comparison's native side
verification/ the reference side of the comparison (builds against pre2_recon)
android/      the Android application
```

Each directory of `src` depends only on those above it.

| | |
|---|---|
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | layers, the state, timing |
| [docs/DEVIATIONS.md](docs/DEVIATIONS.md) | every known difference from the original |
| [docs/VERIFICATION.md](docs/VERIFICATION.md) | how the engine is checked against the reference |
| [docs/BEHAVIOUR_COVERAGE.md](docs/BEHAVIOUR_COVERAGE.md) | which behaviours of the game were compared, and which were not |
| [docs/CAMERA.md](docs/CAMERA.md) | the modern camera |
| [docs/CONTROLS.md](docs/CONTROLS.md) | run-ahead and the responsive controls |
| [docs/WIDESCREEN.md](docs/WIDESCREEN.md), [docs/WIDESCREEN_SIMULATION.md](docs/WIDESCREEN_SIMULATION.md) | the widescreen picture; the optional widescreen simulation |
| [src/audio/README.md](src/audio/README.md) | the two audio engines |
| [docs/BUILDING.md](docs/BUILDING.md) | build notes, options, dependencies |
| [docs/release](docs/release) | the release's README and notes |
| [docs/PROVENANCE.md](docs/PROVENANCE.md), [THIRD_PARTY.md](THIRD_PARTY.md) | where the code comes from; third-party software |

</details>

## Credits and licensing

Prehistorik 2 was made by **Titus** and published in 1993. All credit for
the game is theirs, and the rights in it remain with their holders.
Prehistorik 2 Definitive is an unofficial fan project, not affiliated with or
endorsed by them, made to preserve the game, to study it and to keep it
enjoyable on today's computers.

- The parts of the project that reproduce the original game carry **no
  licence**: all rights in them remain with the holders of the rights in
  Prehistorik 2.
- Everything written for Prehistorik 2 Definitive (the widescreen picture and
  smooth movement, the modern camera, the enhanced mixer, the interface, the
  touch controls, the program and its tools) is under the **MIT License**.
- Third-party components keep their own licences: SDL 3 (zlib licence) and
  the others listed in [THIRD_PARTY.md](THIRD_PARTY.md).

The exact terms are in [LICENSE](LICENSE), and
[docs/PROVENANCE.md](docs/PROVENANCE.md) records which file is which. None of
the game's data files is in this repository or in a release. Two things of
the original are: the constant tables of its program, which are part of the
game's logic, and the program's icon, which is the hero's head as the game
draws it.

If you hold rights in Prehistorik 2 and have any concern about this project,
please [open an issue](https://github.com/missingno7/pre2_definitive/issues);
we will change or remove whatever is asked.
