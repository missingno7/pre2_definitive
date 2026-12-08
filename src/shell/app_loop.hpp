// The program's main loop, written against callbacks so that the real game replaces the
// bring-up content without touching the loop.
//
// Time: the loop measures real elapsed time with Platform::now_ns() and hands it to the game as
// a LogicalDuration (`advance`). The game owns its clocks (core/logical_time.hpp) and steps
// them as often as the duration allows; neither the display's refresh rate nor the audio
// device decides how fast the game runs.
#pragma once

#include <functional>

#include "core/keys.hpp"
#include "core/logical_time.hpp"
#include "platform/platform.hpp"

namespace pre2::shell {

struct LoopHooks {
    std::function<void(const KeyEvent&)> key;                       // input, in arrival order
    std::function<void(LogicalDuration)> advance;                   // run the game for dt
    std::function<platform::VideoFrame()> frame;                    // the newest picture
    std::function<void(platform::AudioOutput&)> fill_audio;         // keep the queue topped up
    std::function<void(const platform::WindowEvent&)> window;       // optional
    std::function<void(const platform::PointerEvent&)> pointer;     // optional (touch hook)
};

struct LoopResult {
    unsigned frames = 0;                // presented
    LogicalDuration advanced;           // total handed to advance()
};

// Runs until the window is closed or `max_frames` (0: no limit) frames were presented.
// A pause in the real clock longer than kMaxStep (a breakpoint, a suspended app) is not
// replayed as game time.
LoopResult run(platform::Platform& platform, const LoopHooks& hooks, unsigned max_frames);

}  // namespace pre2::shell
