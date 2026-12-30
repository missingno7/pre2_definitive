<h1 align="center">Prehistorik 2 Definitive</h1>

<p align="center"><b>The same game, tick for tick. Now native, smooth and in widescreen.</b></p>

<p align="center">
A native reimplementation of <b>Prehistorik 2</b> (Titus, 1993) that plays the original game exactly as it played,<br>
in its own 320x200 picture or in a smooth widescreen one, with stereo sound,<br>
gamepad and touch controls, and a modern camera if you want one.
</p>

<p align="center">
  <a href="https://github.com/missingno7/pre2_definitive/releases/latest"><img src="https://img.shields.io/github/v/release/missingno7/pre2_definitive?label=download&color=ffc21a&style=for-the-badge" alt="Latest release"></a>
  <a href="#how-accurate-is-it"><img src="https://img.shields.io/badge/same%20game-tick%20for%20tick-2ea44f?style=for-the-badge" alt="The same game, tick for tick"></a>
  <a href="#pick-your-platform"><img src="https://img.shields.io/badge/runs%20on-Windows%20%7C%20Linux%20%7C%20Android%20%7C%20ARM-3fa7ff?style=for-the-badge" alt="Runs on Windows, Linux, Android and ARM"></a>
  <a href="https://ko-fi.com/missingno7"><img src="https://img.shields.io/badge/ko--fi-support%20me-ff5e5b?style=for-the-badge&logo=kofi&logoColor=white" alt="Support me on Ko-fi"></a>
</p>

<p align="center">
  <img src="docs/media/gameplay.gif" width="100%" alt="The first level in the widescreen picture: the caveman runs over rocks and grass, clubs a bear and collects what it drops, with mountains scrolling behind">
</p>

<p align="center"><sub>The game's own recorded demo on the first level, in the widescreen picture with smooth movement.</sub></p>

**[Download the latest version](https://github.com/missingno7/pre2_definitive/releases/latest)**
and add your own copy of Prehistorik 2. This is an unofficial fan project: it
contains none of the game's data files and only reads yours.

## Why play this version

- **The same game.** Compared tick by tick and picture by picture with a
  reconstruction that rebuilds the original program byte for byte
  ([how](#how-accurate-is-it)).
- **Any screen.** The original 320x200 picture to the pixel, or a smooth
  widescreen one that shows more of the level.
- **Answers at once.** The hero reacts in the very next picture after a key,
  and a jump asked for a moment too early still happens.
- **Any controls.** Keyboard, gamepad or touch, each for the whole game. Every
  action can go on the key or button you like, and the touch buttons can be
  arranged on the screen.
- **Better sound.** The original music and effects in clean stereo, or the DOS
  game's own mix.
- **Your choice.** Everything that is new can be switched off.

## Pick your platform

Every file is on the
[releases page](https://github.com/missingno7/pre2_definitive/releases/latest);
its name begins with `Prehistorik2Definitive` and the version.

| Platform | File | State |
|---|---|---|
| **Windows** 10 or newer, 64-bit | `windows-x64.zip` | Developed and played on Windows 11 |
| **Linux** x86-64 | `linux-x86_64.tar.gz` or `x86_64.AppImage` | Started by the automated checks |
| **Android** 5 or newer, 64-bit | `android.apk` | Played by touch on a phone |
| **Android** 5 or newer, 32-bit ARM | `android-armv7.apk` | Tested on a tablet of 2016: a steady 60 pictures a second |
| **Steam Deck** | `x86_64.AppImage` | Experimental: not tried on one yet |
| **Raspberry Pi** 4 and 5, other ARM64 Linux | `aarch64.AppImage` or `linux-aarch64.tar.gz` | Tested on a Pi 5 without a desktop: 60 pictures a second |
| **Handhelds** with PortMaster | `portmaster.zip` | Experimental: not tried on one yet |
| **macOS** 11 or newer, Apple Silicon | `macos-arm64.tar.gz` | Experimental: nobody has played it yet |
| **Nintendo Switch** with homebrew | `switch.zip` | Experimental: runs well in an emulator, never tried on a console |
| **PlayStation Vita** with homebrew | `vita.zip` | Experimental: runs well in an emulator, never tried on a console |

> All of these come with version 0.1.2. Version 0.1.1 is there for Windows,
> Linux x86-64 and 64-bit Android only.

**To start** on a computer: unpack it anywhere, copy the files of your
Prehistorik 2 (`*.SQZ` and `*.TRK`,
[51 in all](docs/release/PUT_GAME_FILES_HERE.txt)) into the `gamedata` folder
beside the program, and run it. Or put the program into the folder of your
game; it replaces nothing there. **On Android** install the APK and choose a
ZIP file or a folder with your game. If files are missing or damaged, the
program says which ones.

**Have one of the experimental devices?** Please try it and
[tell us](https://github.com/missingno7/pre2_definitive/issues), also when it
works. That is what this project needs most.

<details>
<summary><b>More about each platform</b></summary>

<br>

- **Windows:** Windows 10 has not been tested yet. The program is not signed,
  so Windows SmartScreen may ask once.
- **Linux:** the `tar.gz` needs glibc 2.39 (Ubuntu 24.04, Fedora 40, Debian 13),
  the AppImage only 2.31, both a graphics driver with OpenGL or OpenGL ES. SDL 3
  is inside. The game files go into `gamedata` beside the AppImage.
- **Steam Deck:** add the AppImage as a non-Steam game, best with the launch
  option `--handheld`.
- **Android:** the APK is installed by hand; your device asks you to allow that.
  The app copies your game files in, and uninstalling it deletes that copy, so
  keep your own. [android/README.md](android/README.md) has more.
- **Raspberry Pi:** it runs with a desktop or straight from the text console. There
  it takes the largest size your screen shows at 50 Hz or more. Sound, a gamepad
  and a desktop have not been tried on it yet.
- **PortMaster:** unpack the ZIP into the `ports` folder of the handheld and copy
  the game files into `ports/prehistorik2/gamedata`.
- **macOS:** the program is not signed by Apple. After unpacking it, allow it with
  `xattr -dr com.apple.quarantine` and the folder's name.
- **Nintendo Switch:** unpack the ZIP onto the SD card, copy the game files into
  `switch/pre2_definitive/gamedata` and start it from the homebrew menu.
- **PlayStation Vita:** install the `vpk` from the ZIP and copy the game files
  into `ux0:data/pre2_definitive/gamedata`.

`SHA256SUMS.txt` holds the checksums of all files.
[docs/PLATFORMS.md](docs/PLATFORMS.md) says what was tried where. The game can
also be [built from source](#build-from-source).

</details>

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
  <img src="docs/media/settings.png" width="78%" alt="The settings over a paused game, on the Display page: mode, wide aspect, interpolation, modern camera, smooth transitions and fades, run-ahead, HUD layout, wide backdrop and pixel shape; more pages for the window, the game, audio, keys and the gamepad">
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

## Controls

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
the game's code screen for you, so nothing about the game is bypassed. BACK on
that screen, B on a gamepad, Space or Enter lead back to the menu.
Keyboard and gamepad players find the same level select in the pause dialog
on the menu, and Y on a gamepad opens it there.

Settings, progress and a log are kept in
`%APPDATA%\Prehistorik2Definitive\Prehistorik2` on Windows and in
`~/.local/share/Prehistorik2Definitive/Prehistorik2` on Linux; the consoles keep
them beside the `gamedata` folder.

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
| `scaling` | `fit` preserves proportions, `integer` uses whole steps when possible, `stretch` fills the window | `fit` |
| `filter` | `nearest`, `linear`, `pixel-art`, `contour` | `nearest` |
| `hd_tiles` | use optional indexed tile sheets for levels that have one | off |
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

The game reads existing `integer_scaling` preferences and still accepts
`--integer`, `--integer-scaling on|off` and `--linear`. The settings file uses
`scaling` the next time you save. Settings and unlocked levels stay in their usual folder.

### Optional HD tiles

Place `tiles-00.bmp` through `tiles-15.bmp` in your selected game data folder,
using the level's zero-based decimal number. Each sheet is an 8-bit indexed BMP,
512, 768 or 1024 pixels square. Lay out 256 tiles in a 16 by 16 grid, left to right
in tile ID order with no gaps. Use indices 0 through 15. The live game palette
supplies the colours, including during fades.

Enable **HD tiles** or use `--hd-tiles on`. Missing sheets leave the original level
art in place. The game decodes a sheet only when it displays that level with HD
enabled. It retains one file at a time. Restart after correcting a malformed sheet.
Sprites, the background and the HUD keep their original art.
No replacement graphics are included.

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
tests need no SDL. CMake downloads a pinned revision of the
[Definitive Engine source](https://github.com/missingno7/definitive_engine)
on first configure. [Build instructions](docs/BUILDING.md) include an offline option.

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
Pushing a tag `v<version>` builds the packages of every platform but Android in
CI and opens a draft release with them
([release.yml](.github/workflows/release.yml),
[platforms.yml](.github/workflows/platforms.yml)).

On macOS the program is built and started by the automated checks; nobody has
played it there yet.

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
| [docs/CONTROLS.md](docs/CONTROLS.md) | run-ahead, the responsive controls, keys, buttons and touch |
| [docs/PLATFORMS.md](docs/PLATFORMS.md) | the platforms, where the game files go, what was tried |
| [docs/WIDESCREEN.md](docs/WIDESCREEN.md), [docs/WIDESCREEN_SIMULATION.md](docs/WIDESCREEN_SIMULATION.md) | the widescreen picture; the optional widescreen simulation |
| [src/audio/README.md](src/audio/README.md) | the two audio engines |
| [docs/BUILDING.md](docs/BUILDING.md) | build notes, options, dependencies |
| [docs/release](docs/release) | the release's README and notes |
| [docs/PROVENANCE.md](docs/PROVENANCE.md), [THIRD_PARTY.md](THIRD_PARTY.md) | where the code comes from; third-party software |

</details>

## Support

The project is free and made in spare time. If you enjoy it, you can
[buy me a coffee on Ko-fi](https://ko-fi.com/missingno7). A star, a bug report
or a test on a device from the table above helps just as much.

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
