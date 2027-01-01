#include "app/settings.hpp"
#include "app/controls.hpp"

namespace pre2::app {

Settings::Settings() {
    for (std::size_t i = 0; i < kKeyActions; ++i) keys[i] = default_keys(static_cast<Action>(i));
    for (std::size_t i = 0; i < kButtonActions; ++i) buttons[i] = default_buttons(static_cast<Action>(static_cast<std::size_t>(Action::Jump) + i));
}

Settings default_settings(bool touch_device) {
    Settings s;
    if (touch_device) {
        s.mode = Mode::Widescreen;
        s.aspect = Aspect::Window;
        s.interpolate = true;
        s.smooth_transitions = true;
        s.smooth_fades = true;
        s.fullscreen = true;
        s.skip_intro = true;
    }
    return s;
}

} // namespace pre2::app
