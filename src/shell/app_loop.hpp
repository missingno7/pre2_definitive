// The program's main loop, written against callbacks (app::GameSession in main.cpp).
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
    platform::Platform::MenuInput menu;
    std::function<void(const KeyEvent&)> key;                       // input, in arrival order
    std::function<void(LogicalDuration)> advance;                   // run the game for dt
    std::function<platform::VideoFrame()> frame;                    // the newest picture
    std::function<platform::UiLayer()> ui;                          // optional: drawn over it (width 0: none)
    std::function<void(platform::AudioOutput&)> fill_audio;         // keep the queue topped up
    std::function<void(const platform::WindowEvent&)> window;       // optional
    std::function<void(const platform::PointerEvent&)> pointer;     // optional (touch hook)
    std::function<void(const platform::PadEvent&)> pad;             // optional
    std::function<void()> pad_removed;                              // optional
    std::function<void()> back;                                     // optional (Android Back)
    std::function<void()> after_input;                              // optional: once per iteration
    std::function<int()> frame_cap;                                 // optional: presents per second, 0 = none
    std::function<bool()> done;                                     // optional: leave the loop
    // Optional (frame capture): a duration above zero is the step of every iteration in place
    // of the real clock, and the loop does not wait between iterations.
    std::function<LogicalDuration()> fixed_step;
};

struct LoopResult {
    unsigned frames = 0;                // presented
    LogicalDuration advanced;           // total handed to advance()
};

// Runs until the window is closed, `done` returns true or `max_frames` (0: no limit) frames
// were presented. A pause in the real clock longer than kMaxStep (a breakpoint, a suspended
// app) is not replayed as game time (the game session clamps a step further).
LoopResult run(platform::Platform& platform, const LoopHooks& hooks, unsigned max_frames);

}  // namespace pre2::shell
