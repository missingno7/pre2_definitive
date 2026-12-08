#include "app/host.hpp"

#include <algorithm>
#include <cmath>

#include "app/display_layout.hpp"
#include "game/scene.hpp"

namespace pre2::app {

Host::Host(GameSession& session, SettingsStore& settings, const HostOptions& options)
    : session_(session), store_(settings), options_(options) {
    update_presentation();
    update_context();
}

void Host::set_window(int width, int height) {
    if (width <= 0 || height <= 0) return;
    window_w_ = width;
    window_h_ = height;
    touch_.set_size(static_cast<float>(width), static_cast<float>(height));
    update_presentation();
}

void Host::update_presentation() { session_.set_presentation(presenter_settings(store_.active(), window_w_, window_h_)); }

OverlayContext Host::overlay_context() const {
    OverlayContext c;
    c.audio_available = options_.audio_available;
    c.windowed = options_.windowed;
    c.vsync_supported = options_.vsync_supported;
    c.touch = options_.touch;
    c.save_problem = store_.save_problem();
    return c;
}

// ---- keys ---------------------------------------------------------------------------------------

void Host::forward(Key k) {
    const unsigned i = key_index(k);
    const bool want = sources_[i] != 0;
    if (paused() || want == game_down_[i]) return;
    // A key pressed while the menus were open never reaches the game: only presses that happen
    // now (see set_source) do. Here: releases owed to the game.
    if (!want) {
        game_down_[i] = false;
        session_.key(k, false);
    }
}

void Host::set_source(Key k, Source src, bool down) {
    if (k == Key::None) return;
    const unsigned i = key_index(k);
    const u8 before = sources_[i];
    sources_[i] = down ? static_cast<u8>(before | src) : static_cast<u8>(before & ~src);
    if (paused()) return;
    if (down && before == 0 && !game_down_[i]) {
        game_down_[i] = true;
        session_.key(k, true);
    } else {
        forward(k);
    }
}

void Host::key(Key k, bool down) {
    if (k == Key::None) return;
    const unsigned i = key_index(k);
    const bool repeat = down && (sources_[i] & kDevice) != 0;
    if (paused()) {
        set_source(k, kDevice, down);
        if (!down) return;
        if (overlay_.is_open()) {
            switch (k) {
                case Key::Up: menu_command(UiCommand::Up); break;
                case Key::Down: menu_command(UiCommand::Down); break;
                case Key::Left: menu_command(UiCommand::Left); break;
                case Key::Right: menu_command(UiCommand::Right); break;
                case Key::Enter:
                case Key::Space: menu_command(UiCommand::Activate); break;
                case Key::Tab: {
                    const bool shift = sources_[key_index(Key::LeftShift)] || sources_[key_index(Key::RightShift)];
                    menu_command(shift ? UiCommand::PrevTab : UiCommand::NextTab);
                    break;
                }
                case Key::PageUp: menu_command(UiCommand::PrevTab); break;
                case Key::PageDown: menu_command(UiCommand::NextTab); break;
                case Key::Esc:
                case Key::F10:
                    if (!repeat) menu_command(UiCommand::Close);
                    break;
                default: break;
            }
        } else {
            switch (k) {
                case Key::Up: menu_command(UiCommand::Up); break;
                case Key::Down: menu_command(UiCommand::Down); break;
                case Key::Enter:
                case Key::Space:
                    if (!repeat) menu_command(UiCommand::Activate);
                    break;
                case Key::Esc:
                    if (!repeat) menu_command(UiCommand::Close);
                    break;
                case Key::F10:
                    if (!repeat) open_overlay();
                    break;
                default: break;
            }
        }
        return;
    }
    if (k == Key::F10) {   // the overlay's key: never the game's
        if (down && !repeat) open_overlay();
        sources_[i] = 0;
        return;
    }
    if (repeat) {
        if (game_down_[i]) session_.key(k, true);   // typematic repeat, as the PC delivers it
        return;
    }
    set_source(k, kDevice, down);
}

void Host::pad(PadInput input, bool down) {
    if (!down) return;
    if (!paused()) {
        if (input == PadInput::Guide) open_pause();
        return;
    }
    switch (input) {
        case PadInput::Up: menu_command(UiCommand::Up); break;
        case PadInput::Down: menu_command(UiCommand::Down); break;
        case PadInput::Left: menu_command(UiCommand::Left); break;
        case PadInput::Right: menu_command(UiCommand::Right); break;
        case PadInput::South: menu_command(UiCommand::Activate); break;
        case PadInput::East:
        case PadInput::Start:
        case PadInput::Guide: menu_command(UiCommand::Close); break;
        case PadInput::LeftShoulder: menu_command(UiCommand::PrevTab); break;
        case PadInput::RightShoulder: menu_command(UiCommand::NextTab); break;
        default: break;
    }
}

void Host::back() {
    if (paused()) menu_command(UiCommand::Close);
    else open_pause();
}

void Host::focus_lost() {
    touch_.reset();
    gestures_.reset();
    ui_pointer_down_ = false;
    apply_touch();
}

void Host::note_fullscreen(bool on) { store_.active().fullscreen = on; }

// ---- menus --------------------------------------------------------------------------------------

void Host::open_overlay() {
    if (overlay_.is_open()) return;
    overlay_from_pause_ = pause_.is_open();
    pause_.close();
    overlay_.open();
    focus_lost();
}

void Host::open_pause() {
    if (paused()) return;
    pause_.open();
    focus_lost();
}

void Host::close_menus() {
    overlay_.close();
    pause_.close();
    resume();
}

void Host::resume() {
    ui_pointer_down_ = false;
    for (unsigned i = 0; i < kKeyCount; ++i) forward(static_cast<Key>(i));
}

void Host::menu_command(UiCommand c) {
    if (overlay_.is_open()) handle(overlay_.command(c, store_.active(), overlay_context()));
    else if (pause_.is_open()) handle(pause_.command(c));
}

void Host::handle(const UiAction& a) {
    switch (a.kind) {
        case UiAction::Kind::None: return;
        case UiAction::Kind::Changed: changed(a.id); return;
        case UiAction::Kind::Close:
            overlay_.close();
            if (overlay_from_pause_) pause_.open();   // back where the settings were opened from
            else resume();
            return;
        case UiAction::Kind::Resume: close_menus(); return;
        case UiAction::Kind::OpenSettings: open_overlay(); return;
        case UiAction::Kind::Quit:
            quit_ = true;
            close_menus();
            return;
    }
}

void Host::changed(SettingId id) {
    store_.commit(id);
    changes_.push_back(id);
    update_presentation();
}

std::vector<SettingId> Host::take_changes() {
    std::vector<SettingId> out;
    out.swap(changes_);
    return out;
}

// ---- pointers and touch -------------------------------------------------------------------------

void Host::pointer(const PointerInput& p) {
    const int scale = ui_scale(window_w_, window_h_, options_.touch);
    if (paused()) {
        // Menus: a tap is a press and a release of one pointer; it acts where it went down.
        if (p.phase == PointerInput::Phase::Down && !ui_pointer_down_) {
            ui_pointer_down_ = true;
            ui_pointer_id_ = p.id;
            ui_down_x_ = p.x;
            ui_down_y_ = p.y;
        } else if (p.phase == PointerInput::Phase::Up && ui_pointer_down_ && p.id == ui_pointer_id_) {
            ui_pointer_down_ = false;
            const int x = static_cast<int>(ui_down_x_) / scale, y = static_cast<int>(ui_down_y_) / scale;
            if (overlay_.is_open()) handle(overlay_.tap(x, y, store_.active(), overlay_context()));
            else if (pause_.is_open()) handle(pause_.tap(x, y));
        } else if (p.phase == PointerInput::Phase::Cancel) {
            ui_pointer_down_ = false;
        }
        return;
    }
    if (!options_.touch) return;
    update_context();
    switch (p.phase) {
        case PointerInput::Phase::Down: {
            const TouchLayout& l = touch_.layout();
            if (std::hypot(p.x - l.pause_x, p.y - l.pause_y) <= l.pause_radius * 1.3f) {
                open_pause();
                return;
            }
            if (menu_picture_ && menu_code_button(static_cast<float>(window_w_), static_cast<float>(window_h_)).contains(p.x, p.y)) {
                pulse(Key::N2);   // the menu's "2": ENTER CODE
                return;
            }
            if (code_entry_) {
                // A key types its digit; a tap anywhere else is the screen's own fire (leave).
                const int digit = code_keypad_hit(code_keypad(static_cast<float>(window_w_), static_cast<float>(window_h_)), p.x, p.y);
                if (digit >= 0) {
                    pulse(code_keypad_key(digit));
                    return;
                }
            }
            touch_.down(p.id, p.x, p.y);
            gestures_.down(p.id, p.x, p.y);
            break;
        }
        case PointerInput::Phase::Move:
            touch_.move(p.id, p.x, p.y);
            gestures_.move(p.id, p.x, p.y, static_cast<float>(window_w_), static_cast<float>(window_h_));
            break;
        case PointerInput::Phase::Up:
            touch_.up(p.id);
            gestures_.up(p.id);
            break;
        case PointerInput::Phase::Cancel:
            touch_.up(p.id);
            gestures_.reset();
            break;
    }
}

void Host::update_context() {
    const Scene& s = session_.game().scene();
    const bool gameplay = s.kind == SceneKind::Gameplay && session_.game().state().input_log.demo_playback == 0;
    const bool ring = s.kind == SceneKind::Screen && s.screen.kind == ScreenKind::Ring;
    gestures_.set_swipe(ring && s.screen.ring.screen == RingScreen::ModeSelect);
    code_entry_ = ring && s.screen.ring.screen == RingScreen::CodeEntry;
    menu_picture_ = s.kind == SceneKind::Screen && s.screen.kind == ScreenKind::Picture && s.screen.picture == ScreenPicture::Menu;
    if (gameplay == gameplay_) return;
    gameplay_ = gameplay;
    // A finger held across the switch must not carry into the other context.
    touch_.reset();
    gestures_.reset();
}

void Host::pulse(Key k) {
    if (pulse_key_ != Key::None) return;   // one pulse at a time: a held finger cannot cascade screens
    pulse_key_ = k;
    pulse_end_ = session_.game().now() + kPulse;
    set_source(k, kTouch, true);
}

void Host::apply_touch() {
    TouchKeys k;
    if (options_.touch && !paused()) {
        if (gameplay_) {
            k = touch_.poll();
            gestures_.poll();
        } else {
            touch_.poll();
            const MenuGestures::Result g = gestures_.poll();
            if (g.fire) pulse(Key::Space);
            else if (g.arrow) pulse(g.arrow < 0 ? Key::Up : Key::Down);
        }
    }
    if (k == touch_keys_) return;
    const auto set = [&](Key key, bool now, bool before) {
        if (now != before && key != pulse_key_) set_source(key, kTouch, now);
    };
    set(Key::Left, k.left, touch_keys_.left);
    set(Key::Right, k.right, touch_keys_.right);
    set(Key::Up, k.up, touch_keys_.up);
    set(Key::Down, k.down, touch_keys_.down);
    set(Key::Space, k.fire, touch_keys_.fire);
    touch_keys_ = k;
}

// ---- time ---------------------------------------------------------------------------------------

void Host::advance(LogicalDuration wall) {
    if (paused()) return;   // the wall time of a pause is dropped: no catch-up afterwards
    apply_touch();
    session_.advance(wall);
    update_context();   // current before the next input arrives
    if (pulse_key_ != Key::None && session_.game().now() >= pulse_end_) {
        const Key k = pulse_key_;
        pulse_key_ = Key::None;
        set_source(k, kTouch, false);
    }
}

// ---- output -------------------------------------------------------------------------------------

const FrameView& Host::frame() {
    view_ = session_.frame();
    view_.pixel_aspect = frame_pixel_aspect(store_.active(), view_.width, view_.height);
    return view_;
}

void Host::draw_touch(UiCanvas& c, int scale) {
    const TouchLayout& l = touch_.layout();
    const double k = 1.0 / scale;
    const u32 line = argb(0xFFFFFF, 150), fill = argb(0xFFFFFF, 50), held = argb(0xFFE080, 140), label = argb(0xFFFFFF, 220);
    // The pause corner, in every context.
    c.ring(l.pause_x * k, l.pause_y * k, l.pause_radius * k, 2, line);
    c.text(static_cast<int>(l.pause_x * k) - 8, static_cast<int>(l.pause_y * k) - 4, "II", label);
    if (menu_picture_) {
        const TouchButtonRect b = menu_code_button(static_cast<float>(window_w_), static_cast<float>(window_h_));
        const Rect r{static_cast<int>(b.x * k), static_cast<int>(b.y * k), static_cast<int>(b.w * k), static_cast<int>(b.h * k)};
        c.fill(r, pulse_key_ == Key::N2 ? held : fill);
        c.frame(r, line);
        const char* name = "PASSWORD";   // the menu picture's own word for its key 2
        c.text(r.x + r.w / 2 - UiCanvas::text_width(name) / 2, r.y + r.h / 2 - 4, name, label);
    }
    if (code_entry_) {
        const CodeKeypad pad = code_keypad(static_cast<float>(window_w_), static_cast<float>(window_h_));
        for (int i = 0; i < kCodeKeypadKeys; ++i) {
            const double x = (pad.x0 + (i % kCodeKeypadColumns) * pad.key_w + pad.gap) * k;
            const double y = (pad.y0 + (i / kCodeKeypadColumns) * pad.key_h + pad.gap) * k;
            const Rect r{static_cast<int>(x), static_cast<int>(y), static_cast<int>((pad.key_w - 2 * pad.gap) * k),
                                   static_cast<int>((pad.key_h - 2 * pad.gap) * k)};
            c.fill(r, pulse_key_ == code_keypad_key(i) ? held : fill);
            c.frame(r, line);
            const char name[2] = {kCodeKeypadLabels[i], 0};
            c.text(r.x + r.w / 2 - 4, r.y + r.h / 2 - 4, name, label);
        }
    }
    if (!gameplay_) return;
    if (touch_.stick_active()) {
        c.ring(touch_.base_x() * k, touch_.base_y() * k, l.stick_radius * k, 2, line);
        c.disc(touch_.knob_x() * k, touch_.knob_y() * k, l.knob_radius * k, held);
    }
    const auto button = [&](float x, float y, bool on, const char* name) {
        c.disc(x * k, y * k, l.button_radius * k, on ? held : fill);
        c.ring(x * k, y * k, l.button_radius * k, 2, line);
        c.text(static_cast<int>(x * k) - UiCanvas::text_width(name) / 2, static_cast<int>(y * k) - 4, name, label);
    };
    button(l.jump_x, l.jump_y, touch_.jump_held(), "JUMP");
    button(l.bash_x, l.bash_y, touch_.bash_held(), "BASH");
}

UiLayer Host::ui() {
    const bool menus = paused();
    if (!menus && !options_.touch) return {};
    const int scale = ui_scale(window_w_, window_h_, options_.touch);
    const int w = std::max(1, window_w_ / scale), h = std::max(1, window_h_ / scale);
    if (canvas_.width() != w || canvas_.height() != h) canvas_.resize(w, h);
    else canvas_.clear();
    if (overlay_.is_open()) overlay_.draw(canvas_, store_.active(), overlay_context());
    else if (pause_.is_open()) pause_.draw(canvas_, options_.touch);
    else draw_touch(canvas_, scale);
    if (canvas_.pixels() != shown_ui_) {
        shown_ui_ = canvas_.pixels();
        ++ui_version_;
    }
    return {w, h, shown_ui_, ui_version_};
}

}  // namespace pre2::app
