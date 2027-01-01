#include "shell/app_loop.hpp"

#include <algorithm>
#include <definitive/host.hpp>

namespace pre2::shell {

LoopResult run(platform::Platform& platform, const LoopHooks& hooks, unsigned max_frames) {
    LoopResult result;
    platform::InputEvents events;
    auto& stats = platform.diagnostics();
    bool stepped = false;
    bool resumed = false;
    auto deliver = [&] {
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
    };
    auto poll = [&] {
        platform.poll(events, hooks.menu, hooks.menu ? std::function<void()>(deliver) : std::function<void()>{});
        resumed = platform.take_resume();
        if (!hooks.menu) deliver();
        if (hooks.after_input) hooks.after_input();
        return !events.quit;
    };
    auto frame = [&](std::uint64_t elapsed) {
        const LogicalDuration fixed = hooks.fixed_step ? hooks.fixed_step() : LogicalDuration{};
        stepped = fixed > LogicalDuration{};
        const auto dt = stepped ? fixed : LogicalDuration::from_ns(static_cast<i64>(std::min<std::uint64_t>(elapsed, 250'000'000)));
        if (hooks.advance) {
            def::Measure timing(&stats, def::Phase::simulation);
            hooks.advance(dt);
        }
        result.advanced = result.advanced + dt;
        if (hooks.fill_audio) {
            def::Measure timing(&stats, def::Phase::audio);
            auto& audio = platform.audio();
            if (stats.enabled && audio.available())
                stats[def::Phase::queue].add(static_cast<u64>(audio.queued_ns()));
            hooks.fill_audio(audio);
        }
        if (hooks.frame) {
            const auto f = hooks.frame();
            const auto ui = [&] {
                if (!hooks.ui) return platform::UiLayer{};
                def::Measure timing(&stats, def::Phase::ui);
                return hooks.ui();
            }();
            platform.present(f, ui.width > 0 ? &ui : nullptr);
            ++result.frames;
        }
    };
    auto done = [&] { return (max_frames && result.frames >= max_frames) || (hooks.done && hooks.done()); };
    auto pace = [&] { return def::Pace{platform.vsync_active(), hooks.frame_cap ? hooks.frame_cap() : 0, stepped}; };
    def::run_host(stats, [&] { return static_cast<u64>(platform.now_ns()); },
                  [&](u64 ns) { platform.delay_ns(static_cast<i64>(ns)); }, poll,
                  [&] { return platform.suspended(); }, frame, done, pace, &resumed);
    platform.audio().report(stats);
    if (!stats.save()) throw std::runtime_error("cannot write DEF_REPORT");
    return result;
}

}  // namespace pre2::shell
