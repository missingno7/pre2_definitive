#include "app/host.hpp"

#include <algorithm>
#include <string>

#include "app/display_layout.hpp"
#include <definitive/touch_stick_draw.hpp>

namespace pre2::app {

void Host::paint_control(std::vector<def::UiDraw>& out, std::size_t i, const def::TouchLayout& layout) const {
    if (i == unsigned(TouchPart::Stick) && !layout.editing()) {
        const auto art = def::touch::stick_drawing(touch_.stick_view(), 1.f / menu_scale(), layout.opacity());
        out.insert(out.end(), art.begin(), art.end());
        return;
    }
    menu_.paint_control(out, i, !layout.editing() && touch_.held(TouchButton(i)));
    if (!layout.editing() && i == unsigned(TouchPart::Jump) && touch_.offer().flying &&
        !out.empty() && out.back().kind == def::UiDraw::Kind::text)
        out.back().label = "Up";
}

constexpr u32 kButtonBody = def::argb(0x000000, 85);   // under the gamepad's hints

void Host::draw_touch(def::Canvas8& c, int scale) const {
    const TouchLayout& l = touch_.layout();
    const double k = 1.0 / scale;
    const u32 line = def::argb(0xFFFFFF, 150), fill = def::argb(0xFFFFFF, 50), held = def::argb(0xFFE080, 140), label = def::argb(0xFFFFFF, 220);
    if (macro_ != MacroPhase::Idle) {
        const std::string name = "LEVEL " + std::to_string(macro_level_ + 1);
        const def::Box r{c.width() / 2 - def::Canvas8::text_width(name) / 2 - 6, c.height() - 22, def::Canvas8::text_width(name) + 12, 14};
        c.fill(r, def::argb(0x000000, 140));
        c.text(r.x + 6, r.y + 3, name, label);
        return;
    }
    const bool by_pad = pad_in_use();
    if (!menu_.controls_shown() && !by_pad && !menu_.menu_control_visible()) return;
    const auto menu_button = [&](const TouchButtonRect& b, bool on, const std::string& name) {
        def::Box r{static_cast<int>(b.x * k), static_cast<int>(b.y * k), static_cast<int>(b.w * k), static_cast<int>(b.h * k)};
        if (by_pad) {   // a hint, not something to touch: as big as its words
            r.h = 14;
            r.w = def::Canvas8::text_width(name) + 10;
            r.x = std::clamp(r.x, 4, std::max(4, c.width() - r.w - 4));
            c.fill(r, kButtonBody);
        }
        c.fill(r, on ? held : fill);
        c.frame(r, line);
        c.text(r.x + r.w / 2 - def::Canvas8::text_width(name) / 2, r.y + r.h / 2 - 4, name, label);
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
            const def::Box r{static_cast<int>(x), static_cast<int>(y), static_cast<int>((pad.key_w - 2 * pad.gap) * k),
                                   static_cast<int>((pad.key_h - 2 * pad.gap) * k)};
            const bool on = by_pad && i == keypad_at_;
            if (by_pad) c.fill(r, kButtonBody);
            c.fill(r, pulse_key_ == code_keypad_key(i) ? held : fill);
            c.frame(r, on ? def::dialog_colour::kTitle : line, on ? 2 : 1);
            const char name[2] = {kCodeKeypadLabels[i], 0};
            c.text(r.x + r.w / 2 - 4, r.y + r.h / 2 - 4, name, label);
        }
    }
    if (!gameplay_ || !menu_.controls_shown()) return;
    const auto& layout = *store_.layout();
    std::vector<def::UiDraw> controls;
    if (!layout.hidden(unsigned(TouchPart::Stick))) paint_control(controls, unsigned(TouchPart::Stick), layout);
    for (std::size_t i = 0; i < kTouchButtons; ++i)
        if (touch_.shown(TouchButton(i))) paint_control(controls, i, layout);
    c.paint(controls);
}

UiLayer Host::ui() {
    const bool menus = paused();
    const bool pad_hints = pad_in_use() && (menu_picture_ || code_entry_ || code_macro_active());
    const bool engine_menu = menu_.menu_control_visible();
    if (!menus && !(menu_.controls_shown() || pad_hints || engine_menu)) return {};
    const int scale = menu_scale();
    const int w = std::max(1, window_w_ / scale), h = std::max(1, window_h_ / scale);
    if (menus) {
        shown_touch_.reset();
    } else {
        // Most frames have identical controls. Skip the clear, redraw and full
        // pixel comparison, even while the game picture underneath changes.
        std::array<bool, kTouchButtons> buttons_held{};
        for (std::size_t b = 0; b < kTouchButtons; ++b) buttons_held[b] = touch_.held(static_cast<TouchButton>(b));
        const TouchPicture touch{window_w_, window_h_, code_macro_active() ? macro_level_ : -1,
                                 menu_picture_, code_entry_, gameplay_, pad_in_use(), engine_menu, menu_.controls_shown(), keypad_at_, pad_style_, pulse_key_,
                                 touch_.offer(), buttons_held, touch_.stick_view()};
        if (shown_touch_ == touch) return canvas_.layer();
        shown_touch_ = touch;
    }
    if (canvas_.width() != w || canvas_.height() != h) canvas_.resize(w, h);
    else canvas_.clear();
    if (menu_.paused()) canvas_.paint(menu_.draw());
    else if (levels_.is_open()) levels_.draw(canvas_, touch_ui());
    else {
        draw_touch(canvas_, scale);
        canvas_.paint(menu_.draw());
    }
    return canvas_.publish();
}

}  // namespace pre2::app
