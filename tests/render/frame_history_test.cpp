#include "render/frame_history.hpp"

int main() {
    using namespace pre2;
    render::FrameHistory h;
    const auto t = [](int ms) { return LogicalTime{} + LogicalDuration::from_ns(ms * 1'000'000); };
    const auto scene = [](unsigned step) { Scene value; value.sim_step = step; return value; };
    const auto show = [&](unsigned step, int ms, int view) { h.publish(scene(step), t(ms), t(view)); };
    if (h.select(t(5), t(5), true))
        return 1;
    show(1, 10, 10);
    show(2, 20, 20);
    h.predict(scene(3), t(35), t(35));
    auto w = h.select(t(25), t(25), true);
    if (!w || w->available != 3 || w->index != 1 || h.at(2).scene.sim_step != 3)
        return 2;
    if (h.select(t(35), t(35), true)->available != 2 || h.select(t(25), t(25), false)->available != 2)
        return 3;
    if (h.select(t(9), t(0), true) || h.select(t(19), t(30), true)->available != 1)
        return 4;
    show(2, 22, 22);
    if (h.latest()->shown_at != t(20) || h.select(t(25), t(25), true)->available != 2)
        return 5;
    show(3, 23, 20);
    show(4, 24, 24);
    if (h.size() != 4 || h.at(0).scene.sim_step != 1 || h.at(2).view_at != t(20))
        return 6;
    if (h.select(t(24), t(0), false)->time != t(10) || h.select(t(24), t(23), false)->index != 2)
        return 7;
    show(5, 24, 24);
    if (h.at(h.select(t(24), t(24), false)->index).scene.sim_step != 5)
        return 8;
    show(5, 2, 24);
    if (h.size() != 1 || h.latest()->view_at != t(2))
        return 9;
    for (int i = 3; i <= 36; ++i) show(unsigned(i + 10), i, i);
    if (h.size() != 32 || h.at(0).scene.sim_step != 15) return 12;
    h.predict(scene(6), t(37), t(37));
    h.reset();
    if (h.latest() || h.select(t(2), t(2), true))
        return 10;
    try {
        h.at(0);
        return 11;
    } catch (const std::out_of_range&) {
    }
}
