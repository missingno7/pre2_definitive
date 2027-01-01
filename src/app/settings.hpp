// Live game settings. Menu, command-line and file declarations are in menu_settings.cpp.
#pragma once

#include <array>
#include <definitive/scaler.hpp>
#include <definitive/touch_layout.hpp>
#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "app/touch_controls.hpp"
#include "core/int.hpp"
#include "core/keys.hpp"
#include "render/faithful.hpp"

namespace pre2::app {

// faithful: the original picture, nothing enhanced; enhanced: 320 columns with the enabled
// enhancements; widescreen: enhanced, wider than 320 (width from `aspect`).
enum class Mode : u8 { Faithful, Enhanced, Widescreen };
enum class Aspect : u8 { R16x9, R16x10, R21x9, Window };
// square: 320x200 shows 16:10; crt: the original's 4:3 display (pixels 6/5 taller than wide).
enum class PixelAspect : u8 { Crt, Square };
using Filter = def::Filter;
// original: the original's 8-bit mono mix at its own rate; enhanced: the same music and effects
// mixed at the device rate in stereo (audio/enhanced_engine.hpp).
enum class AudioMode : u8 { Original, Enhanced };
// classic: the original game's 320-pixel simulation; widescreen: the simulation's own view is the
// widescreen presentation's width (simulation_width), from the next level start on.
enum class Simulation : u8 { Classic, Widescreen };

// What a player can ask for (app/controls.hpp). Those before Menu have keys of the keyboard, those
// from Jump on have gamepad buttons (the d-pad and the left stick always move).
enum class Action : u8 { Left, Right, Down, Jump, Strike, StrikeUp, Look, Pause, Menu, Count };
inline constexpr std::size_t kKeyActions = static_cast<std::size_t>(Action::Menu);
inline constexpr std::size_t kButtonActions = static_cast<std::size_t>(Action::Count) - static_cast<std::size_t>(Action::Jump);
inline constexpr std::size_t kBindings = 2;   // a primary and a secondary one for each

// The bindable gamepad buttons, by position (Guide is reserved for the pause dialog). Count: none.
enum class PadSlot : u8 {
    South, East, West, North, Back, Start, LeftStick, RightStick, LeftShoulder, RightShoulder, LeftTrigger, RightTrigger,
    Count
};
inline constexpr std::size_t kPadSlots = static_cast<std::size_t>(PadSlot::Count);

struct Settings {
    Mode mode = Mode::Faithful;
    Aspect aspect = Aspect::R16x9;
    bool interpolate = false;
    bool modern_camera = false;          // the simulation's modern camera (Game::request_modern_camera); implies interpolation
    bool smooth_transitions = false;
    bool smooth_fades = false;           // palette fades blended between their steps
    bool run_ahead = true;               // the three smooth settings without their delay (Game::look_ahead)
    render::HudLayout hud = render::HudLayout::Anchored;
    render::BackdropPolicy backdrop = render::BackdropPolicy::Mirror;
    bool fullscreen = false;
    int window_scale = 3;                // 1..6: window = picture height 200 (crt: 240) x scale
    bool vsync = true;
    int frame_cap = 0;                   // presents per second, 0 = no cap
    def::FrameScale frame_scale = def::FrameScale::fit;
    Filter filter = Filter::Nearest;
    bool hd_tiles = false;
    PixelAspect pixel_aspect = PixelAspect::Square;
    int volume = 100;                    // percent
    bool mute = false;
    def::sdl::TouchControls touch{};
    AudioMode audio = AudioMode::Enhanced;
    int music_volume = 100;              // percent, enhanced audio only
    int effects_volume = 100;            // percent, enhanced audio only
    bool spatial_effects = true;         // effects panned by their position on screen, enhanced audio only
    Simulation simulation = Simulation::Classic;
    bool responsive_controls = true;     // taps and early presses count (Game::request_responsive_controls)
    bool skip_intro = false;             // a fire key ends the TITUS and PRESENT title screens (read at program start)
    bool stick_jumps = false;            // the left stick jumps when pushed up; false: it aims a strike and climbs with the glider
    bool look_always = false;           // Keep LOOK visible even while the hero cannot look
    std::array<std::array<Key, kBindings>, kKeyActions> keys{};              // by Action
    std::array<std::array<PadSlot, kBindings>, kButtonActions> buttons{};    // by Action from Jump on

    Settings();
    bool operator==(const Settings&) const = default;
};

// Desktop: the original picture (square pixels). Touch devices (no F10, no keyboard): the
// enhancements on, the window's own aspect, fullscreen, skippable intro. Both: the responsive controls.
Settings default_settings(bool touch_device);

} // namespace pre2::app
