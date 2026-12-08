// How the next iteration of a lifecycle loop is paced.
//
// Every loop of the original program waits in one of four ways (timing.md section 7). A
// lifecycle state machine does one iteration of its loop per step and returns the wait that
// follows it; the scheduler resumes it when that wait is over. Nothing blocks.
#pragma once

#include "core/int.hpp"

namespace pre2 {

enum class Pace : u8 {
    Now,      // no wait: step again at the same logical instant
    Frame,    // PresentFrame / WaitSoundTicks: three timer ticks since the last frame, no catch-up
    Retrace,  // WaitVerticalRetrace and its variants: the next display retrace start
    Turn,     // one turn of an unpaced busy loop: the next timer tick, or at once when a key event arrives
    Done,     // the sequence has finished; its parent continues at the same logical instant
};

}  // namespace pre2
