// Input: the keyboard handler's effects, the timer tick counters, the logical inputs and the
// input log (recon c/system.c KeyboardIsr, PollInputState, CalibrateJoystick, ReadJoystickTimes;
// c/interrupts.c loc_07AD / loc_17C0; input.md, timing.md). Owner W2-6.
#pragma once

#include "core/int.hpp"

namespace pre2 {

struct Sim;

struct KeyboardResult {
    bool quit = false;           // ESC make code with DosCallActive 0: the quit path (runtime)
};

// KeyboardIsr (cs:1823) for one byte `code` from the keyboard: LastScanCode = code; F3 (3Dh)
// toggles audio.sound_state bit 0 and appends OutputToggle (OutputStart when turned on);
// KeyDownTable[code & 7Fh] = FFh on make, 00h on break.
KeyboardResult keyboard_byte(Sim& g, u8 code);

// The INT 08h tick path (loc_07AD, and loc_17C0 every 4th tick): TimerTickCount +1,
// SlowTickDivider = (SlowTickDivider + 1) & 3; at 0 the 32-bit SlowTickCount(High) +1.
void timer_tick(Sim& g);

// CalibrateJoystick (cs:0CBC): three tries; with no joystick (the reference) JoystickShift = FFh
// and JoyShiftA / JoyShiftB end swapped twice (unchanged).
void calibrate_joystick(Sim& g);

// PollInputState (cs:0DC1): demo playback (DemoPlayback != 0): one log entry per call (the end
// word or any LastScanCode sets EndSignal = 1) into the six inputs; live (DemoPlayback != 1):
// joystick, keyboard groups, then recording into the log while InputLogCursor < 7FCh.
void poll_input_state(Sim& g);

}  // namespace pre2
