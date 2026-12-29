#include "shell/app_loop.hpp"

#include <algorithm>

namespace pre2::shell {

namespace {
constexpr i64 kMaxStepNs = 250'000'000;       // never advance the game by more than this at once
constexpr i64 kMinIterationVsyncNs = 2'000'000;   // guards against a present() that does not block
constexpr i64 kMinIterationFreeNs = 8'000'000;    // without vsync: about 120 iterations a second
}  // namespace

LoopResult run(platform::Platform& platform, const LoopHooks& hooks, unsigned max_frames) {
    LoopResult result;
    platform::InputEvents events;
    i64 last = platform.now_ns();
    for (;;) {
        const i64 start = platform.now_ns();

        platform.poll(events);
        for (const auto& k : events.keys) {
            if (hooks.key) hooks.key(k);
        }
        for (const auto& w : events.window) {
            if (hooks.window) hooks.window(w);
        }
        for (const auto& p : events.pointers) {
            if (hooks.pointer) hooks.pointer(p);
        }
        for (const auto& p : events.pads) {
            if (hooks.pad) hooks.pad(p);
        }
        if (events.pad_removed && hooks.pad_removed) hooks.pad_removed();
        if (events.back && hooks.back) hooks.back();
        if (hooks.after_input) hooks.after_input();
        if (events.quit) break;

        const LogicalDuration fixed = hooks.fixed_step ? hooks.fixed_step() : LogicalDuration{};
        const bool stepped = fixed > LogicalDuration{};
        const i64 dt_ns = std::clamp<i64>(start - last, 0, kMaxStepNs);
        last = start;
        // While the app is in the background the game does not run.
        if (!platform.suspended()) {
            const LogicalDuration dt = stepped ? fixed : LogicalDuration::from_ns(dt_ns);
            if (hooks.advance) hooks.advance(dt);
            result.advanced = result.advanced + dt;
            if (hooks.fill_audio) hooks.fill_audio(platform.audio());
            if (hooks.frame) {
                const platform::VideoFrame f = hooks.frame();
                const platform::UiLayer ui = hooks.ui ? hooks.ui() : platform::UiLayer{};
                platform.present(f, ui.width > 0 ? &ui : nullptr);
                ++result.frames;
            }
        }
        if (max_frames != 0 && result.frames >= max_frames) break;
        if (hooks.done && hooks.done()) break;
        if (stepped) continue;

        i64 min_iteration = platform.vsync_active() ? kMinIterationVsyncNs : kMinIterationFreeNs;
        // A frame cap limits presents; without vsync it replaces the default pace.
        if (const int cap = hooks.frame_cap ? hooks.frame_cap() : 0; cap > 0)
            min_iteration = std::max<i64>(platform.vsync_active() ? min_iteration : kMinIterationVsyncNs, 1'000'000'000LL / cap);
        const i64 spent = platform.now_ns() - start;
        if (spent < min_iteration) platform.delay_ns(min_iteration - spent);
    }
    return result;
}

}  // namespace pre2::shell
