# Third-party software in Prehistorik 2 Definitive

The desktop release carries these notices in `pre2_definitive_licenses/`. Android packages the notices in `assets/licenses/`.

| component | files in a release | licence |
|---|---|---|
| [Definitive Engine](https://github.com/missingno7/definitive_engine) | statically linked, including code adapted from Prehistorik 2 Definitive at e1fdcad | MIT, copyright (c) 2026 missingno7. The full terms in part 2 of LICENSE also apply to this library. |
| SDL 3.4.16 (Simple DirectMedia Layer) | `SDL3.dll` (Windows), `libSDL3.so.0` (Linux), `libSDL3.so` and SDL's Java classes (Android build), `libSDL3.0.dylib` (macOS); part of the program for the Nintendo Switch (devkitPro's branch of SDL 3.4) and the PlayStation Vita | zlib licence (`pre2_definitive_licenses/SDL3.txt`) |

The settings overlay, the pause dialog and the touch controls draw their text with the first
128 glyphs of the VGA BIOS 8x8 font (Definitive Engine, `src/font8.cpp`). The bytes were extracted
mechanically, unmodified, from the `vgafont8` table of SeaBIOS `vgasrc/vgafonts.c` at commit
`f93d9a49f7f1e6a90d1831fc415424d38681ea4e`; SeaBIOS states that the individual fonts it takes
from the `fntcol16.zip` package are public domain. No glyph comes from the game's files.

The Windows release is built with MinGW-w64 GCC and links the GCC runtime (`libstdc++`, `libgcc`)
statically into `pre2_definitive.exe`; those libraries are covered by the GCC Runtime Library Exception.
The homebrew packages for the Nintendo Switch and the PlayStation Vita have the C library and the
system libraries of their kits inside (devkitPro: newlib, libnx, Mesa; VitaSDK: newlib, vita-headers);
their licences are in the `licenses/` folder beside them.
Optional font builds also use SDL3_ttf (zlib), FreeType and Barlow Condensed SemiBold (OFL).
These are outside the default release. Distributors of custom builds must include the
licences for their SDL3_ttf build and its dependencies alongside the font's OFL.txt.

The game file formats (including the original's compression),
the music player, the mixer and the renderer are written in this project. The PNG writer used by
`--selftest-shot` is a small encoder in `src/shell/png.cpp` and uses no library.

## Prehistorik 2 itself

Prehistorik 2 is copyright Titus Interactive or its successors in title. Prehistorik 2
Definitive is an unofficial fan project and contains none of the game's data files: it plays
the copy of Prehistorik 2 you point it at, which stays as it is. `LICENSE` (in a release:
`pre2_definitive_licenses/LICENSE.txt`) says under which terms each part of the project stands,
and `docs/PROVENANCE.md` of the source repository says which part of the program was derived
from which analysis of the original program.
