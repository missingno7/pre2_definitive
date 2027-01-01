#include "app/host.hpp"
#include <definitive/key_names.hpp>

namespace pre2::app {
namespace {
using def::sdl::MenuField;
using def::sdl::Standard;
constexpr std::array<std::string_view, MenuBindings::count> action_ids{
    "left", "right", "down", "jump", "strike", "strike_up", "look", "pause_game", "menu"};
// Keep the thumb cluster: upward strike, jump, bash and LOOK occupy separate positions.
def::sdl::TouchControl control(TouchPart part, std::string_view id, std::string_view label) {
    return {id, label, part == TouchPart::Stick, kPartRadius[unsigned(part)] * 2, def::TouchShape::round,
            part == TouchPart::Stick, default_touch_spot(part)};
}
const std::array touch_controls{
    control(TouchPart::Jump, "jump", "Jump"), control(TouchPart::Bash, "bash", "Bash"),
    control(TouchPart::BashUp, "bash_up", "Bash up"), control(TouchPart::Look, "look", "Look"),
    control(TouchPart::Pause, "pause", "Pause"), control(TouchPart::Menu, def::sdl::menu_control, "Menu"),
    control(TouchPart::Stick, "stick", "Stick")};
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
constexpr const char* kAudioModes[] = {"original", "enhanced"};
constexpr const char* kSimulations[] = {"classic", "widescreen"};


int hud_index(render::HudLayout h) {
    for (int i = 0; i < static_cast<int>(std::size(kHudValues)); ++i)
        if (kHudValues[i] == h) return i;
    return 0;
}

using def::sdl::standard_field;
constexpr std::array fields{
    MenuField<Settings>{Standard::custom, choice<&Settings::mode>("mode", "Mode", kModes, "Widescreen shows more of the level.")},
    MenuField<Settings>{Standard::custom, choice<&Settings::aspect>("aspect", "Aspect ratio", kAspects, "Choose Window to follow resizing.")},
    standard_field<Standard::interpolation, &Settings::interpolate, Settings>(),
    MenuField<Settings>{Standard::custom, Field::member<&Settings::modern_camera>("modern_camera", "Modern camera", {Def::toggle}, "Look ahead in the direction you move.")},
    MenuField<Settings>{Standard::custom, Field::member<&Settings::smooth_transitions>("smooth_transitions", "Smooth transitions", {Def::toggle}, "Animate wipes between game frames.")},
    MenuField<Settings>{Standard::custom, Field::member<&Settings::smooth_fades>("smooth_fades", "Smooth palette fades", {Def::toggle}, "Blend colours between fade steps.")},
    MenuField<Settings>{Standard::custom, Field::member<&Settings::run_ahead>("run_ahead", "Run-ahead", {Def::toggle}, "Removes one frame of smoothing delay.")},
    MenuField<Settings>{Standard::custom, {"hud", "HUD layout", Def::choices_of(kHuds),
     [](const Settings& s) { return hud_index(s.hud); },
     [](Settings& s, int i) { s.hud = kHudValues[i]; }, "Move or hide the status bar."}},
    MenuField<Settings>{Standard::custom, choice<&Settings::backdrop>("backdrop", "Side borders", kBackdrops, "Fill the sides of narrow backgrounds.")},
    standard_field<Standard::fullscreen, &Settings::fullscreen, Settings>(),
    MenuField<Settings>{Standard::custom, Field::member<&Settings::window_scale>("window_scale", "Window scale", {Def::integer, 1, 6}, "")},
    standard_field<Standard::vsync, &Settings::vsync, Settings>(),
    standard_field<Standard::frame_cap, &Settings::frame_cap, Settings>(),
    standard_field<Standard::scale, &Settings::frame_scale, Settings>(),
    standard_field<Standard::filter, &Settings::filter, Settings>(),
    standard_field<Standard::pack_artwork, &Settings::hd_tiles, Settings>(),
    standard_field<Standard::pixel_shape, &Settings::pixel_aspect, Settings>(),
    standard_field<Standard::volume, &Settings::volume, Settings>(),
    standard_field<Standard::mute, &Settings::mute, Settings>(),
    MenuField<Settings>{Standard::custom, choice<&Settings::audio>("audio", "Audio", kAudioModes, "Enhanced unlocks separate volumes."), def::sdl::SettingsPage::sound},
    standard_field<Standard::touch_controls, &Settings::touch, Settings>(),
    standard_field<Standard::music, &Settings::music_volume, Settings>(),
    standard_field<Standard::effects, &Settings::effects_volume, Settings>(),
    standard_field<Standard::directional_sound, &Settings::spatial_effects, Settings>(),
    MenuField<Settings>{Standard::custom, choice<&Settings::simulation>("simulation", "Simulation", kSimulations, "Applies when the next level starts.")},
    MenuField<Settings>{Standard::custom, Field::member<&Settings::responsive_controls>("responsive_controls", "Responsive controls", {Def::toggle}, "Keeps taps between input checks.")},
    MenuField<Settings>{Standard::custom, Field::member<&Settings::skip_intro>("skip_intro", "Allow intro skip", {Def::toggle}, "After restart, Fire skips logos.")},
    MenuField<Settings>{Standard::custom, Field::member<&Settings::stick_jumps>("stick_jumps", "Jump with stick", {Def::toggle}, "Turn off to aim up without jumping.")},
    MenuField<Settings>{Standard::custom, Field::member<&Settings::look_always>(
        "look_always", "Always show LOOK", {Def::toggle}, "Keep LOOK visible when unavailable.")},
};
constexpr std::array pad_codes{SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST,
    SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_LEFT_STICK,
    SDL_GAMEPAD_BUTTON_RIGHT_STICK, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
    SDL_GamepadButton(SDL_GAMEPAD_BUTTON_COUNT), SDL_GamepadButton(SDL_GAMEPAD_BUTTON_COUNT + 1)};

SDL_Scancode scancode(Key key) {
    const auto* name = def::keyboard::by_pc(key_index(key));
    return name ? SDL_Scancode(name->usage) : SDL_SCANCODE_UNKNOWN;
}
Key native_key(SDL_Scancode scan) {
    const auto* name = def::keyboard::by_usage(scan);
    return name ? Key(name->pc_make) : Key::None;
}
SDL_GamepadButton sdl_button(PadSlot slot) {
    return slot == PadSlot::Count ? SDL_GAMEPAD_BUTTON_INVALID : pad_codes[unsigned(slot)];
}
PadSlot native_button(SDL_GamepadButton button) {
    return PadSlot(std::ranges::find(pad_codes, button) - pad_codes.begin());
}
} // namespace

bool Host::reserved(SDL_Scancode key) {
    return key == SDL_SCANCODE_AC_BACK || key == SDL_SCANCODE_F11 || !key_can_be_bound(native_key(key));
}
bool Host::reserved(SDL_GamepadButton button) {
    return native_button(button) == PadSlot::Count;
}

std::span<const MenuField<Settings>> settings_items() { return fields; }

Configuration configuration(std::filesystem::path file, Settings defaults) {
    return {std::move(file), defaults, fields, MenuBindings{}, touch_controls, 60};
}

def::sdl::ActionBinding MenuBindings::binding(std::size_t i) const {
    const auto a = Action(i);
    return {action_label(a), scancode(bound_key(*settings, a, 0)), scancode(bound_key(*settings, a, 1)),
            sdl_button(bound_button(*settings, a, 0)), sdl_button(bound_button(*settings, a, 1)),
            action_ids[i], has_key(a), has_button(a)};
}
std::string MenuBindings::label(std::size_t i, bool pad, unsigned slot) const {
    return pad ? button_name(bound_button(*settings, Action(i), slot), pad_style)
               : key_label(bound_key(*settings, Action(i), slot), key_chars);
}
bool MenuBindings::bind(std::size_t i, std::size_t slot, SDL_Scancode key) {
    const auto native = native_key(key);
    return native != Key::None && bind_key(*settings, Action(i), slot, native);
}
bool MenuBindings::bind(std::size_t i, std::size_t slot, SDL_GamepadButton button) {
    const auto native = native_button(button);
    return native != PadSlot::Count && bind_button(*settings, Action(i), slot, native);
}
bool MenuBindings::load_bindings(std::span<const def::sdl::ActionBinding> rows) {
    auto next = *settings;
    for (const auto& b : rows) {
        const auto i = std::ranges::find(action_ids, b.id) - action_ids.begin();
        const auto a = Action(i);
        if (has_key(a)) {
            const auto one = native_key(b.key), two = native_key(b.alternate);
            if ((b.key != SDL_SCANCODE_UNKNOWN && one == Key::None) ||
                (b.alternate != SDL_SCANCODE_UNKNOWN && two == Key::None)) return false;
            next.keys[i] = {one, two};
        }
        if (has_button(a)) {
            const auto one = native_button(b.button), two = native_button(b.alternate_button);
            if ((b.button != SDL_GAMEPAD_BUTTON_INVALID && one == PadSlot::Count) ||
                (b.alternate_button != SDL_GAMEPAD_BUTTON_INVALID && two == PadSlot::Count)) return false;
            if (a == Action::Menu && one == PadSlot::Count && two == PadSlot::Count) return false;
            next.buttons[i - unsigned(Action::Jump)] = {one, two};
        }
    }
    settings->keys = next.keys;
    settings->buttons = next.buttons;
    return true;
}
std::optional<SDL_GamepadButton> MenuBindings::axis_button(const SDL_GamepadAxisEvent& e) {
    if (e.axis != SDL_GAMEPAD_AXIS_LEFT_TRIGGER && e.axis != SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) return {};
    const auto i = e.axis - SDL_GAMEPAD_AXIS_LEFT_TRIGGER;
    auto& owner = trigger_owners_[i];
    if (e.value <= 9000 && owner == e.which) owner = 0;
    if (e.value < 16000 || owner) return {};
    owner = e.which;
    return SDL_GamepadButton(SDL_GAMEPAD_BUTTON_COUNT + i);
}

} // namespace pre2::app
