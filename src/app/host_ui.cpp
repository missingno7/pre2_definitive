#include "app/host.hpp"

#include <algorithm>
#include <cmath>
#include <string>

#include "app/display_layout.hpp"
#include <definitive/touch_stick_draw.hpp>
#include <definitive/bitmap_touch.hpp>

namespace pre2::app {

namespace {
struct TouchPartLook {
    bool held = false;
    bool flying = false;
    int opacity = 60;
};

// `alpha` is that of 60%, the default.
u32 with_opacity(u32 rgb, int alpha, int opacity) { return def::argb(rgb, static_cast<u32>(std::clamp(alpha * opacity / 60, 0, 255))); }

void draw_touch_part(def::Canvas8& c, TouchPart part, const TouchCircle& at, double k, const TouchPartLook& look) {
    const int opacity = look.opacity;
    const u32 line = with_opacity(0xFFFFFF, 150, opacity), label = with_opacity(0xFFFFFF, 220, opacity);
    // The body is dark enough to be seen on the sky, light enough to see the game through.
    const u32 body = with_opacity(0x000000, 85, opacity), shadow = with_opacity(0x000000, 200, opacity), lit = with_opacity(0xFFE080, 140, opacity);
    const double cx = at.x * k, cy = at.y * k, r = at.r * k;
    const int x = static_cast<int>(cx), y = static_cast<int>(cy);
    def::touch::paint_circle(c, cx, cy, r, 2,
                             part == TouchPart::Stick ? 0 : look.held ? lit : body, line);
    if (part == TouchPart::Stick) {
        def::touch::paint_circle(c, cx, cy, 0.47 * r, 1, look.held ? lit : body, line);
        return;
    }
    if (part == TouchPart::Pause) {
        for (const auto& [shift, color] : {std::pair{1, shadow}, {0, label}})
            for (const int bar : {-4, 2}) c.fill({x + bar + shift, y - 5 + shift, 3, 10}, color);
        return;
    }
    // A name, for the smaller ones with a picture above it.
    static constexpr const char* kUpwards[] = {"     #     ", "    ###    ", "   #####   ", "  #######  ", " ######### ", "    ###    ", "    ###    ", "    ###    "};
    static constexpr const char* kEye[] = {"    #####    ", "  ##     ##  ", " #   ###   # ", "#    ###    #", " #   ###   # ", "  ##     ##  ", "    #####    "};
    std::span<const char* const> picture;
    const char* name = look.flying ? "UP" : "JUMP";
    if (part == TouchPart::Bash) name = "BASH";
    if (part == TouchPart::BashUp) name = "BASH", picture = kUpwards;
    if (part == TouchPart::Look) name = "LOOK", picture = kEye;
    const int height = static_cast<int>(picture.size());
    const int top = y - (height + (height != 0 ? 2 : 0) + 8) / 2;
    // A shadow first: the game's sky and clouds are as bright as the letters.
    for (const auto& [shift, color] : {std::pair{1, shadow}, {0, label}}) {
        for (int row = 0; row < height; ++row) {
            const std::string_view cells = picture[static_cast<std::size_t>(row)];
            for (int i = 0; i < static_cast<int>(cells.size()); ++i)
                if (cells[static_cast<std::size_t>(i)] != ' ') c.fill({x - static_cast<int>(cells.size()) / 2 + i + shift, top + row + shift, 1, 1}, color);
        }
        c.text(x - def::Canvas8::text_width(name) / 2 + shift, top + (height != 0 ? height + 2 : 0) + shift, name, color);
    }
}

} // namespace

void Host::paint_control(std::vector<def::UiDraw>& out, std::size_t i, const def::TouchLayout& layout) const {
    const auto box = layout.screen(i);
    const TouchCircle circle{box.x + box.w * .5f, box.y + box.h * .5f, std::min(box.w, box.h) * .5f};
    const auto part = TouchPart(i);
    if (part == TouchPart::Stick) {
        const float k = 1.f / menu_scale();
        const auto stick = layout.editing()
            ? def::touch::StickView{false, circle.x, circle.y, circle.x, circle.y, circle.r, true}
            : touch_.stick_view();
        const auto commands = def::touch::stick_drawing(stick, layout.editing() ? 1.f : k, layout.opacity());
        out.insert(out.end(), commands.begin(), commands.end());
        return;
    }
    const bool held = !layout.editing() && touch_.held(TouchButton(i));
    def::Canvas8 art;
    draw_touch_part(art, part, circle, 1, {held, touch_.offer().flying, layout.opacity()});
    const auto commands = art.drawing();
    out.insert(out.end(), commands.begin(), commands.end());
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
        c.paint(menu_.draw());
        return;
    }
    const bool by_pad = pad_in_use();
    if (!menu_.controls_shown() && !by_pad) {
        c.paint(menu_.draw());
        return;
    }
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
    if (!gameplay_ || !menu_.controls_shown()) {
        c.paint(menu_.draw());
        return;
    }
    const auto& layout = *store_.layout();
    std::vector<def::UiDraw> controls;
    if (!layout.hidden(unsigned(TouchPart::Stick))) paint_control(controls, unsigned(TouchPart::Stick), layout);
    for (std::size_t i = 0; i < kTouchButtons; ++i)
        if (touch_.shown(TouchButton(i))) paint_control(controls, i, layout);
    c.paint(controls);
    c.paint(menu_.draw());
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
    else if (levels_.is_open()) levels_.draw(canvas_, menu_.controls_shown());
    else draw_touch(canvas_, scale);
    return canvas_.publish();
}

}  // namespace pre2::app
