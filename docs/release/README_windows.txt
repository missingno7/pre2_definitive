Prehistorik 2 Definitive @PRE2_VERSION_TEXT@
=============================================

A native reimplementation of Prehistorik 2 (Titus, 1993) for today's PCs.
It plays the game as the DOS original did; the differences are listed in
docs/DEVIATIONS.md of the source repository.

It is an unofficial fan project. It contains no game data: you need your own
copy of Prehistorik 2.


Getting started
---------------
1. Put pre2_definitive.exe in your original game folder.
2. You can also put the original SQZ and TRK files in game_data beside it.
3. Start pre2_definitive.exe and choose your game folder if prompted.

Your copy is only read, never changed. If the game files are missing or
damaged the program says which ones and where it looked. A damaged music file
does not stop the game, but its music may sound wrong or be silent; the log
names it.


Controls
--------
  Arrow keys             move (Up jumps)
  Space or Enter         fire / confirm
  Keypad 5               look around
  P                      pause
  Esc                    leave the game
  F1                     give up this life
  F2                     end the game
  Alt+Enter or F11       window / fullscreen
Also read by the game, as in the original: Q A L ; (up, down, left, right),
keypad + and -, and the backslash key.

A gamepad works too: D-pad or left stick move, A jumps, X and the right
trigger strike, B and the left shoulder strike upwards, Y and the right
shoulder look around, Start opens the pause dialog, Back pauses. The stick
pushed up aims a strike but does not jump (Game: Jump with stick).


Settings
--------
F10 opens the settings while the game is paused; changes apply at once and
are saved. The pages:
  Picture    fullscreen, image filter, scaling, pixel shape, vsync, frame cap;
             Interpolation (smooth movement) and Smooth effects (fades, wipes
             and the iris between the original's steps, in full colour and
             detail), and Pack artwork.
  Sound      the volumes, Directional sound (effects come from where they
             happen on screen) and Audio: enhanced (default; the original's
             music and effects, note for note, mixed in stereo at your sound
             device's quality) or original (the DOS game's own 8-bit mix,
             exactly).
  Game       Mode: faithful (the original picture), enhanced, or widescreen
             (a wider picture that shows more of the level beside the
             original screen). Interpolation and Smooth effects need one of
             the last two.
             Modern camera: a camera that follows the hero closely and looks
             ahead, in place of the original's. It is the game's own camera,
             so the game plays a little differently with it; it is off by
             default.
             Simulation: classic (the original game, the default) or
             widescreen. Widescreen changes the game itself: with the
             widescreen picture, creatures wake and fight across the whole
             wide view. It takes effect at the next level start.
             Responsive controls: short taps and early presses count (on by
             default); off reads the keys as the original does.
             Allow intro skip: fire ends the two title screens at start-up
             (off by default).
  Keys       what the hero can do, with a primary and a secondary key each.
             Choose a field, press the new key. Delete clears it.
  Gamepad    the same for the buttons of a gamepad.
  Touch      whether the touch controls are shown, and where they lie.
Every setting can also be given for one run on the command line, for example
  --mode widescreen --aspect 21:9 --audio original
(pre2_definitive.txt lists them all).


Options
-------
Start pre2_definitive.exe from a command prompt with:
  --data DIR           folder with the original game files
  --fullscreen         start fullscreen
  --linear             linear filtering (default: nearest)
  --scale MODE         fit (default), integer or stretch
  --filter MODE        nearest, linear, pixel-art or contour
  --pack DIR --pack-artwork on   use a pack of artwork
  --no-vsync           do not wait for the display
  --no-audio           no sound
  --help               list the options


Where things are kept
---------------------
A log (pre2.log, and pre2.old.log for the run before) is written to
  %APPDATA%\Prehistorik2Definitive\Prehistorik2
Include the log with a bug report.


Notices
-------
The pre2_definitive_licenses folder holds the licence of Prehistorik 2
Definitive (LICENSE.txt: what was written for it is under the MIT License; no
licence is granted on what reproduces the original game, whose rights stay
with their holders) and the notices of the libraries in this package
(THIRD_PARTY.md; Definitive Engine, MIT and SDL3, zlib licence).
