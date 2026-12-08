Prehistorik 2 Definitive @PRE2_VERSION_TEXT@
=============================================

A native reimplementation of Prehistorik 2 (Titus, 1993) for today's PCs.
It plays the game as the DOS original did; the differences are listed in
docs/DEVIATIONS.md of the source repository.

It is an unofficial fan project. It contains no game data: you need your own
copy of Prehistorik 2.


Getting started
---------------
1. Unpack this folder anywhere (it needs no installation).
2. Copy the original game files into the "gamedata" folder next to
   the program. gamedata/PUT_GAME_FILES_HERE.txt lists the file names.
3. Start ./pre2_definitive from this folder.

Or the other way round: copy the program (and libSDL3.so.0, if this folder
has one) into the folder where your Prehistorik 2 already is, without the
"gamedata" folder; the program then reads the game files beside it.

Your copy is only read, never changed. If the game files are missing or
damaged the program says which ones and where it looked.


Controls
--------
  Arrow keys             move (Up jumps)
  Space or Enter         fire / confirm
  Keypad 5               look around
  P                      pause
  Esc                    leave the game
  Alt+Enter or F11       window / fullscreen
Also read by the game, as in the original: Q A L ; (up, down, left, right),
keypad + and -, and the backslash key. F11 is the game's alternate fire key
with the option --f11-fire; then only Alt+Enter toggles fullscreen.

A gamepad works too: D-pad or left stick move, A jumps, B / X / right
trigger fire, Y / right shoulder look, left shoulder confirms, Start pauses,
Back leaves.


Options
-------
Start ./pre2_definitive from a terminal with:
  --data DIR           folder with the original game files
  --fullscreen         start fullscreen
  --f11-fire           F11 is a game key, not the fullscreen toggle
  --integer            integer scaling
  --linear             linear filtering (default: nearest)
  --no-vsync           do not wait for the display
  --no-audio           no sound
  --help               list the options
The environment variable PRE2_GAME_DATA also names the game folder.


Where things are kept
---------------------
A log (pre2.log, and pre2.old.log for the run before) is written to
  ~/.local/share/Prehistorik2Definitive/Prehistorik2
It is the first thing to send with a bug report. A "gamedata" folder there
is also searched for the game files, after the one next to the program.


On Linux
--------
The program is for x86-64 and needs a C library (glibc) as recent as the one
of the distribution it was built on, and a graphics driver with OpenGL or
OpenGL ES that SDL can use. SDL3 (libSDL3.so.0) is beside the program and
needs no installation.


Notices
-------
The pre2_definitive_licenses folder (THIRD_PARTY.md and the licence texts)
lists the libraries in this package (SDL3, zlib licence). The licence of Prehistorik 2 Definitive itself has not
been chosen yet.
