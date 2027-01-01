// The responsive controls (project's own, optional; docs/CONTROLS.md).
//
// The original asks once per gameplay frame, 24 times a second, which keys are down at that
// moment. A tap between two of those moments is never seen, a jump asked for a moment too early is
// refused and forgotten, and two opposite directions held together stop the hero.
//
// With the responsive controls the same six inputs are worked out from what the player pressed
// since the last frame and from whether the hero can act on it yet. Only the inputs change, never
// a rule: whatever they make the hero do, a player of the original could do with perfectly timed
// keys. The demos keep the original controls.
#pragma once

#include "core/int.hpp"
#include <definitive/press_latch.hpp>

namespace pre2 {

struct Sim;

// The six game inputs as bits (the values of an input log entry, InputLogEntry::value).
inline constexpr u8 kInputLeft = 0x01;
inline constexpr u8 kInputRight = 0x02;
inline constexpr u8 kInputUp = 0x04;
inline constexpr u8 kInputDown = 0x08;
inline constexpr u8 kInputFire = 0x10;
inline constexpr u8 kInputLook = 0x20;

// Not original state. With `requested` false nothing else here is written.
struct ResponsiveControls {
    bool requested = false;     // S: the run input (Game::request_responsive_controls)
    def::PressLatch<u8> pressed; // the inputs whose keys went down since the last poll
    u8 last_horizontal = 0;     // the newer of Left and Right, by the key press
    u8 last_vertical = 0;       // the newer of Up and Down
    u16 last_poll_tick = 0;     // Clocks::timer_tick_count at the last poll
    bool looking = false;       // Left and Right held together mean the look-around
    // A jump asked for while the hero could not jump: for how many frames the key was down, and
    // the frames left until it is forgotten.
    u8 jump_frames = 0;
    u8 jump_wait = 0;
    u8 fire_wait = 0;           // the same for an attack
    u8 fire_aim = 0;            // Up or Down held with it: which strike was asked for
};

// A key of `input` went down (keyboard_byte; repeats of a held key are not presses).
void note_input_press(ResponsiveControls& c, u8 input);

// The inputs the hero gets this frame, from the keys `held` now.
u8 responsive_inputs(Sim& g, u8 held);

}  // namespace pre2
