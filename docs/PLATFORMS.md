# Platforms

The table below records the public release history. See the [integration matrix](VERIFICATION.md#definitive-engine-migration)
for the builds and devices checked since the engine change.

| Target | Package | State |
|---|---|---|
| Windows x86-64 | ZIP | the platform of development: all checks, played |
| Linux x86-64 | `tar.gz` (glibc 2.39), AppImage (glibc 2.31) | the `tar.gz` was started and checked; the AppImage is new |
| Android 5.0+, arm64, ARMv7, x86-64 | APK | checked in the emulator, played on a phone |
| Linux ARM64 (Raspberry Pi 4 and 5) | `tar.gz`, AppImage | ran on a Raspberry Pi 5 in text mode (below); not tried: a Pi 4, a desktop, sound, a gamepad |
| PortMaster handhelds (ARM64) | ZIP | new, not tried on a device |
| macOS 11+, Apple Silicon | `tar.gz` | new, not played by anybody; signed only ad hoc (`xattr -dr com.apple.quarantine FOLDER`) |
| Nintendo Switch homebrew | ZIP with `pre2_definitive.nro` | runs in an emulator (below), **never started on a console** |
| PlayStation Vita homebrew | ZIP with `pre2_definitive.vpk` | runs in an emulator (below), **never started on a console** |

`.github/workflows/platforms.yml` builds all but Windows, Android and the first `tar.gz` and keeps the
packages as artifacts of the run. `release.yml` calls it, so a release has them all. It has every source at a fixed commit and no game data; where the system
allows it, it shows that the program starts (`--platform-selftest`).

## Where the game files go

| Target | Folder |
|---|---|
| Switch | `sdmc:/switch/pre2_definitive/gamedata` |
| Vita | `ux0:data/pre2_definitive/gamedata` |
| PortMaster | `ports/prehistorik2/gamedata` |
| AppImage | `gamedata` beside it, or the AppImage among the game files |
| macOS | `gamedata` beside the program |

On the consoles the first start makes the folder, and a page of text names it as long as the files
are missing (`src/shell/notice.cpp`). Settings, progress and the log are in the folder above it.

## The consoles

They begin as the Android program does: the wide smooth picture, a short start, no window. The
buttons are the controls from the first moment on; the touch controls come with the first finger
and go with the next button. The menus name the buttons as the console does, and A confirms on the
Switch. [CONTROLS.md](CONTROLS.md) has the rest.

- **Switch.** devkitPro's own compiler and its public branch of SDL3 for homebrew. Start it from
  the homebrew menu.
- **Vita.** VitaSDK's compiler and SDL3 itself, whose renderer for the console has its shaders
  ready, so `libshacccg.suprx` is not needed. The touch pad on the back is off, the processor runs
  at 444 MHz.
- **Memory.** The earlier Linux measurement of 32 MB excluded optional HD art.
  The Vita reserves 128 MB. Sixteen 1024-square indexed sheets alone take 16 MiB,
  before output buffers and GPU textures. Leave custom packs off for baseline tests.
  Peak usage with a full pack on physical consoles has not been measured.
- **Their file systems** do not rename onto a file that is there, so settings are written with one
  step more (Definitive Engine, `src/settings_file.cpp`).

### What the emulators showed

Tried on 2026-12-29 in yuzu (mainline 636, without the console's firmware or keys) and Vita3K, by
the self-test playing the beginning of level 1:

| | Switch, docked | Switch, handheld | Vita |
|---|---|---|---|
| Picture | 1920x1080 | 1280x720 | 960x544 |
| Pictures a second | 59.6 | 59.4 | 59.8 |
| Sound: times the queue ran empty | 0 | 0 | 0 |
| Pixels not as they should be | 0 | 0 | 0 |

The Switch's program did not start before that: SDL makes a window there only when OpenGL is asked
for with it. Vita3K gives the drawn picture back only with `disable-surface-sync: false`.

An emulator says nothing about the speed of the console, its buttons, its touch screen, taking it
out of the dock, Home and sleep. These are the things to try first on a real one.

### The self-test on a console

`options.txt` in the program's own folder (`sdmc:/switch/pre2_definitive`, `ux0:data/pre2_definitive`)
is its command line. With

    --level 0 --selftest 9 --selftest-screen sdmc:/switch/pre2_definitive/screen.png

the program plays nine seconds by itself, ends, and leaves its measurements in `pre2.log` and the
picture as the graphics chip drew it. `--selftest-screen` compares that picture with the one it
should be; it works on every platform. Remove the file to play.

## Raspberry Pi and other systems without a desktop

Tried on 2026-12-29 on a Raspberry Pi 5 with Debian 12 (glibc 2.36) and SDL's `kmsdrm`, by the
scripted self-test, silent: 60 pictures a second at 2560x1440 with the smooth wide picture and
run-ahead, about a tenth of one core, 94 MB.

There are no windows there, so the program always takes the whole screen, whatever the settings say.
It has to choose the screen's mode itself (`def::sdl::configure_display` in `sdl_picture.hpp`): left alone, SDL
takes the one nearest to the size of a window, and the screen's own mode can be 4K at 30 Hz. It takes
the screen's own mode, or, if that is slower than 50 Hz, the largest of the same shape that is not.
"Could not restore CRTC" in the log at the end comes from SDL; the console is back as it was.

## Handhelds and the Steam Deck

`--handheld` gives any Linux system the defaults of a console. The PortMaster script uses it. On a
Steam Deck add the AppImage as a non-Steam game; `--handheld` in its launch options is a good idea
there as well.
