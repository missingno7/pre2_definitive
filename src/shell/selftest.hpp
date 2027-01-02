#pragma once

#include "app/host.hpp"
#include "platform/platform.hpp"

namespace pre2::shell {

#ifdef PRE2_CLIENT_PROBE
int platform_selftest();
const char* scene_name(const Scene& scene);
std::vector<u32> compose_window(int ww, int wh, const platform::VideoFrame& f, const platform::UiLayer& ui,
                                def::FrameScale frame_scale, def::Filter filter, bool software = false);
// The picture in its own pixels, with its transition over it.
std::vector<u32> flat_picture(const platform::VideoFrame& f);

// Input for --selftest, decided on logical time and on what the game shows. Keys: taps Space and
// Enter (alternately, once a second) through the start-up screens, the front end and the mode
// screen; in a live game holds Right and taps Up (jump) and Space (fire) in turn. Touch (--touch):
// the same through the on-screen controls: taps in the menus, the stick pushed right and JUMP /
// BASH taps in a live game.
class Script {
public:
    explicit Script(bool touch) : touch_(touch) {}

    void step(app::Host& h, int window_w, int window_h);
    unsigned taps() const { return taps_; }

private:
    static constexpr u64 kStick = 100, kTap = 101;

    void finger(app::Host& h, app::PointerInput::Phase phase, u64 id, float x, float y);
    void touch_step(app::Host& h, double t, bool playing, float w, float hgt);

    bool touch_ = false;
    Key tap_ = Key::None;
    bool tap_down_ = false;
    float tap_x_ = 0, tap_y_ = 0;
    double release_at_ = 0.0, next_tap_ = 1.0;
    bool right_ = false;
    unsigned count_ = 0, taps_ = 0;
};

#endif
// A play field that stays black for a second while the game shows a level with a picture is
// written to the log once, with the state that decides the picture (level, camera, region,
// widths). Such a picture was reported from play and could not be reproduced; this is the
// evidence for the next time. It reads the scene and the presented frame only.
class BlackWatch {
public:
    void look(const Scene& scene, const app::FrameView& f, LogicalTime now, bool paused);

private:
    // Every fourth pixel of every fourth play-field row is literal black.
    static bool black(const app::FrameView& f);

    LogicalTime since_{};
    bool since_set_ = false;
    bool reported_ = false;
};

}  // namespace pre2::shell
