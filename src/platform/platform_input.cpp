#include <SDL3/SDL.h>
#include <definitive/sdl_pointer.hpp>
#include <definitive/key_names.hpp>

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
    const auto* row = def::keyboard::by_usage(static_cast<int>(sc));
    return row ? static_cast<Key>(row->pc_make) : Key::None;
}

namespace {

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
    const auto i = static_cast<std::size_t>(source);
    const Key held = keyboard[i][0];
    if (held != Key::None && repeat && cfg.forward_key_repeat) sink->keys.push_back({held, true});
    keyboard.press(i, {key}, [&](Key k) { sink->keys.push_back({k, true}); });
}

void Platform::Impl::release(int source) {
    keyboard.release(static_cast<std::size_t>(source), [&](Key key) {
        if (sink) sink->keys.push_back({key, false});
    });
}

void Platform::Impl::release_all() {
    for (int i = 0; i < SDL_SCANCODE_COUNT; ++i) release(i);
    for (int slot = 0; slot < kMaxPads; ++slot)
        release_pad(slot);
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
    return gamepads.slot(id);
}

void Platform::Impl::open_pad(SDL_JoystickID id) {
    if (!gamepad_inited || pad_slot(id) >= 0) return;
    const int slot = gamepads.connect(id);
    if (slot < 0) {
        SDL_Log("gamepad %u: %s", static_cast<unsigned>(id), SDL_GetError());
        SDL_ClearError();
        return;
    }
    Pad& p = pads[static_cast<std::size_t>(slot)];
    p = {};
    p.labels = labels_of(gamepads.get(static_cast<std::size_t>(slot)));
    const char* name = SDL_GetGamepadName(gamepads.get(static_cast<std::size_t>(slot)));
    SDL_Log("gamepad %d: %s", slot, name != nullptr ? name : "?");
}

void Platform::Impl::close_pad(SDL_JoystickID id) {
    const int slot = pad_slot(id);
    if (slot < 0) return;
    release_pad(slot);
    if (sink != nullptr) sink->pad_removed = true;
    Pad& p = pads[static_cast<std::size_t>(slot)];
    gamepads.disconnect(id);
    p = {};
}

void Platform::Impl::pad_control(int slot, def::PadControl which, bool down) {
    if (sink == nullptr) return;
    const auto& p = pads[static_cast<std::size_t>(slot)];
    sink->pads.push_back({static_cast<u8>(slot), which, down, p.labels});
}

void Platform::Impl::release_pad(int slot) {
    pads[static_cast<std::size_t>(slot)].digital.release(
        [&](def::PadControl c, bool down) { pad_control(slot, c, down); });
}

void Platform::Impl::pad_button(int slot, SDL_GamepadButton b, bool down) {
    if (slot < 0 || slot >= kMaxPads) return;
    pads[static_cast<std::size_t>(slot)].digital.button(b, down,
        [&](def::PadControl c, bool pressed) { pad_control(slot, c, pressed); });
}

void Platform::Impl::pad_axis(int slot, SDL_GamepadAxis axis, Sint16 value) {
    if (slot < 0 || slot >= kMaxPads) return;
    pads[static_cast<std::size_t>(slot)].digital.axis(axis, value,
        [&](def::PadControl c, bool down) { pad_control(slot, c, down); });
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
    using def::sdl::AppEvent;
    const auto event = def::sdl::app_event(e.type);
    const auto transition = def::sdl::Lifecycle::transition(event, pause_reasons, 0, background);
    if (transition.release_input) release_all();
    switch (event) {
        case AppEvent::quit: sink->quit = true; return;
        case AppEvent::focus_lost:
        case AppEvent::suspended:
            push_window(event == AppEvent::suspended ? WindowEvent::Kind::Suspended : WindowEvent::Kind::FocusLost);
            return;
        case AppEvent::focus_gained: push_window(WindowEvent::Kind::FocusGained); return;
        case AppEvent::resumed: push_window(WindowEvent::Kind::Resumed); return;
        case AppEvent::reset:
            presenter->invalidate();
#ifdef PRE2_TTF
            if (overlay) overlay->invalidate();
#endif
            push_window(WindowEvent::Kind::GraphicsReset);
            return;
        case AppEvent::other: break;
    }
    switch (e.type) {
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
        // Pointer hook (see PointerEvent). Positions normalised to the window.
        case SDL_EVENT_MOUSE_MOTION:
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
        case SDL_EVENT_FINGER_DOWN:
        case SDL_EVENT_FINGER_MOTION:
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED: {
            if (const auto p = def::sdl::normalized_pointer(window, e)) {
                using Phase = PointerEvent::Phase;
                using Device = PointerEvent::Device;
                const auto phase = p->phase == def::sdl::Phase::down ? Phase::Down
                                 : p->phase == def::sdl::Phase::move ? Phase::Move
                                 : p->phase == def::sdl::Phase::up ? Phase::Up : Phase::Cancel;
                sink->pointers.push_back({p->finger ? Device::Finger : Device::Mouse, phase, p->id, p->x, p->y});
            }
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
    def::sdl::poll(s.stats, [&](const SDL_Event& event) { s.dispatch(event); });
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
        const int c = static_cast<int>(e.control);
        const int base = static_cast<int>(def::PadControl::south);
        got += c < base ? (c < 4 ? "dpad" : "stick") + std::to_string(c % 4) : "button" + std::to_string(c - base);
        got += e.down ? "v " : "^ ";
    }
    const std::string want = "dpad0v button0v stick0v dpad0^ stick0^ button" + std::to_string((static_cast<int>(def::PadControl::right_trigger) - 8)) + "v button0^ button" +
                             std::to_string((static_cast<int>(def::PadControl::right_trigger) - 8)) + "^ ";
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
    SDL_Joystick* joy = SDL_GetGamepadJoystick(s.gamepads.get(static_cast<std::size_t>(slot)));
    SDL_SetJoystickVirtualButton(joy, SDL_GAMEPAD_BUTTON_SOUTH, true);
    poll(ev);
    const bool pressed = ev.pads.size() == 1 && ev.pads[0].control == def::PadControl::south && ev.pads[0].down;
    SDL_DetachVirtualJoystick(id);
    poll(ev);
    const bool released = ev.pads.size() == 1 && ev.pads[0].control == def::PadControl::south && !ev.pads[0].down && ev.pad_removed;
    if (!pressed || !released || s.pad_slot(id) >= 0) {
        why = std::string("hot-plug: ") + (!pressed ? "button not reported" : !released ? "unplug did not release" : "pad kept open");
        return false;
    }
    return true;
}

}  // namespace pre2::platform
