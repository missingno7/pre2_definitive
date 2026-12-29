// The player's settings: one record, stored as JSON in the user data folder (docs/REUSE.md 1.10).
//
// Precedence: defaults < file < command line. Command-line overrides apply to the run only;
// the overlay saves only the field it edited (SettingsStore::commit). Keys this version does not
// know are kept and written back as they were. An invalid value of a known key falls back to
// that key's default; its siblings survive. The file is at most 64 KiB and nested at most 32
// deep; a file that cannot be read or parsed is left as it is (changes apply to the run only).
//
// Nothing here reaches the simulation (every setting is presentation, audio output, window or
// input mapping) except `simulation`: the optional TRUE WIDESCREEN SIMULATION
// (docs/WIDESCREEN_SIMULATION.md), which changes gameplay and is latched at the next level start,
// `modern_camera` and `responsive_controls` (docs/CAMERA.md, docs/CONTROLS.md), in force at once,
// and `skip_intro` (GameConfig::skippable_intro), which is read once when the program starts.
#pragma once

#include <array>
#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/int.hpp"
#include "core/keys.hpp"
#include "render/faithful.hpp"

namespace pre2::app {

// faithful: the original picture, nothing enhanced; enhanced: 320 columns with the enabled
// enhancements; widescreen: enhanced, wider than 320 (width from `aspect`).
enum class Mode : u8 { Faithful, Enhanced, Widescreen };
enum class Aspect : u8 { R16x9, R16x10, R21x9, Window };
// square: 320x200 shows 16:10; crt: the original's 4:3 display (pixels 6/5 taller than wide).
enum class PixelAspect : u8 { Square, Crt };
enum class Filter : u8 { Nearest, Linear };
// original: the original's 8-bit mono mix at its own rate; enhanced: the same music and effects
// mixed at the device rate in stereo (audio/enhanced_engine.hpp).
enum class AudioMode : u8 { Original, Enhanced };
// classic: the original game's 320-pixel simulation; widescreen: the simulation's own view is the
// widescreen presentation's width (simulation_width), from the next level start on.
enum class Simulation : u8 { Classic, Widescreen };

// What a gamepad button gives the game (always a key of the original).
enum class PadAction : u8 { None, Jump, Down, Left, Right, Fire, Enter, Look, Pause, Escape, Restart, GiveUp, Sound };
Key pad_action_key(PadAction a);

// The rebindable gamepad buttons (Guide is reserved for the pause dialog; the d-pad and the left
// stick always move).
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
    bool integer_scaling = false;
    Filter filter = Filter::Nearest;
    PixelAspect pixel_aspect = PixelAspect::Square;
    int volume = 100;                    // percent
    bool mute = false;
    AudioMode audio = AudioMode::Enhanced;
    int music_volume = 100;              // percent, enhanced audio only
    int effects_volume = 100;            // percent, enhanced audio only
    bool spatial_effects = true;         // effects panned by their position on screen, enhanced audio only
    Simulation simulation = Simulation::Classic;
    bool responsive_controls = true;     // taps and early presses count (Game::request_responsive_controls)
    bool skip_intro = false;             // a fire key ends the TITUS and PRESENT title screens (read at program start)
    std::array<PadAction, kPadSlots> pad{};

    Settings();
    PadAction& pad_at(PadSlot s) { return pad[static_cast<std::size_t>(s)]; }
    PadAction pad_at(PadSlot s) const { return pad[static_cast<std::size_t>(s)]; }
    bool operator==(const Settings&) const = default;
};

// Desktop: the original picture (square pixels). Both: the responsive controls. Touch devices (no F10, no keyboard): the enhancements on, the window's own
// aspect, fullscreen, skippable intro.
Settings default_settings(bool touch_device);

enum class SettingId : u8 {
    Mode, Aspect, Interpolate, ModernCamera, SmoothTransitions, SmoothFades, RunAhead, Hud, Backdrop,
    Fullscreen, WindowScale, Vsync, FrameCap, IntegerScaling, Filter, PixelAspect,
    Volume, Mute, Audio, MusicVolume, EffectsVolume, SpatialEffects, Simulation, ResponsiveControls, SkipIntro,
    PadFirst,   // + PadSlot
    Count = PadFirst + kPadSlots
};
inline constexpr std::size_t kSettingCount = static_cast<std::size_t>(SettingId::Count);
inline SettingId pad_setting(PadSlot s) { return static_cast<SettingId>(static_cast<unsigned>(SettingId::PadFirst) + static_cast<unsigned>(s)); }

// The JSON key (also the command-line option with '_' -> '-').
const char* setting_key(SettingId id);
// Short label for the overlay.
const char* setting_label(SettingId id);
// Parses `text` (enum name, number, true/false/on/off/1/0) into the field. False: invalid, the
// field is unchanged.
bool set_setting(Settings& s, SettingId id, std::string_view text);
// The value as text (the same form set_setting accepts and the file stores, unquoted).
std::string setting_text(const Settings& s, SettingId id);
// One step through the values (cycling), as the overlay does with Left/Right.
void adjust_setting(Settings& s, SettingId id, int direction);
void copy_setting(Settings& dst, const Settings& src, SettingId id);
bool same_setting(const Settings& a, const Settings& b, SettingId id);
// The setting named by `key` (JSON key or option name). False when unknown.
bool find_setting(std::string_view key, SettingId& id);

// ---- the file -----------------------------------------------------------------------------------

inline constexpr std::size_t kSettingsMaxBytes = 64 * 1024;
inline constexpr int kSettingsMaxDepth = 32;
inline constexpr int kSettingsVersion = 1;

// A member this version does not know: its decoded key, and the key token and value text exactly
// as they were in the file.
struct UnknownMember {
    std::string key;
    std::string raw_key;
    std::string raw_value;
};

struct SettingsDocument {
    Settings values;
    std::vector<UnknownMember> unknown;   // in file order
    // The file must not be overwritten (a newer version, or not readable/parsable).
    bool keep_file = false;
};

// Parses a settings document over `defaults`. Problems are appended to `warnings`. Returns
// false when the text is not a JSON object within the limits (the document is then the defaults
// with keep_file set).
bool parse_settings(std::string_view json, const Settings& defaults, SettingsDocument& out, std::vector<std::string>& warnings);
std::string serialize_settings(const SettingsDocument& doc);

enum class LoadResult { Loaded, Missing, Failed };
LoadResult load_settings(const std::filesystem::path& path, const Settings& defaults, SettingsDocument& out,
                         std::vector<std::string>& warnings);
// Atomic: a sibling temporary file, then a rename over the old one. False (and `error`) on
// failure; the old file is then intact.
bool save_settings(const std::filesystem::path& path, const SettingsDocument& doc, std::string& error);

// The saved record and the run's active record (saved + command-line overrides).
class SettingsStore {
public:
    SettingsStore(std::filesystem::path path, const Settings& defaults);
    // Reads the file (if a path is set). Problems go to warnings().
    void load();
    // A command-line override, for this run only. False: unknown key or invalid value.
    bool override_setting(std::string_view key, std::string_view value, std::string& error);
    // The active field `id` changed (the overlay): copy it into the saved record and write the
    // file. False when it could not be saved (the change still applies to the run).
    bool commit(SettingId id);

    const Settings& active() const { return active_; }
    Settings& active() { return active_; }
    const SettingsDocument& saved() const { return saved_; }
    const std::filesystem::path& path() const { return path_; }
    const Settings& defaults() const { return defaults_; }
    const std::vector<std::string>& warnings() const { return warnings_; }
    // Why edits are not saved ("" when they are).
    const std::string& save_problem() const { return save_problem_; }

private:
    std::filesystem::path path_;
    Settings defaults_;
    SettingsDocument saved_;
    Settings active_;
    std::vector<std::string> warnings_;
    std::string save_problem_;
};

}  // namespace pre2::app
