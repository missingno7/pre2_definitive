#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <string>

#include "platform/platform_impl.hpp"

// Input: keyboard (physical position -> set-1 key identity), gamepads as they are, pointers, and the
// window events that matter to the game.

namespace pre2::platform {

// Physical key -> identity. The values are the PC set-1 make codes; E0-prefixed keys take the
// identity of their unprefixed twin (docs/specification/input.md section 2).
Key key_from_scancode(SDL_Scancode sc) {
    switch (sc) {
        case SDL_SCANCODE_ESCAPE: return Key::Esc;
        case SDL_SCANCODE_1: return Key::N1;
        case SDL_SCANCODE_2: return Key::N2;
        case SDL_SCANCODE_3: return Key::N3;
        case SDL_SCANCODE_4: return Key::N4;
        case SDL_SCANCODE_5: return Key::N5;
        case SDL_SCANCODE_6: return Key::N6;
        case SDL_SCANCODE_7: return Key::N7;
        case SDL_SCANCODE_8: return Key::N8;
        case SDL_SCANCODE_9: return Key::N9;
        case SDL_SCANCODE_0: return Key::N0;
        case SDL_SCANCODE_MINUS: return Key::Minus;
        case SDL_SCANCODE_EQUALS: return Key::Equals;
        case SDL_SCANCODE_BACKSPACE: return Key::Backspace;
        case SDL_SCANCODE_TAB: return Key::Tab;
        case SDL_SCANCODE_Q: return Key::Q;
        case SDL_SCANCODE_W: return Key::W;
        case SDL_SCANCODE_E: return Key::E;
        case SDL_SCANCODE_R: return Key::R;
        case SDL_SCANCODE_T: return Key::T;
        case SDL_SCANCODE_Y: return Key::Y;
        case SDL_SCANCODE_U: return Key::U;
        case SDL_SCANCODE_I: return Key::I;
        case SDL_SCANCODE_O: return Key::O;
        case SDL_SCANCODE_P: return Key::P;
        case SDL_SCANCODE_LEFTBRACKET: return Key::LeftBracket;
        case SDL_SCANCODE_RIGHTBRACKET: return Key::RightBracket;
        case SDL_SCANCODE_RETURN: return Key::Enter;
        case SDL_SCANCODE_KP_ENTER: return Key::Enter;
        case SDL_SCANCODE_LCTRL: return Key::Ctrl;
        case SDL_SCANCODE_RCTRL: return Key::Ctrl;
        case SDL_SCANCODE_A: return Key::A;
        case SDL_SCANCODE_S: return Key::S;
        case SDL_SCANCODE_D: return Key::D;
        case SDL_SCANCODE_F: return Key::F;
        case SDL_SCANCODE_G: return Key::G;
        case SDL_SCANCODE_H: return Key::H;
        case SDL_SCANCODE_J: return Key::J;
        case SDL_SCANCODE_K: return Key::K;
        case SDL_SCANCODE_L: return Key::L;
        case SDL_SCANCODE_SEMICOLON: return Key::Semicolon;
        case SDL_SCANCODE_APOSTROPHE: return Key::Apostrophe;
        case SDL_SCANCODE_GRAVE: return Key::Grave;
        case SDL_SCANCODE_LSHIFT: return Key::LeftShift;
        case SDL_SCANCODE_BACKSLASH: return Key::Backslash;
        case SDL_SCANCODE_Z: return Key::Z;
        case SDL_SCANCODE_X: return Key::X;
        case SDL_SCANCODE_C: return Key::C;
        case SDL_SCANCODE_V: return Key::V;
        case SDL_SCANCODE_B: return Key::B;
        case SDL_SCANCODE_N: return Key::N;
        case SDL_SCANCODE_M: return Key::M;
        case SDL_SCANCODE_COMMA: return Key::Comma;
        case SDL_SCANCODE_PERIOD: return Key::Period;
        case SDL_SCANCODE_SLASH: return Key::Slash;
        case SDL_SCANCODE_KP_DIVIDE: return Key::Slash;   // grey "/" is E0 35
        case SDL_SCANCODE_RSHIFT: return Key::RightShift;
        case SDL_SCANCODE_KP_MULTIPLY: return Key::PadMultiply;
        case SDL_SCANCODE_LALT: return Key::Alt;
        case SDL_SCANCODE_RALT: return Key::Alt;
        case SDL_SCANCODE_SPACE: return Key::Space;
        case SDL_SCANCODE_CAPSLOCK: return Key::CapsLock;
        case SDL_SCANCODE_F1: return Key::F1;
        case SDL_SCANCODE_F2: return Key::F2;
        case SDL_SCANCODE_F3: return Key::F3;
        case SDL_SCANCODE_F4: return Key::F4;
        case SDL_SCANCODE_F5: return Key::F5;
        case SDL_SCANCODE_F6: return Key::F6;
        case SDL_SCANCODE_F7: return Key::F7;
        case SDL_SCANCODE_F8: return Key::F8;
        case SDL_SCANCODE_F9: return Key::F9;
        case SDL_SCANCODE_F10: return Key::F10;
        case SDL_SCANCODE_NUMLOCKCLEAR: return Key::NumLock;
        case SDL_SCANCODE_SCROLLLOCK: return Key::ScrollLock;
        case SDL_SCANCODE_KP_7: case SDL_SCANCODE_HOME: return Key::Home;
        case SDL_SCANCODE_KP_8: case SDL_SCANCODE_UP: return Key::Up;
        case SDL_SCANCODE_KP_9: case SDL_SCANCODE_PAGEUP: return Key::PageUp;
        case SDL_SCANCODE_KP_MINUS: return Key::PadMinus;
        case SDL_SCANCODE_KP_4: case SDL_SCANCODE_LEFT: return Key::Left;
        case SDL_SCANCODE_KP_5: return Key::Pad5;
        case SDL_SCANCODE_KP_6: case SDL_SCANCODE_RIGHT: return Key::Right;
        case SDL_SCANCODE_KP_PLUS: return Key::PadPlus;
        case SDL_SCANCODE_KP_1: case SDL_SCANCODE_END: return Key::End;
        case SDL_SCANCODE_KP_2: case SDL_SCANCODE_DOWN: return Key::Down;
        case SDL_SCANCODE_KP_3: case SDL_SCANCODE_PAGEDOWN: return Key::PageDown;
        case SDL_SCANCODE_KP_0: case SDL_SCANCODE_INSERT: return Key::Insert;
        case SDL_SCANCODE_KP_PERIOD: case SDL_SCANCODE_DELETE: return Key::Delete;
        case SDL_SCANCODE_NONUSBACKSLASH: return Key::IsoBackslash;
        case SDL_SCANCODE_F11: return Key::F11;
        case SDL_SCANCODE_F12: return Key::F12;
        default: return Key::None;
    }
}

namespace {

PadButton pad_button_from_sdl(SDL_GamepadButton b, bool& ok) {
    ok = true;
    switch (b) {
        case SDL_GAMEPAD_BUTTON_SOUTH: return PadButton::South;
        case SDL_GAMEPAD_BUTTON_EAST: return PadButton::East;
        case SDL_GAMEPAD_BUTTON_WEST: return PadButton::West;
        case SDL_GAMEPAD_BUTTON_NORTH: return PadButton::North;
        case SDL_GAMEPAD_BUTTON_BACK: return PadButton::Back;
        case SDL_GAMEPAD_BUTTON_GUIDE: return PadButton::Guide;
        case SDL_GAMEPAD_BUTTON_START: return PadButton::Start;
        case SDL_GAMEPAD_BUTTON_LEFT_STICK: return PadButton::LeftStick;
        case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return PadButton::RightStick;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return PadButton::LeftShoulder;
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return PadButton::RightShoulder;
        default: ok = false; return PadButton::Count;
    }
}

// Fractions of the full way.
constexpr int kStickPress = 16384, kStickRelease = 11469;      // 0.50, 0.35
constexpr int kTriggerPress = 16384, kTriggerRelease = 11000;

PadLabels labels_of(SDL_Gamepad* pad) {
#if defined(__vita__)
    (void)pad;
    return PadLabels::PlayStation;
#elif defined(__SWITCH__)
    (void)pad;
    return PadLabels::Nintendo;
#else
    switch (SDL_GetGamepadType(pad)) {
        case SDL_GAMEPAD_TYPE_PS3:
        case SDL_GAMEPAD_TYPE_PS4:
        case SDL_GAMEPAD_TYPE_PS5: return PadLabels::PlayStation;
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return PadLabels::Nintendo;
        default: return PadLabels::Xbox;
    }
#endif
}

}  // namespace

// ---------------------------------------------------------------- sources -> key events

void Platform::Impl::press(int source, Key key, bool repeat) {
    if (key == Key::None || sink == nullptr) return;
    u8& held = source_key[static_cast<std::size_t>(source)];
    if (held != 0) {
        // Same source again: typematic repeat (keyboard) or nothing.
        if (repeat && cfg.forward_key_repeat) sink->keys.push_back({static_cast<Key>(held), true});
        return;
    }
    held = static_cast<u8>(key);
    if (holders[key_index(key)]++ == 0) sink->keys.push_back({key, true});
}

void Platform::Impl::release(int source) {
    u8& held = source_key[static_cast<std::size_t>(source)];
    if (held == 0) return;
    const Key key = static_cast<Key>(held);
    held = 0;
    if (--holders[key_index(key)] == 0 && sink != nullptr) sink->keys.push_back({key, false});
}

void Platform::Impl::release_all() {
    for (int i = 0; i < SDL_SCANCODE_COUNT; ++i) release(i);
    for (int slot = 0; slot < kMaxPads; ++slot)
        for (int c = 0; c < kPadControls; ++c) pad_control(slot, c, false);
    kb_down.fill(false);
    kb_consumed.fill(false);
}

// ---------------------------------------------------------------------------- keyboard

void Platform::Impl::handle_key(const SDL_KeyboardEvent& e) {
    const auto sc = static_cast<int>(e.scancode);
    if (sc <= 0 || sc >= SDL_SCANCODE_COUNT) return;
    const auto i = static_cast<std::size_t>(sc);
    if (!e.down) {
        kb_down[i] = false;
        kb_consumed[i] = false;
        release(sc);   // a no-op for keys the platform consumed
        return;
    }
    const bool was_down = kb_down[i];
    kb_down[i] = true;
    if (kb_consumed[i]) return;   // typematic repeat of a key the platform took
    if (cfg.fullscreen_hotkeys) {
        const bool alt = kb_down[SDL_SCANCODE_LALT] || kb_down[SDL_SCANCODE_RALT];
        const bool enter = e.scancode == SDL_SCANCODE_RETURN || e.scancode == SDL_SCANCODE_KP_ENTER;
        if ((cfg.f11_fullscreen && e.scancode == SDL_SCANCODE_F11) || (alt && enter)) {
            if (!was_down) set_fullscreen(!fullscreen);
            kb_consumed[i] = true;   // neither the press nor its release reaches the game
            return;
        }
    }
    press(sc, key_from_scancode(e.scancode), e.repeat);
}

// ---------------------------------------------------------------------------- gamepads

int Platform::Impl::pad_slot(SDL_JoystickID id) const {
    for (int i = 0; i < kMaxPads; ++i) {
        if (pads[static_cast<std::size_t>(i)].handle != nullptr && pads[static_cast<std::size_t>(i)].id == id) return i;
    }
    return -1;
}

void Platform::Impl::open_pad(SDL_JoystickID id) {
    if (!gamepad_inited || pad_slot(id) >= 0) return;
    for (int i = 0; i < kMaxPads; ++i) {
        Pad& p = pads[static_cast<std::size_t>(i)];
        if (p.handle != nullptr) continue;
        p.handle = SDL_OpenGamepad(id);
        if (p.handle == nullptr) {
            SDL_Log("gamepad %u: %s", static_cast<unsigned>(id), SDL_GetError());
            SDL_ClearError();
            return;
        }
        p.id = id;
        p.labels = labels_of(p.handle);
        p.stick_x = p.stick_y = 0;
        const char* name = SDL_GetGamepadName(p.handle);
        SDL_Log("gamepad %d: %s", i, name != nullptr ? name : "?");
        return;
    }
}

void Platform::Impl::close_pad(SDL_JoystickID id) {
    const int slot = pad_slot(id);
    if (slot < 0) return;
    for (int c = 0; c < kPadControls; ++c) pad_control(slot, c, false);
    if (sink != nullptr) sink->pad_removed = true;
    Pad& p = pads[static_cast<std::size_t>(slot)];
    SDL_CloseGamepad(p.handle);
    p = {};
}

void Platform::Impl::pad_control(int slot, int control, bool down) {
    if (slot < 0 || slot >= kMaxPads) return;
    Pad& p = pads[static_cast<std::size_t>(slot)];
    bool& held = p.down[static_cast<std::size_t>(control)];
    if (held == down) return;
    held = down;
    if (sink == nullptr) return;
    PadEvent ev;
    ev.pad = static_cast<u8>(slot);
    ev.down = down;
    ev.labels = p.labels;
    if (control < kButtonBase) {
        ev.is_direction = true;
        ev.stick = control >= kStickUp;
        ev.direction = static_cast<PadDirection>(control % 4);   // up, down, left, right
    } else {
        ev.button = static_cast<PadButton>(control - kButtonBase);
    }
    sink->pads.push_back(ev);
}

void Platform::Impl::pad_button(int slot, SDL_GamepadButton b, bool down) {
    switch (b) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP: pad_control(slot, kDpadUp, down); return;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: pad_control(slot, kDpadDown, down); return;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: pad_control(slot, kDpadLeft, down); return;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: pad_control(slot, kDpadRight, down); return;
        default: break;
    }
    bool ok = false;
    const PadButton pb = pad_button_from_sdl(b, ok);
    if (ok) pad_control(slot, kButtonBase + static_cast<int>(pb), down);
}

void Platform::Impl::pad_stick_update(int slot) {
    const Pad& p = pads[static_cast<std::size_t>(slot)];
    const auto dir = [&](int control, int v) {
        if (v >= kStickPress) pad_control(slot, control, true);
        else if (v < kStickRelease) pad_control(slot, control, false);
    };
    const int x = p.stick_x, y = p.stick_y;
    dir(kStickLeft, -x);
    dir(kStickRight, x);
    dir(kStickUp, -y);     // SDL: up is negative
    dir(kStickDown, y);
}

void Platform::Impl::pad_axis(int slot, SDL_GamepadAxis a, int value) {
    if (slot < 0 || slot >= kMaxPads) return;
    Pad& p = pads[static_cast<std::size_t>(slot)];
    switch (a) {
        case SDL_GAMEPAD_AXIS_LEFTX: p.stick_x = value; pad_stick_update(slot); break;
        case SDL_GAMEPAD_AXIS_LEFTY: p.stick_y = value; pad_stick_update(slot); break;
        case SDL_GAMEPAD_AXIS_LEFT_TRIGGER:
        case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER: {
            const int control = kButtonBase + static_cast<int>(a == SDL_GAMEPAD_AXIS_LEFT_TRIGGER
                                                                   ? PadButton::LeftTrigger
                                                                   : PadButton::RightTrigger);
            if (value >= kTriggerPress) pad_control(slot, control, true);
            else if (value < kTriggerRelease) pad_control(slot, control, false);
            break;
        }
        default: break;
    }
}

// ------------------------------------------------------------------------------ events

void Platform::Impl::push_window(WindowEvent::Kind k, int w, int h, bool fs) {
    WindowEvent ev;
    ev.kind = k;
    ev.width = w;
    ev.height = h;
    ev.fullscreen = fs;
    sink->window.push_back(ev);
}

void Platform::Impl::dispatch(const SDL_Event& e) {
    switch (e.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_TERMINATING:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            sink->quit = true;
            break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
            if (e.key.scancode == SDL_SCANCODE_AC_BACK) {
                if (e.key.down && !e.key.repeat) sink->back = true;
                break;
            }
            handle_key(e.key);
            break;
        case SDL_EVENT_GAMEPAD_ADDED:
            open_pad(e.gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            close_pad(e.gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
            pad_button(pad_slot(e.gbutton.which), static_cast<SDL_GamepadButton>(e.gbutton.button), e.gbutton.down);
            break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            pad_axis(pad_slot(e.gaxis.which), static_cast<SDL_GamepadAxis>(e.gaxis.axis), e.gaxis.value);
            break;

        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            push_window(WindowEvent::Kind::Resized, e.window.data1, e.window.data2);
            break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            push_window(WindowEvent::Kind::FocusGained);
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            release_all();   // a key released while another window had focus would stay stuck
            push_window(WindowEvent::Kind::FocusLost);
            break;
        case SDL_EVENT_WINDOW_MINIMIZED:
            push_window(WindowEvent::Kind::Minimized);
            break;
        case SDL_EVENT_WINDOW_RESTORED:
            push_window(WindowEvent::Kind::Restored);
            break;
        case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
            fullscreen = true;
            push_window(WindowEvent::Kind::FullscreenChanged, 0, 0, true);
            break;
        case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
            fullscreen = false;
            push_window(WindowEvent::Kind::FullscreenChanged, 0, 0, false);
            break;
        case SDL_EVENT_WILL_ENTER_BACKGROUND:
            release_all();
            push_window(WindowEvent::Kind::Suspended);
            break;
        case SDL_EVENT_DID_ENTER_FOREGROUND:
            push_window(WindowEvent::Kind::Resumed);
            break;
        case SDL_EVENT_RENDER_DEVICE_RESET:
        case SDL_EVENT_RENDER_TARGETS_RESET:
            // Textures may be gone: the next present() recreates (and refills) its texture.
            if (texture != nullptr) {
                SDL_DestroyTexture(texture);
                texture = nullptr;
            }
            if (ui_texture != nullptr) {
                SDL_DestroyTexture(ui_texture);
                ui_texture = nullptr;
                ui_w = ui_h = 0;
            }
            push_window(WindowEvent::Kind::GraphicsReset);
            break;

        // Pointer hook (see PointerEvent). Positions normalised to the window.
        case SDL_EVENT_MOUSE_MOTION:
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: {
            if (e.motion.which == SDL_TOUCH_MOUSEID) break;
            int w = 0, h = 0;
            SDL_GetWindowSize(window, &w, &h);
            if (w <= 0 || h <= 0) break;
            PointerEvent p;
            p.device = PointerEvent::Device::Mouse;
            if (e.type == SDL_EVENT_MOUSE_MOTION) {
                p.phase = PointerEvent::Phase::Move;
                p.x = e.motion.x / static_cast<float>(w);
                p.y = e.motion.y / static_cast<float>(h);
            } else {
                p.phase = e.button.down ? PointerEvent::Phase::Down : PointerEvent::Phase::Up;
                p.id = e.button.button;
                p.x = e.button.x / static_cast<float>(w);
                p.y = e.button.y / static_cast<float>(h);
            }
            sink->pointers.push_back(p);
            break;
        }
        case SDL_EVENT_FINGER_DOWN:
        case SDL_EVENT_FINGER_MOTION:
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED: {
            PointerEvent p;
            p.device = PointerEvent::Device::Finger;
            p.phase = e.type == SDL_EVENT_FINGER_DOWN     ? PointerEvent::Phase::Down
                      : e.type == SDL_EVENT_FINGER_MOTION ? PointerEvent::Phase::Move
                      : e.type == SDL_EVENT_FINGER_UP     ? PointerEvent::Phase::Up
                                                          : PointerEvent::Phase::Cancel;
            p.id = e.tfinger.fingerID;
            p.x = e.tfinger.x;
            p.y = e.tfinger.y;
            sink->pointers.push_back(p);
            break;
        }
        default:
            break;
    }
}

void Platform::poll(InputEvents& out) {
    out.clear();
    Impl& s = *impl_;
    s.sink = &out;
    SDL_Event e;
    while (SDL_PollEvent(&e)) s.dispatch(e);
    s.sink = nullptr;
}

char Platform::key_char(Key key) const {
    if (key == Key::None) return 0;
    // The letters and signs only: the keypad's twins would give theirs.
    for (int sc = SDL_SCANCODE_A; sc <= SDL_SCANCODE_SLASH; ++sc) {
        const auto code = static_cast<SDL_Scancode>(sc);
        if (sc >= SDL_SCANCODE_RETURN && sc <= SDL_SCANCODE_SPACE) continue;
        if (key_from_scancode(code) != key) continue;
        const SDL_Keycode c = SDL_GetKeyFromScancode(code, SDL_KMOD_NONE, false);
        if (c <= ' ' || c >= 0x7F) return 0;
        return static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
    }
    return 0;
}

// -------------------------------------------------------------------------- self test

namespace {
std::string describe(const std::vector<KeyEvent>& keys) {
    std::string r;
    for (const auto& k : keys) {
        r += std::to_string(key_index(k.key));
        r += k.down ? "v " : "^ ";
    }
    return r;
}
}  // namespace

bool Platform::self_test_input(std::string& why) {
    Impl& s = *impl_;
    InputEvents ev;
    const auto key_ev = [&](SDL_Scancode sc, bool down) {
        SDL_Event e{};
        e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        e.key.scancode = sc;
        e.key.down = down;
        e.key.windowID = SDL_GetWindowID(s.window);
        SDL_PushEvent(&e);
    };
    const auto expect = [&](const char* what, std::vector<KeyEvent> want) {
        poll(ev);
        bool same = ev.keys.size() == want.size();
        for (std::size_t i = 0; same && i < want.size(); ++i) {
            same = ev.keys[i].key == want[i].key && ev.keys[i].down == want[i].down;
        }
        if (!same) {
            why = what;
            why += ": got ";
            why += describe(ev.keys);
            return false;
        }
        return true;
    };
    // Keypad 4 and grey Left share an identity: down once, up when both are up.
    key_ev(SDL_SCANCODE_KP_4, true);
    key_ev(SDL_SCANCODE_LEFT, true);
    if (!expect("two left keys down", {{Key::Left, true}})) return false;
    key_ev(SDL_SCANCODE_KP_4, false);
    if (!expect("one left key up", {})) return false;
    key_ev(SDL_SCANCODE_LEFT, false);
    if (!expect("both left keys up", {{Key::Left, false}})) return false;
    // Physical position: the key labelled A on AZERTY is SDL's Q scancode and the game's "up".
    key_ev(SDL_SCANCODE_Q, true);
    key_ev(SDL_SCANCODE_SEMICOLON, true);   // AZERTY M: right
    if (!expect("Q and semicolon", {{Key::Q, true}, {Key::Semicolon, true}})) return false;
    // Focus loss releases what is held.
    {
        SDL_Event e{};
        e.type = SDL_EVENT_WINDOW_FOCUS_LOST;
        e.window.windowID = SDL_GetWindowID(s.window);
        SDL_PushEvent(&e);
    }
    if (!expect("focus lost", {{Key::Q, false}, {Key::Semicolon, false}})) return false;
    // Alt+Enter toggles fullscreen and Enter never reaches the game.
    const bool fs = s.fullscreen;
    key_ev(SDL_SCANCODE_LALT, true);
    key_ev(SDL_SCANCODE_RETURN, true);
    if (!expect("alt+enter", {{Key::Alt, true}})) return false;
    if (s.fullscreen == fs) {
        why = "Alt+Enter did not toggle fullscreen";
        return false;
    }
    key_ev(SDL_SCANCODE_RETURN, false);
    key_ev(SDL_SCANCODE_LALT, false);
    if (!expect("alt+enter release", {{Key::Alt, false}})) return false;
    s.set_fullscreen(fs);
    // Gamepad: every control on its own, once down and once up; the stick holds between its two
    // thresholds, and focus loss releases what is held.
    s.sink = &ev;
    ev.clear();
    s.pad_button(0, SDL_GAMEPAD_BUTTON_DPAD_UP, true);
    s.pad_button(0, SDL_GAMEPAD_BUTTON_SOUTH, true);
    s.pad_axis(0, SDL_GAMEPAD_AXIS_LEFTY, -30000);
    s.pad_axis(0, SDL_GAMEPAD_AXIS_LEFTY, -31000);   // still up: no second press
    s.pad_button(0, SDL_GAMEPAD_BUTTON_DPAD_UP, false);
    s.pad_axis(0, SDL_GAMEPAD_AXIS_LEFTY, -13000);   // between the thresholds: held
    s.pad_axis(0, SDL_GAMEPAD_AXIS_LEFTY, 0);
    s.pad_axis(0, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 20000);
    s.release_all();
    s.sink = nullptr;
    std::string got;
    for (const PadEvent& e : ev.pads) {
        got += e.is_direction ? (e.stick ? "stick" : "dpad") + std::to_string(static_cast<int>(e.direction)) : "button" + std::to_string(static_cast<int>(e.button));
        got += e.down ? "v " : "^ ";
    }
    const std::string want = "dpad0v button0v stick0v dpad0^ stick0^ button" + std::to_string(static_cast<int>(PadButton::RightTrigger)) + "v button0^ button" +
                             std::to_string(static_cast<int>(PadButton::RightTrigger)) + "^ ";
    if (got != want || !ev.keys.empty()) {
        why = "gamepad: got " + got + "wanted " + want;
        return false;
    }
    return self_test_hotplug(why);
}

// Hot-plug with SDL's virtual gamepad: added -> opened, a button is reported, removed -> what it
// held is released.
bool Platform::self_test_hotplug(std::string& why) {
    Impl& s = *impl_;
    if (!s.gamepad_inited) return true;   // no gamepad subsystem here: nothing to plug
    InputEvents ev;
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.name = "pre2 self-test pad";
    const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
    if (id == 0) {
        why = std::string("cannot attach a virtual gamepad: ") + SDL_GetError();
        return false;
    }
    poll(ev);
    const int slot = s.pad_slot(id);
    if (slot < 0) {
        SDL_DetachVirtualJoystick(id);
        why = "a plugged gamepad was not opened";
        return false;
    }
    SDL_Joystick* joy = SDL_GetGamepadJoystick(s.pads[static_cast<std::size_t>(slot)].handle);
    SDL_SetJoystickVirtualButton(joy, SDL_GAMEPAD_BUTTON_SOUTH, true);
    poll(ev);
    const bool pressed = ev.pads.size() == 1 && ev.pads[0].button == PadButton::South && ev.pads[0].down;
    SDL_DetachVirtualJoystick(id);
    poll(ev);
    const bool released = ev.pads.size() == 1 && ev.pads[0].button == PadButton::South && !ev.pads[0].down && ev.pad_removed;
    if (!pressed || !released || s.pad_slot(id) >= 0) {
        why = std::string("hot-plug: ") + (!pressed ? "button not reported" : !released ? "unplug did not release" : "pad kept open");
        return false;
    }
    return true;
}

}  // namespace pre2::platform
