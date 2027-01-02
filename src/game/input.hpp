// Input: the keyboard's effects, the timer tick counters, the six game inputs and the input log
// of the demo (recon c/system.c KeyboardIsr, PollInputState, CalibrateJoystick,
// ReadJoystickTimes; c/interrupts.c, the timer interrupt; input.md, timing.md).
#pragma once

#include "core/int.hpp"

namespace pre2 {

struct Sim;

struct KeyboardResult {
    bool quit = false;           // Esc pressed: the quit path (runtime)
};

// One key byte from the keyboard (Original: KeyboardIsr): `code` is the key's scan code, bit 7
// set on release. Records it as the last key, toggles the sound on F3 (OutputToggle, and
// OutputStart when turned on), and marks the key held or released in the key table.
KeyboardResult keyboard_byte(Sim& g, u8 code);

// One timer interrupt (72.8 Hz): the tick count +1; every 4th tick the 32-bit slow tick count
// (18.2 Hz) +1.
void timer_tick(Sim& g);

// Original: PollInputState. Sets the six game inputs (left, right, up, down, fire, look). Demo
// playback: from the next log entry (the end word or any key ends the demo). Live: from the
// keyboard (the reference machine has no joystick), recorded into the log while it has room.
// Hero polls apply responsive controls before recording. WithoutRecording polls skip recording.
enum class InputPoll : u8 { Screen, Hero, WithoutRecording };
void poll_input_state(Sim& g, InputPoll poll = InputPoll::Screen);

// The life keys, which the original reads in UpdatePlayer right after hiding the player's overlay:
// F1 (while no respawn is running) gives up this life, F2 abandons the game. Returns true when one
// of them ended the player update for this frame (the credits gate, the pause and the rest of
// the update are skipped).
bool life_keys_end_frame(Sim& g);

}  // namespace pre2
