#pragma once
#include "app/controls.hpp"
#include <definitive/sdl_configuration.hpp>

namespace pre2::app {

struct MenuBindings {
    static constexpr auto count = static_cast<std::size_t>(Action::Count);
    static constexpr std::int64_t capture_ns = 6'000'000'000;
    Settings* settings{};
    PadStyle pad_style = PadStyle::Xbox;
    KeyChars key_chars{};
    void use_values(Settings& values) { settings = &values; }
    def::sdl::ActionBinding binding(std::size_t i) const;
    std::string label(std::size_t i, bool pad, unsigned slot) const;
    bool bind(std::size_t i, std::size_t slot, SDL_Scancode key);
    bool bind(std::size_t i, std::size_t slot, SDL_GamepadButton button);
    void unbind_key(std::size_t i, std::size_t slot) { bind_key(*settings, Action(i), slot, Key::None); }
    void unbind_button(std::size_t i, std::size_t slot) { bind_button(*settings, Action(i), slot, PadSlot::Count); }
    void reset_keys() { settings->keys = Settings{}.keys; }
    void reset_buttons() { settings->buttons = Settings{}.buttons; }
    bool load_bindings(std::span<const def::sdl::ActionBinding> rows);
    std::optional<SDL_GamepadButton> axis_button(const SDL_GamepadAxisEvent& e);
    void release_pad(SDL_JoystickID device) {
        std::ranges::replace(trigger_owners_, device, SDL_JoystickID{});
    }
    void release_triggers() { trigger_owners_ = {}; }
private:
    std::array<SDL_JoystickID, 2> trigger_owners_{};
};

using Configuration = def::sdl::Configuration<Settings, MenuBindings>;
Configuration configuration(std::filesystem::path file, Settings defaults);
std::span<const def::sdl::MenuField<Settings>> settings_items();
} // namespace pre2::app
