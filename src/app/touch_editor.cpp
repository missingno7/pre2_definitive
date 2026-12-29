#include "app/touch_editor.hpp"

#include <algorithm>
#include <cmath>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace pre2::app {

using namespace dialog_colour;

namespace {

constexpr const char* kPartNames[kTouchParts] = {"JUMP", "BASH", "BASH UP", "LOOK", "PAUSE", "MENU", "STICK"};

// `alpha` is that of 60%, the default.
u32 with_opacity(u32 rgb, int alpha, int opacity) { return argb(rgb, static_cast<u32>(std::clamp(alpha * opacity / 60, 0, 255))); }

}  // namespace

// ---- a control ----------------------------------------------------------------------------------

void draw_touch_part(UiCanvas& c, TouchPart part, const TouchCircle& at, double k, const TouchPartLook& look) {
    const int opacity = look.faint ? 25 : look.opacity;
    const u32 line = look.chosen ? kTitle : with_opacity(0xFFFFFF, 150, opacity), label = with_opacity(0xFFFFFF, 220, opacity);
    // The body is dark enough to be seen on the sky, light enough to see the game through.
    const u32 body = with_opacity(0x000000, 85, opacity), shadow = with_opacity(0x000000, 200, opacity), lit = with_opacity(0xFFE080, 140, opacity);
    const double cx = at.x * k, cy = at.y * k, r = at.r * k;
    const int x = static_cast<int>(cx), y = static_cast<int>(cy);
    if (part != TouchPart::Stick) c.disc(cx, cy, r, look.held ? lit : body);
    c.ring(cx, cy, r, look.chosen ? 3 : 2, line);
    if (part == TouchPart::Stick) {
        c.disc(cx, cy, 0.47 * r, look.held ? lit : body);
        c.ring(cx, cy, 0.47 * r, 1, line);
        return;
    }
    if (part == TouchPart::Menu) {
        const int half = static_cast<int>(r * 0.45);
        for (const int row : {-4, 0, 4}) {
            c.fill({x - half + 1, y + row, 2 * half, 2}, shadow);
            c.fill({x - half, y + row - 1, 2 * half, 2}, label);
        }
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
        c.text(x - UiCanvas::text_width(name) / 2 + shift, top + (height != 0 ? height + 2 : 0) + shift, name, color);
    }
}

// ---- the editor ---------------------------------------------------------------------------------

void TouchEditor::open(const Settings& s, float w, float h) {
    open_ = true;
    now_ = s.touch;
    opacity_ = s.touch_opacity;
    chosen_ = TouchPart::Count;
    note_ = nullptr;
    drag_ = Drag::None;
    panel_dx_ = panel_dy_ = 0;
    set_size(w, h);
}

void TouchEditor::set_size(float w, float h) {
    layout_ = touch_layout(w, h, now_);
    lost();
}

bool TouchEditor::finish(bool keep, Settings& s) {
    open_ = false;
    const bool changed = keep && !(s.touch == now_ && s.touch_opacity == opacity_);
    if (changed) {
        s.touch = now_;
        s.touch_opacity = opacity_;
    }
    return changed;
}

bool TouchEditor::free_at(TouchPart p, float x, float y) const {
    const float r = layout_.part(p).r;
    for (std::size_t i = 0; i < kTouchParts; ++i) {
        const auto other = static_cast<TouchPart>(i);
        if (other == p || !solid(other)) continue;
        const TouchCircle& o = layout_.part(other);
        if (std::hypot(x - o.x, y - o.y) < r + o.r) return false;
    }
    return true;
}

// The control follows the finger and slides along what is in its way.
void TouchEditor::drag_part(float x, float y) {
    const TouchPart p = chosen_;
    const float r = layout_.part(p).r;
    const auto inside = [&] {
        x = std::clamp(x, r, std::max(r, layout_.w - r));
        y = std::clamp(y, r, std::max(r, layout_.h - r));
    };
    inside();
    if (solid(p)) {
        for (int turn = 0; turn < 12 && !free_at(p, x, y); ++turn) {
            for (std::size_t i = 0; i < kTouchParts; ++i) {
                const auto other = static_cast<TouchPart>(i);
                if (other == p || !solid(other)) continue;
                const TouchCircle& o = layout_.part(other);
                const float dx = x - o.x, dy = y - o.y, d = std::hypot(dx, dy), apart = r + o.r + 0.004f * layout_.unit;
                if (d >= r + o.r) continue;
                x = o.x + (d > 0.01f ? dx / d : 1.0f) * apart;
                y = o.y + (d > 0.01f ? dy / d : 0.0f) * apart;
            }
            inside();
        }
        if (!free_at(p, x, y)) return;   // no room here: it stays where it was
    }
    spot(p) = touch_spot_at(layout_, x, y, spot(p));
    refresh();
}

bool TouchEditor::part_them() {
    refresh();
    std::array<TouchCircle, kTouchParts> at;
    for (std::size_t i = 0; i < kTouchParts; ++i) at[i] = layout_.part(static_cast<TouchPart>(i));
    const float gap = 0.004f * layout_.unit;
    std::array<bool, kTouchParts> pushed{};
    bool clear = false;
    for (int turn = 0; turn < 300 && !clear; ++turn) {
        clear = true;
        for (std::size_t i = 0; i < kTouchParts; ++i) {
            for (std::size_t j = i + 1; j < kTouchParts; ++j) {
                if (!solid(static_cast<TouchPart>(i)) || !solid(static_cast<TouchPart>(j))) continue;
                TouchCircle &a = at[i], &b = at[j];
                const float dx = b.x - a.x, dy = b.y - a.y, d = std::hypot(dx, dy), need = a.r + b.r + gap;
                if (d >= need - 0.25f * gap) continue;
                clear = false;
                pushed[i] = pushed[j] = true;
                const float by = 0.5f * (need - d), ux = d > 0.01f ? dx / d : 1.0f, uy = d > 0.01f ? dy / d : 0.0f;
                a.x -= ux * by, a.y -= uy * by, b.x += ux * by, b.y += uy * by;
                for (TouchCircle* c : {&a, &b}) {
                    c->x = std::clamp(c->x, c->r, std::max(c->r, layout_.w - c->r));
                    c->y = std::clamp(c->y, c->r, std::max(c->r, layout_.h - c->r));
                }
            }
        }
    }
    if (!clear) return false;
    for (std::size_t i = 0; i < kTouchParts; ++i)
        if (pushed[i]) now_.spots[i] = touch_spot_at(layout_, at[i].x, at[i].y, now_.spots[i]);
    refresh();
    return true;
}

// Takes the arrangement if there is room for it.
bool TouchEditor::try_change(const TouchArrangement& next) {
    const TouchArrangement before = now_;
    now_ = next;
    if (part_them()) return true;
    now_ = before;
    refresh();
    note_ = "There is no room for that";
    return false;
}

// The chosen control, or all of them.
void TouchEditor::resize(int by) {
    TouchArrangement next = now_;
    for (std::size_t i = 0; i < kTouchParts; ++i) {
        if (chosen_ != TouchPart::Count && static_cast<TouchPart>(i) != chosen_) continue;
        next.spots[i].size = static_cast<u8>(std::clamp(next.spots[i].size + by, TouchSpot::kMinSize, TouchSpot::kMaxSize));
    }
    try_change(next);
}

TouchEditor::Result TouchEditor::press(Button b) {
    note_ = nullptr;
    TouchArrangement next = now_;
    switch (b) {
        case Button::Smaller: resize(-10); break;
        case Button::Larger: resize(10); break;
        case Button::Hide:
            if (chosen_ == TouchPart::Count || chosen_ == TouchPart::Stick) break;
            if (chosen_ == TouchPart::Menu) {
                note_ = "The menu button is always there";
                break;
            }
            next.spots[static_cast<std::size_t>(chosen_)].hidden = !spot(chosen_).hidden;
            try_change(next);
            break;
        case Button::Fainter: opacity_ = std::max(20, opacity_ - 10); break;
        case Button::Stronger: opacity_ = std::min(100, opacity_ + 10); break;
        case Button::LeftHanded:
            now_.left_handed = !now_.left_handed;
            refresh();
            break;
        case Button::FixedStick:
            next.fixed_stick = !now_.fixed_stick;
            if (try_change(next) && !now_.fixed_stick && chosen_ == TouchPart::Stick) chosen_ = TouchPart::Count;
            break;
        case Button::LookAlways: now_.look_always = !now_.look_always; break;
        case Button::Reset:
            now_ = TouchArrangement{};
            opacity_ = Settings{}.touch_opacity;
            chosen_ = TouchPart::Count;
            refresh();
            break;
        case Button::Cancel: return Result::Cancel;
        case Button::Done: return Result::Done;
        case Button::Count: break;
    }
    return Result::Open;
}

void TouchEditor::down(float x, float y, int scale) {
    scale_ = std::max(1, scale);
    down_x_ = x;
    down_y_ = y;
    moved_ = false;
    pressed_ = Button::Count;
    const int cx = static_cast<int>(x) / scale_, cy = static_cast<int>(y) / scale_;
    if (panel_.contains(cx, cy)) {
        for (std::size_t i = 0; i < kButtons; ++i)
            if (buttons_[i].contains(cx, cy)) pressed_ = static_cast<Button>(i);
        drag_ = pressed_ != Button::Count ? Drag::Button : Drag::Panel;
        grip_x_ = static_cast<float>(panel_dx_);
        grip_y_ = static_cast<float>(panel_dy_);
        return;
    }
    // The nearest control under the finger.
    note_ = nullptr;
    chosen_ = TouchPart::Count;
    float nearest = 0;
    for (std::size_t i = 0; i < kTouchParts; ++i) {
        const auto p = static_cast<TouchPart>(i);
        const TouchCircle& at = layout_.part(p);
        const float d = std::hypot(x - at.x, y - at.y);
        if (!on_screen(p) || !touch_hits(at, x, y) || (chosen_ != TouchPart::Count && d >= nearest)) continue;
        chosen_ = p;
        nearest = d;
        grip_x_ = at.x - x;
        grip_y_ = at.y - y;
    }
    drag_ = chosen_ != TouchPart::Count ? Drag::Part : Drag::None;
}

void TouchEditor::move(float x, float y) {
    // A tap that trembles moves nothing.
    if (!moved_ && std::hypot(x - down_x_, y - down_y_) < 0.02f * layout_.unit) return;
    moved_ = true;
    if (drag_ == Drag::Part) {
        drag_part(x + grip_x_, y + grip_y_);
    } else if (drag_ == Drag::Panel) {
        panel_dx_ = static_cast<int>(grip_x_ + (x - down_x_) / static_cast<float>(scale_));
        panel_dy_ = static_cast<int>(grip_y_ + (y - down_y_) / static_cast<float>(scale_));
    }
}

TouchEditor::Result TouchEditor::up(float x, float y) {
    const Drag was = drag_;
    const Button b = pressed_;
    lost();
    if (was != Drag::Button || !buttons_[static_cast<std::size_t>(b)].contains(static_cast<int>(x) / scale_, static_cast<int>(y) / scale_)) return Result::Open;
    return press(b);
}

void TouchEditor::lost() {
    drag_ = Drag::None;
    pressed_ = Button::Count;
}

void TouchEditor::draw(UiCanvas& c, int scale) {
    const double k = 1.0 / std::max(1, scale);
    for (std::size_t i = 0; i < kTouchParts; ++i) {
        const auto p = static_cast<TouchPart>(i);
        if (!on_screen(p)) continue;
        draw_touch_part(c, p, layout_.part(p), k, {drag_ == Drag::Part && p == chosen_, false, spot(p).hidden, p == chosen_, opacity_});
    }
    if (drag_ == Drag::Part && moved_) return;   // the panel makes way for what is dragged

    constexpr int kWidth = 216, kRow = 24, kHead = 34;
    const int ph = kHead + 5 * kRow + 10;
    const auto keep = [](int offset, int room) { return std::clamp(offset, -room / 2, room / 2); };
    panel_dx_ = keep(panel_dx_, std::max(0, c.width() - kWidth));
    panel_dy_ = keep(panel_dy_, std::max(0, c.height() - ph));
    panel_ = {(c.width() - kWidth) / 2 + panel_dx_, (c.height() - ph) / 2 + panel_dy_, kWidth, ph};
    const int px = panel_.x, py = panel_.y;
    c.fill(panel_, kPanel);
    c.frame(panel_, kBorder);
    const bool one = chosen_ != TouchPart::Count;
    const std::string title = one ? kPartNames[static_cast<std::size_t>(chosen_)] : "TOUCH BUTTONS";
    c.text(px + (kWidth - UiCanvas::text_width(title)) / 2, py + 7, title, kTitle);
    const std::string hint = note_ != nullptr ? note_ : one ? "Drag it, or change it here" : "Drag buttons or this panel";
    c.text(px + (kWidth - UiCanvas::text_width(hint)) / 2, py + 20, hint, note_ != nullptr ? kValue : kMuted);

    const auto button = [&](Button b, Rect r, std::string_view name, bool on, bool enabled = true) {
        r.h = kRow - 4;
        buttons_[static_cast<std::size_t>(b)] = r;
        if (b == pressed_ || on) c.fill(r, kSelected);
        c.frame(r, kBorder);
        c.text(r.x + (r.w - UiCanvas::text_width(name)) / 2, r.y + (r.h - 8) / 2, name, enabled ? kText : kMuted);
    };
    const auto row = [&](int i) { return py + kHead + i * kRow; };
    const auto middle = [&](int x, int w, int i, const std::string& text) { c.text(x + (w - UiCanvas::text_width(text)) / 2, row(i) + 6, text, kValue); };
    const int left = px + 8, half = (kWidth - 20) / 2, right = left + half + 4;
    button(Button::Smaller, {left, row(0), 24, 0}, "-", false);
    middle(left + 24, 80, 0, one ? "Size " + std::to_string(spot(chosen_).size) : "Size, all");
    button(Button::Larger, {left + 104, row(0), 24, 0}, "+", false);
    const bool can_hide = one && chosen_ != TouchPart::Menu && chosen_ != TouchPart::Stick;
    button(Button::Hide, {left + 136, row(0), 64, 0}, one && spot(chosen_).hidden ? "Show" : "Hide", false, can_hide);
    button(Button::Fainter, {left, row(1), 24, 0}, "-", false);
    middle(left + 24, 152, 1, "Solid " + std::to_string(opacity_) + "%");
    button(Button::Stronger, {left + 176, row(1), 24, 0}, "+", false);
    button(Button::LeftHanded, {left, row(2), 2 * half + 4, 0}, "Left-handed", now_.left_handed);
    button(Button::FixedStick, {left, row(3), half, 0}, "Fixed stick", now_.fixed_stick);
    button(Button::LookAlways, {right, row(3), half, 0}, "LOOK always", now_.look_always);
    const int third = (kWidth - 24) / 3;
    button(Button::Reset, {left, row(4) + 6, third, 0}, "Reset", false);
    button(Button::Cancel, {left + third + 4, row(4) + 6, third, 0}, "Cancel", false);
    button(Button::Done, {left + 2 * (third + 4), row(4) + 6, third, 0}, "Done", false);
}

}  // namespace pre2::app
