#include "app/host.hpp"

#include <algorithm>
#include <cmath>
#include <string>

#include "app/display_layout.hpp"

namespace pre2::app {

constexpr u32 kButtonBody = argb(0x000000, 85);   // under the gamepad's hints

void Host::draw_touch(UiCanvas& c, int scale) {
    const TouchLayout& l = touch_.layout();
    const double k = 1.0 / scale;
    const u32 line = argb(0xFFFFFF, 150), fill = argb(0xFFFFFF, 50), held = argb(0xFFE080, 140), label = argb(0xFFFFFF, 220);
    if (macro_ != MacroPhase::Idle) {
        const std::string name = "LEVEL " + std::to_string(macro_level_ + 1);
        const Rect r{c.width() / 2 - UiCanvas::text_width(name) / 2 - 6, c.height() - 22, UiCanvas::text_width(name) + 12, 14};
        c.fill(r, argb(0x000000, 140));
        c.text(r.x + 6, r.y + 3, name, label);
        return;
    }
    const bool by_pad = pad_in_use();
    if (!by_pad) draw_menu_corner(c, scale);   // in every context
    const auto menu_button = [&](const TouchButtonRect& b, bool on, const std::string& name) {
        Rect r{static_cast<int>(b.x * k), static_cast<int>(b.y * k), static_cast<int>(b.w * k), static_cast<int>(b.h * k)};
        if (by_pad) {   // a hint, not something to touch: as big as its words
            r.h = 14;
            r.w = UiCanvas::text_width(name) + 10;
            r.x = std::clamp(r.x, 4, std::max(4, c.width() - r.w - 4));
            c.fill(r, kButtonBody);
        }
        c.fill(r, on ? held : fill);
        c.frame(r, line);
        c.text(r.x + r.w / 2 - UiCanvas::text_width(name) / 2, r.y + r.h / 2 - 4, name, label);
    };
    const auto hint = [&](PadSlot b) { return by_pad ? std::string(button_name(b, pad_style_)) + ": " : std::string(); };
    if (menu_picture_) {
        const float ww = static_cast<float>(window_w_), wh = static_cast<float>(window_h_);
        menu_button(menu_continue_button(ww, wh), false, hint(PadSlot::North) + "CONTINUE");
        menu_button(menu_code_button(ww, wh), pulse_key_ == Key::N2, hint(PadSlot::West) + "PASSWORD");   // the menu picture's own word for its key 2
    }
    if (code_entry_) {
        menu_button(code_back_button(l), pulse_key_ == Key::Space, hint(pad_style_ == PadStyle::Nintendo ? PadSlot::South : PadSlot::East) + "BACK");
        const CodeKeypad pad = code_keypad(static_cast<float>(window_w_), static_cast<float>(window_h_));
        for (int i = 0; i < kCodeKeypadKeys; ++i) {
            const double x = (pad.x0 + (i % kCodeKeypadColumns) * pad.key_w + pad.gap) * k;
            const double y = (pad.y0 + (i / kCodeKeypadColumns) * pad.key_h + pad.gap) * k;
            const Rect r{static_cast<int>(x), static_cast<int>(y), static_cast<int>((pad.key_w - 2 * pad.gap) * k),
                                   static_cast<int>((pad.key_h - 2 * pad.gap) * k)};
            const bool on = by_pad && i == keypad_at_;
            if (by_pad) c.fill(r, kButtonBody);
            c.fill(r, pulse_key_ == code_keypad_key(i) ? held : fill);
            c.frame(r, on ? dialog_colour::kTitle : line, on ? 2 : 1);
            const char name[2] = {kCodeKeypadLabels[i], 0};
            c.text(r.x + r.w / 2 - 4, r.y + r.h / 2 - 4, name, label);
        }
    }
    if (!gameplay_ || by_pad) return;
    const int opacity = store_.active().touch_opacity;
    if (l.fixed_stick && !touch_.stick_active()) {
        draw_touch_part(c, TouchPart::Stick, l.stick, k, {false, false, false, false, opacity});
    } else if (touch_.stick_active()) {
        c.ring(touch_.base_x() * k, touch_.base_y() * k, l.stick.r * k, 2, line);
        c.disc(touch_.knob_x() * k, touch_.knob_y() * k, l.knob_radius * k, held);
    }
    for (std::size_t i = 0; i < kTouchButtons; ++i) {
        const auto b = static_cast<TouchButton>(i);
        if (touch_.shown(b)) draw_touch_part(c, static_cast<TouchPart>(i), l.button(b), k, {touch_.held(b), touch_.offer().flying, false, false, opacity});
    }
}

void Host::draw_menu_corner(UiCanvas& c, int scale) const {
    draw_touch_part(c, TouchPart::Menu, touch_.layout().menu, 1.0 / scale, {false, false, false, false, store_.active().touch_opacity});
}

UiLayer Host::ui() {
    const bool menus = paused();
    const bool pad_hints = pad_in_use() && (menu_picture_ || code_entry_ || code_macro_active());
    if (!menus && !(options_.touch || pad_hints)) return {};
    const int scale = ui_scale(window_w_, window_h_, options_.touch);
    const int w = std::max(1, window_w_ / scale), h = std::max(1, window_h_ / scale);
    if (menus) {
        shown_touch_.reset();
    } else {
        // Most frames have identical controls. Skip the clear, redraw and full
        // pixel comparison, even while the game picture underneath changes.
        std::array<bool, kTouchButtons> buttons_held{};
        for (std::size_t b = 0; b < kTouchButtons; ++b) buttons_held[b] = touch_.held(static_cast<TouchButton>(b));
        const TouchPicture touch{window_w_, window_h_, code_macro_active() ? macro_level_ : -1,
                                 menu_picture_, code_entry_, gameplay_, pad_in_use(), keypad_at_, pad_style_, pulse_key_,
                                 touch_.offer(), buttons_held, touch_.stick_active(),
                                 touch_.base_x(), touch_.base_y(), touch_.knob_x(), touch_.knob_y()};
        if (shown_touch_ == touch) return {w, h, shown_ui_, ui_version_, canvas_.drawing()};
        shown_touch_ = touch;
    }
    if (canvas_.width() != w || canvas_.height() != h) canvas_.resize(w, h);
    else canvas_.clear();
    if (editor_.is_open()) editor_.draw(canvas_, scale);
    else if (overlay_.is_open()) overlay_.draw(canvas_, store_.active(), overlay_context());
    else if (levels_.is_open()) levels_.draw(canvas_, options_.touch);
    else if (pause_.is_open()) {
        pause_.draw(canvas_, options_.touch);
        if (options_.touch && !pad_in_use()) draw_menu_corner(canvas_, scale);
    } else draw_touch(canvas_, scale);
    if (canvas_.commands() || canvas_.pixels() != shown_ui_) {
        shown_ui_ = canvas_.pixels();
        ++ui_version_;
    }
    return {w, h, shown_ui_, ui_version_, canvas_.drawing()};
}

}  // namespace pre2::app
