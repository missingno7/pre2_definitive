# Responsive controls and run-ahead

Two independent settings against the delay between a key and the picture. Both are off by default.

| Setting | What it changes | The game |
|---|---|---|
| `run_ahead` | when the smooth picture shows a frame | untouched, bit for bit |
| `responsive_controls` | which inputs the hero gets from the keys | the same rules, other inputs |

## Where the delay comes from

The game runs 24.3 frames a second and reads the keys once per frame. A key therefore waits up to
41 ms until the game sees it. The smooth settings (interpolation, transitions, fades) add one
whole frame: to move between two pictures the presenter must have both, so it shows the past.

## Run-ahead

`Game::look_ahead` copies the game (`GameState`, the step's output, the clocks) and runs the copy
by the same rules to its next picture. That is not an estimate: if no key comes in between, it is the
picture the game publishes, at that instant. The presenter takes it as the later end of the interval
(`Presenter::set_ahead`), so nothing needs to be delayed. After a key the copy is made again, and
the picture turns toward the new outcome at once.

- One look costs a copy of the state and one frame of the rules, about 14 microseconds on the
  development PC. It is made once per published picture and once per key.
- In play the picture keeps what the game has published (creatures' cels, tiles, HUD, what exists)
  and moves it toward the next frame, so hits and removals show at their own instant, with their
  sound. Only the hero's body and weapon already show the next cel (`render/motion.hpp approach`).
- A key pressed late in a frame bends the motion: the hero's place in the next frame changes by at
  most about 5 pixels in 99 of 100 cases of random play.
- It works in every part of the program: menus, wipes and fades run without the delay too.
- Without a smooth setting (or the modern camera, which implies interpolation) nothing is delayed and
  it does nothing.

On a display of 240 pictures a second the first picture after a key press shows the hero react,
against 23 ms on average and 42 ms at worst without it (`run_ahead_response`).

## Responsive controls

`game/controls.hpp` works the six inputs of a frame out from the keys pressed since the last one:

- **A tap counts,** however short. The original misses a key that goes down and up between two frames
  (a 20 ms tap about every second time).
- **An early jump is remembered.** Asked for up to four frames before the hero lands, or during the
  six frames the original makes him wait after a landing, it is made on the first frame the
  original allows, as high as the key was held for. He keeps running meanwhile; in the original the
  held key makes him slide to a stop.
- **An early attack is remembered** for six frames: tapped during a swing it follows the swing.
- **The newer direction counts** when two opposite ones are held. The original stops the hero, and
  ignores a jump while Down is still held. Left and Right pressed together by a hero who stands
  still are the look-around, as in the original.

The limit: these are inputs only. No rule, speed or waiting time changes, so the hero can do nothing
that a player of the original with perfectly timed keys could not. `runtime_controls` plays every
level with the responsive controls, plays the resulting inputs again with the original ones, and
compares the two games frame by frame.

Demos keep the original controls. The setting is a run input like a key
(`Game::request_responsive_controls`) and may change during play.

What stays the original's: the six frames between a landing and the next jump, the recovery after an
attack, the acceleration and the jump's arc.

## Tests

| Test | Shows |
|---|---|
| `run_ahead_exact_*` | every level, classic and wide with the modern camera: each picture looked ahead to is the one published, at the same instant, and looking changes nothing |
| `run_ahead_pictures` | run-ahead shows the delayed presentation's pictures one delay earlier, from the title screens to play |
| `run_ahead_response` | the next picture reacts to a key at every phase of a frame |
| `runtime_controls` | taps, early presses, opposite directions, the comparison with the original controls, the demo |
