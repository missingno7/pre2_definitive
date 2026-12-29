# Platforms

"Runs" means that it was tried there; "builds" says nothing about running.

| Target | Package | State |
|---|---|---|
| Windows x86-64 | ZIP | the platform of development: all checks, played |
| Linux x86-64 | `tar.gz` (glibc 2.39), AppImage (glibc 2.31) | the `tar.gz` was started and checked; the AppImage is new |
| Android 5.0+, arm64, ARMv7, x86-64 | APK | checked in the emulator, played on a phone |
| Linux ARM64 (Raspberry Pi 4 and 5) | `tar.gz`, AppImage | new, not tried on a device |
| PortMaster handhelds (ARM64) | ZIP | new, not tried on a device |
| macOS 11+, Apple Silicon | `tar.gz` | new, not played by anybody; signed only ad hoc (`xattr -dr com.apple.quarantine FOLDER`) |
| Nintendo Switch homebrew | ZIP with `pre2_definitive.nro` | new, **never started on a console** |
| PlayStation Vita homebrew | ZIP with `pre2_definitive.vpk` | new, **never started on a console** |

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
- **Memory.** 32 MB at most in a game with the widescreen picture and the enhanced audio (counted
  on Linux); the Vita's program has 128 MB. A stack of 256 KB is enough.
- **Their file systems** do not rename onto a file that is there, so settings are written with one
  step more (`core/replace_file.hpp`).

What the consoles need of their own was tried on Linux: a build with `-D__SWITCH__` has the same
folders, defaults, page of text and way to save, and nothing of the console itself.

To try first on a console: does it start and find the files, is the picture smooth, does the sound
crackle, do Home and sleep lead back into the game.

## Handhelds and the Steam Deck

`--handheld` gives any Linux system the defaults of a console. The PortMaster script uses it. On a
Steam Deck add the AppImage as a non-Steam game; `--handheld` in its launch options is a good idea
there as well.
