#pragma once
#include "app/host.hpp"
#include <definitive/key_names.hpp>

namespace pre2::app::test {
inline void key(Host& host, Key key, bool down, bool repeat = false) {
    SDL_Event e{};
    e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    if (const auto* name = def::keyboard::by_pc(key_index(key))) e.key.scancode = SDL_Scancode(name->usage);
    e.key.repeat = repeat;
    e.key.down = down;
    if (!host.menu_event(e)) host.key(key, down);
}
inline void pad(Host& host, PadInput key, bool down, PadStyle style = PadStyle::Xbox, unsigned device = 0) {
    constexpr std::array buttons{SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN,
        SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
        SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST,
        SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_START,
        SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,
        SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_GUIDE};
    SDL_Event e{};
    if ((key >= PadInput::StickUp && key <= PadInput::StickRight) ||
        key == PadInput::LeftTrigger || key == PadInput::RightTrigger) {
        e.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
        e.gaxis.which = device + 1;
        switch (key) {
        case PadInput::LeftTrigger: e.gaxis.axis = SDL_GAMEPAD_AXIS_LEFT_TRIGGER; break;
        case PadInput::RightTrigger: e.gaxis.axis = SDL_GAMEPAD_AXIS_RIGHT_TRIGGER; break;
        case PadInput::StickLeft: case PadInput::StickRight: e.gaxis.axis = SDL_GAMEPAD_AXIS_LEFTX; break;
        default: e.gaxis.axis = SDL_GAMEPAD_AXIS_LEFTY; break;
        }
        e.gaxis.value = !down ? 0 : key == PadInput::StickLeft || key == PadInput::StickUp ? -28000 : 28000;
    } else {
        const auto i = unsigned(key >= PadInput::South ? unsigned(key) - 4 : unsigned(key));
        e.type = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
        e.gbutton.button = Uint8(buttons[i == unsigned(PadInput::Guide) - 4 ? buttons.size() - 1 : i]);
        e.gbutton.which = device + 1;
        e.gbutton.down = down;
    }
    if (!host.menu_event(e, {}, style)) host.pad(key, down, style, device);
}
inline void pointer(Host& host, PointerInput pointer, int w = 960, int h = 720) {
    SDL_Event e{};
    if (pointer.finger) {
        constexpr std::array types{SDL_EVENT_FINGER_DOWN, SDL_EVENT_FINGER_MOTION,
                                   SDL_EVENT_FINGER_UP, SDL_EVENT_FINGER_CANCELED};
        e.type = types[unsigned(pointer.phase)];
    } else {
        e.type = pointer.phase == def::PointerPhase::down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    }
    auto normalized = pointer;
    normalized.x /= w; normalized.y /= h;
    if (!pointer.finger) normalized.id = SDL_BUTTON_LEFT;
    if (!host.menu_event(e, normalized)) host.pointer(pointer);
}
inline bool sheet(const Host& host, Host::Menu::Sheet wanted) { return host.system_menu().sheet() == wanted; }
} // namespace pre2::app::test
