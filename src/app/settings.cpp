#include "app/settings.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <utility>
#include <system_error>

#include "app/controls.hpp"

namespace pre2::app {

namespace {

// ---- the field table: one entry per setting --------------------------------------------------

using Field = def::SettingField<Settings>;
using Def = def::SettingNumber;

template<auto Member>
constexpr Field choice(const char* key, const char* label, std::span<const char* const> values, const char* help) {
    return Field::member<Member>(key, label, Def::choices_of(values), help);
}

constexpr const char* kModes[] = {"faithful", "enhanced", "widescreen"};
constexpr const char* kAspects[] = {"16:9", "16:10", "21:9", "window"};
constexpr const char* kHuds[] = {"anchored", "left", "centre", "right", "none"};
constexpr render::HudLayout kHudValues[] = {render::HudLayout::Anchored, render::HudLayout::Left, render::HudLayout::Centre,
                                            render::HudLayout::Right, render::HudLayout::None};
constexpr const char* kBackdrops[] = {"black", "mirror", "stretch"};
constexpr const char* kScaleModes[] = {"fit", "integer", "stretch"};
constexpr const char* kPixelAspects[] = {"square", "crt"};
constexpr const char* kAudioModes[] = {"original", "enhanced"};
constexpr const char* kSimulations[] = {"classic", "widescreen"};

constexpr int kCapStops[] = {0, 30, 60, 75, 120, 144, 165, 240};

int hud_index(render::HudLayout h) {
    for (int i = 0; i < static_cast<int>(std::size(kHudValues)); ++i)
        if (kHudValues[i] == h) return i;
    return 0;
}

#define PRE2_KEY(key) {key, ""}, {key "_2", ""}
constexpr Field kFields[kSettingCount] = {
    choice<&Settings::mode>("mode", "Mode", kModes, "Widescreen shows more of the level."),
    choice<&Settings::aspect>("aspect", "Aspect ratio", kAspects, "Choose Window to follow resizing."),
    Field::member<&Settings::interpolate>("interpolate", "Interpolation", {Def::toggle}, "Smooth motion between game frames."),
    Field::member<&Settings::modern_camera>("modern_camera", "Modern camera", {Def::toggle}, "Look ahead in the direction you move."),
    Field::member<&Settings::smooth_transitions>("smooth_transitions", "Smooth transitions", {Def::toggle}, "Animate wipes between game frames."),
    Field::member<&Settings::smooth_fades>("smooth_fades", "Smooth palette fades", {Def::toggle}, "Blend colours between fade steps."),
    Field::member<&Settings::run_ahead>("run_ahead", "Run-ahead", {Def::toggle}, "Removes one frame of smoothing delay."),
    {"hud", "HUD layout", Def::choices_of(kHuds),
     [](const Settings& s) { return hud_index(s.hud); },
     [](Settings& s, int i) { s.hud = kHudValues[i]; }, "Move or hide the status bar."},
    choice<&Settings::backdrop>("backdrop", "Side borders", kBackdrops, "Fill the sides of narrow backgrounds."),
    Field::member<&Settings::fullscreen>("fullscreen", "Fullscreen", {Def::toggle}, ""),
    Field::member<&Settings::window_scale>("window_scale", "Window scale", {Def::integer, 1, 6}, ""),
    Field::member<&Settings::vsync>("vsync", "Vsync", {Def::toggle}, "Sync frames to the display refresh."),
    Field::member<&Settings::frame_cap>("frame_cap", "Frame cap", {Def::integer, 0, 1000, 1, {}, kCapStops}, "Game speed stays the same."),
    choice<&Settings::frame_scale>("scaling", "Screen scaling", kScaleModes, "Fit preserves aspect; stretch fills the window."),
    choice<&Settings::filter>("filter", "Image filter", def::filter_keys, ""),
    Field::member<&Settings::hd_tiles>("hd_tiles", "HD tiles", {Def::toggle}, "Levels without HD art stay original."),
    choice<&Settings::pixel_aspect>("pixel_aspect", "Pixel shape", kPixelAspects, "CRT shows 320 x 200 in a 4:3 frame."),
    Field::member<&Settings::volume>("volume", "Master volume", {Def::integer, 0, 100, 10}, ""),
    Field::member<&Settings::mute>("mute", "Mute", {Def::toggle}, ""),
    choice<&Settings::audio>("audio", "Audio", kAudioModes, "Enhanced unlocks separate volumes."),
    Field::member<&Settings::music_volume>("music_volume", "Music volume", {Def::integer, 0, 100, 10}, ""),
    Field::member<&Settings::effects_volume>("effects_volume", "Effects volume", {Def::integer, 0, 100, 10}, ""),
    Field::member<&Settings::spatial_effects>("spatial_effects", "Spatial effects", {Def::toggle}, "Pan effects based on their position."),
    choice<&Settings::simulation>("simulation", "Simulation", kSimulations, "Applies when the next level starts."),
    Field::member<&Settings::responsive_controls>("responsive_controls", "Responsive controls", {Def::toggle}, "Keeps taps between input checks."),
    Field::member<&Settings::skip_intro>("skip_intro", "Allow intro skip", {Def::toggle}, "After restart, Fire skips logos."),
    Field::member<&Settings::stick_jumps>("stick_jumps", "Jump with stick", {Def::toggle}, "Turn off to aim up without jumping."),
    Field::member<&Settings::touch_opacity>("touch_opacity", "Opacity", {Def::integer, 20, 100, 10}, ""),
    Field::member<[](auto& s) -> auto& { return s.touch.left_handed; }>("touch_left_handed", "Left-handed", {Def::toggle}, "Move the stick to the right."),
    Field::member<[](auto& s) -> auto& { return s.touch.look_always; }>("touch_look_always", "Always show LOOK", {Def::toggle}, "Keep LOOK visible when unavailable."),
    Field::member<[](auto& s) -> auto& { return s.touch.fixed_stick; }>("touch_fixed_stick", "Fixed stick", {Def::toggle}, "Off places the stick at first touch."),
    {"touch_jump", ""},
    {"touch_bash", ""},
    {"touch_bash_up", ""},
    {"touch_look", ""},
    {"touch_pause", ""},
    {"touch_menu", ""},
    {"touch_stick", ""},
    PRE2_KEY("key_left"),
    PRE2_KEY("key_right"),
    PRE2_KEY("key_down"),
    PRE2_KEY("key_jump"),
    PRE2_KEY("key_strike"),
    PRE2_KEY("key_strike_up"),
    PRE2_KEY("key_look"),
    PRE2_KEY("key_pause"),
    PRE2_KEY("button_jump"),
    PRE2_KEY("button_strike"),
    PRE2_KEY("button_strike_up"),
    PRE2_KEY("button_look"),
    PRE2_KEY("button_pause"),
    PRE2_KEY("button_menu"),
};
#undef PRE2_KEY

const Field& field(SettingId id) { return kFields[static_cast<std::size_t>(id)]; }

// The place of `id` in the group of bindings that begins at `first` (huge when before it).
std::size_t binding(SettingId id, SettingId first) { return static_cast<std::size_t>(id) - static_cast<std::size_t>(first); }

// A touch control's place as one number (37 bits) and back.
double spot_number(const TouchSpot& t) {
    return static_cast<double>((((static_cast<u64>(t.x) << 16 | t.y) << 8 | t.size) << 3) | (t.right ? 4u : 0u) | (t.bottom ? 2u : 0u) | (t.hidden ? 1u : 0u));
}
TouchSpot spot_of(double v) {
    const auto n = static_cast<u64>(v);
    return {(n & 4) != 0, (n & 2) != 0, static_cast<u16>(n >> 27), static_cast<u16>(n >> 11), static_cast<u8>(n >> 3), (n & 1) != 0};
}

// "bottom_right 200 250 100", then " hidden": the corner, the distance from it, the size.
std::string spot_text(const TouchSpot& t) {
    return std::string(t.bottom ? "bottom" : "top") + (t.right ? "_right " : "_left ") + std::to_string(t.x) + " " + std::to_string(t.y) + " " +
           std::to_string(t.size) + (t.hidden ? " hidden" : "");
}
bool parse_spot(std::string_view text, TouchSpot& t) {
    std::vector<std::string_view> words;
    for (std::size_t at = 0; at <= text.size();) {
        const std::size_t end = std::min(text.find(' ', at), text.size());
        words.push_back(text.substr(at, end - at));
        at = end + 1;
    }
    if (words.size() != 4 && !(words.size() == 5 && words[4] == "hidden")) return false;
    TouchSpot r;
    r.hidden = words.size() == 5;
    r.bottom = words[0].substr(0, 7) == "bottom_";
    r.right = words[0] == "bottom_right" || words[0] == "top_right";
    if (!r.right && words[0] != "bottom_left" && words[0] != "top_left") return false;
    int n[3];
    for (std::size_t i = 0; i < 3; ++i) {
        const std::string_view w = words[i + 1];
        const auto [end, error] = std::from_chars(w.data(), w.data() + w.size(), n[i]);
        if (error != std::errc{} || end != w.data() + w.size()) return false;
    }
    if (n[0] < 0 || n[0] > TouchSpot::kMost || n[1] < 0 || n[1] > TouchSpot::kMost || n[2] < TouchSpot::kMinSize || n[2] > TouchSpot::kMaxSize) return false;
    r.x = static_cast<u16>(n[0]);
    r.y = static_cast<u16>(n[1]);
    r.size = static_cast<u8>(n[2]);
    t = r;
    return true;
}

// Every field as a number (choice index, 0/1, integer, real) and back: the one place that knows
// which member a setting is.
double get_value(const Settings& s, SettingId id) {
    if (const auto get = field(id).get) return get(s);
    if (const std::size_t t = binding(id, SettingId::TouchFirst); t < kTouchParts) return spot_number(s.touch.spots[t]);
    if (const std::size_t k = binding(id, SettingId::KeyFirst); k < kKeyActions * kBindings)
        return static_cast<double>(s.keys[k / kBindings][k % kBindings]);
    if (const std::size_t b = binding(id, SettingId::ButtonFirst); b < kButtonActions * kBindings)
        return static_cast<double>(s.buttons[b / kBindings][b % kBindings]);
    return 0.0;
}

void put_value(Settings& s, SettingId id, double v) {
    if (const auto put = field(id).put) {
        put(s, static_cast<int>(v));
        return;
    }
    const int i = binding(id, SettingId::TouchFirst) < kTouchParts ? 0 : static_cast<int>(v);
    if (const std::size_t t = binding(id, SettingId::TouchFirst); t < kTouchParts) s.touch.spots[t] = spot_of(v);
    else if (const std::size_t k = binding(id, SettingId::KeyFirst); k < kKeyActions * kBindings)
        s.keys[k / kBindings][k % kBindings] = static_cast<Key>(i);
    else if (const std::size_t b = binding(id, SettingId::ButtonFirst); b < kButtonActions * kBindings)
        s.buttons[b / kBindings][b % kBindings] = static_cast<PadSlot>(i);
}

}  // namespace

// ---- values -------------------------------------------------------------------------------------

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

const char* setting_key(SettingId id) { return id < SettingId::Count ? field(id).key : ""; }
const char* setting_label(SettingId id) { return id < SettingId::Count ? field(id).label : ""; }
const char* setting_help(SettingId id) { return id < SettingId::Count ? field(id).help : ""; }

bool find_setting(std::string_view key, SettingId& id) {
    return def::find_setting_field(kFields, key, id);
}

bool set_setting(Settings& s, SettingId id, std::string_view text) {
    if (id >= SettingId::Count) return false;
    if (field(id).put) return field(id).set(s, text);
    if (id < SettingId::KeyFirst) {
        TouchSpot spot;
        if (!parse_spot(text, spot) || (spot.hidden && id == touch_setting(TouchPart::Menu))) return false;
        put_value(s, id, spot_number(spot));
    } else if (id < SettingId::ButtonFirst) {
        Key key{};
        if (!find_key(text, key) || (key != Key::None && !key_can_be_bound(key))) return false;
        put_value(s, id, static_cast<double>(key));
    } else {
        PadSlot button{};
        if (!find_button(text, button)) return false;
        put_value(s, id, static_cast<double>(button));
    }
    return true;
}

std::string setting_text(const Settings& s, SettingId id) {
    if (id >= SettingId::Count) return {};
    const double value = get_value(s, id);
    if (field(id).get) return field(id).number.text(static_cast<int>(value));
    if (id < SettingId::KeyFirst) return spot_text(spot_of(value));
    if (id < SettingId::ButtonFirst) return key_name(static_cast<Key>(static_cast<int>(value)));
    return button_key(static_cast<PadSlot>(static_cast<int>(value)));
}

void adjust_setting(Settings& s, SettingId id, int direction) {
    if (id < SettingId::Count && field(id).put)
        field(id).put(s, field(id).number.next(field(id).get(s), direction));
}

void copy_setting(Settings& dst, const Settings& src, SettingId id) {
    if (id < SettingId::Count) put_value(dst, id, get_value(src, id));
}

bool same_setting(const Settings& a, const Settings& b, SettingId id) { return get_value(a, id) == get_value(b, id); }

// ---- JSON ---------------------------------------------------------------------------------------

namespace {

// The defaults of 0.1.1 that have changed since.
constexpr std::pair<SettingId, const char*> kOldDefaults[] = {
    {SettingId::Backdrop, "black"},
    {SettingId::PixelAspect, "crt"},
    {SettingId::RunAhead, "false"},            // before 0.1.2 was released
    {SettingId::ResponsiveControls, "false"},   // the same
};

// Version 1 gave each button an action. What is not one of its defaults was chosen by the player.
struct OldButton {
    const char* key;
    PadSlot slot;
    std::string_view first;
};
constexpr OldButton kOldButtons[] = {
    {"pad_south", PadSlot::South, "jump"},          {"pad_east", PadSlot::East, "fire"},
    {"pad_west", PadSlot::West, "fire"},            {"pad_north", PadSlot::North, "look"},
    {"pad_back", PadSlot::Back, "escape"},          {"pad_start", PadSlot::Start, "pause"},
    {"pad_left_stick", PadSlot::LeftStick, "none"}, {"pad_right_stick", PadSlot::RightStick, "none"},
    {"pad_left_shoulder", PadSlot::LeftShoulder, "enter"}, {"pad_right_shoulder", PadSlot::RightShoulder, "look"},
    {"pad_left_trigger", PadSlot::LeftTrigger, "none"},    {"pad_right_trigger", PadSlot::RightTrigger, "fire"},
};
constexpr std::pair<std::string_view, Action> kOldActions[] = {
    {"jump", Action::Jump}, {"fire", Action::Strike}, {"enter", Action::Strike}, {"look", Action::Look}, {"pause", Action::Pause},
};

// Version 1 wrote every setting as soon as one was changed. A value that was the default then
// counts as never touched.
void read_version_1(SettingsDocument& doc, const Settings& defaults) {
    const auto forget = [&](SettingId id) {
        copy_setting(doc.values, defaults, id);
        doc.stored[static_cast<std::size_t>(id)] = false;
    };
    for (std::size_t i = 0; i < kSettingCount; ++i)
        if (const auto id = static_cast<SettingId>(i); same_setting(doc.values, defaults, id)) forget(id);
    for (const auto& [id, text] : kOldDefaults)
        if (setting_text(doc.values, id) == text) forget(id);
    bool buttons = false;
    for (const OldButton& b : kOldButtons) {
        const auto m = std::find_if(doc.unknown.begin(), doc.unknown.end(), [&](const UnknownMember& u) { return u.key == b.key; });
        if (m == doc.unknown.end()) continue;
        const std::string value = m->raw_value.size() >= 2 ? m->raw_value.substr(1, m->raw_value.size() - 2) : "";
        doc.unknown.erase(m);
        if (value == b.first) continue;
        for (const auto& [name, action] : kOldActions)
            if (value == name) buttons = bind_button(doc.values, action, 0, b.slot) || buttons;
    }
    for (std::size_t i = 0; buttons && i < kButtonActions * kBindings; ++i)
        doc.stored[static_cast<std::size_t>(SettingId::ButtonFirst) + i] = true;
}

}  // namespace

bool parse_settings(std::string_view text, const Settings& defaults, SettingsDocument& doc,
                    std::vector<std::string>& warnings) {
    return def::parse_settings_document<SettingsDocument, SettingId>(text, defaults, doc, warnings,
        kSettingsVersion, kFields, [](auto& doc, const auto& member) {
            if (member.key != "integer_scaling" || member.kind != def::JsonKind::boolean) return false;
            doc.values.frame_scale = member.scalar() == "true" ? def::FrameScale::integer : def::FrameScale::fit;
            doc.stored[static_cast<std::size_t>(SettingId::ScaleMode)] = true;
            return true;
        }, [](auto& doc, const auto& base, double version) { if (version < 2) read_version_1(doc, base); });
}

std::string serialize_settings(const SettingsDocument& doc) {
    return def::serialize_settings_document<SettingId>(doc, kSettingsVersion, kFields);
}

LoadResult load_settings(const std::filesystem::path& path, const Settings& defaults, SettingsDocument& doc,
                         std::vector<std::string>& warnings) {
    return def::load_settings_document(path, defaults, doc, warnings);
}

bool save_settings(const std::filesystem::path& path, const SettingsDocument& doc, std::string& error) {
    return def::SettingsFile(path, def::kSettingsMaxBytes).save(
        [&] { return serialize_settings(doc); }, error) == def::SettingsSave::saved;
}

}  // namespace pre2::app
