# Responsive controls and run-ahead

Two independent settings against the delay between a key and the picture. Both are on by default;
with both off the picture and the controls are the original's.

| Setting | What it changes | The game |
|---|---|---|
| `run_ahead` | when the smooth picture shows a frame | untouched, bit for bit |
| `responsive_controls` | which inputs the hero gets from the keys | the same rules, other inputs |

The pause menu, settings, level selector and touch editor prepare their targets
when opened and when their layout changes. Drawing reads the prepared geometry.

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
- **An early attack is remembered** for six frames: tapped during a swing it follows the swing,
  upwards or low when Up or Down was pressed with it.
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

## Touch

`app/touch_controls.hpp` has the layout, `Host::update_offer` decides from the game's state what is
of use. The original has six inputs and every move is a combination of them:

| Move | Keys | Touch |
|---|---|---|
| run | Left, Right | stick |
| jump; climb with the glider | Up | JUMP; in flight also the stick |
| crouch, creep into a cave, charge the club (four times the power); dive with the glider | Down | stick |
| strike | Fire | BASH (not with the glider: Fire does nothing there) |
| strike upwards | Up + Fire | the upper BASH, or BASH with the stick up |
| strike low | Down + Fire | BASH with the stick down |
| look around | keypad 5 | LOOK, offered after 0.4 s of standing still where the view can move |
| give up the life, end the game | F1, F2 | in the pause dialog (for every device) |
| pause | P | the menu button in the left corner, which closes the dialog as well; PAUSE, hidden at first, is the key P itself |

A button that is of no use is not there, none ever moves by itself, and one under a finger stays until it is
let go. A finger counts on a button up to a third beyond its picture, the nearest one wins, and a
thumb that rolls from JUMP or either BASH onto another lets go of the first.

`app/touch_editor.hpp` arranges them over the frozen game. Every control has a `TouchSpot`: the corner
of the screen it is nearest to, its distance from there in thousandths of the screen's shorter side,
and a size. So an arrangement made on a phone keeps its distances to the thumbs on a tablet.
Mirroring for the left hand is applied after that; the spots stay as they are.

- What is dragged slides along the others and the edge of the screen. What grows, or is shown again,
  pushes the others aside; if there is no room, nothing changes and the panel says so.
- The menu button cannot be hidden, neither here nor in `settings.json`, so the settings can always
  be reached. Hidden controls are faint in the editor and may lie anywhere.
- Nothing counts before *Done*. Back, or a gamepad's button, is *Done* as well; *Cancel* is not.
- There are no buttons with a free choice of action: every action already has one.

## Keys and buttons

`app/controls.hpp` is the one place that knows what an action is: its name, the keys of the
original it holds down (a strike upwards is Up and Space together), and its first keys and
buttons. The settings hold a primary and a secondary binding for each.

- **A binding changes places.** Giving Jump the key that Strike had gives Strike the old key of
  Jump. The last button of the menu cannot be cleared or taken for an empty field, so a gamepad
  can always get back to the settings.
- **The original's keys stay underneath.** At first every key is what it was. A key that was an
  action's first one and is not any more does nothing in play; the original's others (F11, `Q`,
  `A`, `L`...) work until an action takes them. F10, Esc, F1, F2 and F3 are fixed.
- **Three places.** In play the bindings count. The game's own screens always understand the
  arrows, Space, Enter, 1 and 2, whatever they mean in play, and every gamepad button goes on
  there. While a level code is typed no key is translated; a gamepad moves over a keypad.
- **Out of the code screen.** The original's way is Space or Enter, and a wrong code does not leave it.
  BACK, Android's Back and B on a gamepad press Space; while a wrong code is shown (two seconds,
  no key is read) they hold it. A tap beside the keypad does nothing. The menu then goes on with the
  code screen's music, as in the original, which starts the title music only before the front end.
- **Devices.** The platform layer reports gamepad controls as they are, with the number of the
  gamepad; `Host::pad` gives them a meaning. For a second player that is where the gamepads would
  part. Opening a menu or losing focus clears held inputs and pending taps without sending
  keyboard bytes to the game.
- **The last device used** decides the hints in the menus and whether touch controls are drawn.

## Tests

| Test | Shows |
|---|---|
| `run_ahead_exact_*` | every level, classic and wide with the modern camera: each picture looked ahead to is the one published, at the same instant, and looking changes nothing |
| `run_ahead_pictures` | run-ahead shows the delayed presentation's pictures one delay earlier, from the title screens to play |
| `run_ahead_response` | the next picture reacts to a key at every phase of a frame |
| `app_models`, `app_pause` | the touch layout on five screen shapes, each button and the rolls between them; LOOK moves the view; giving up a life and ending the game |
| `app_models` | the editor: places for both hands and back, what is refused, the settings file; 3,000 random drags and presses on five screen shapes leave every control on the screen and none on another |
| `app_pause`, `app_continue` | Touch Controls Off on original screens and dialogs, independent fingers, hidden controls and rotation, and no held input or latches across pause, focus loss or backgrounding |
| `app_gamepad` | the program with a gamepad alone, from the title screens through a level code to play and new buttons; two gamepads; Nintendo's A and B; new keys; touch controls beside a gamepad |
| `app_models` | bindings, exchanges and names; 20,000 random changes never lose the menu button; settings of 0.1.1 |
| `runtime_controls` | taps, early presses, strikes upwards, opposite directions, the comparison with the original controls, the demo |
