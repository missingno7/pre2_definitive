#include "app/touch_editor.hpp"
#include <definitive/bitmap_touch.hpp>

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
    def::touch::paint_circle(c, cx, cy, r, look.chosen ? 3 : 2,
                             part == TouchPart::Stick ? 0 : look.held ? lit : body, line);
    if (part == TouchPart::Stick) {
        def::touch::paint_circle(c, cx, cy, 0.47 * r, 1, look.held ? lit : body, line);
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
    panel_.reset();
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

std::array<def::touch::Circle, kTouchParts> TouchEditor::circles(std::array<bool, kTouchParts>& active) const {
    std::array<def::touch::Circle, kTouchParts> positions;
    for (std::size_t i = 0; i < positions.size(); ++i) {
        const auto part = static_cast<TouchPart>(i);
        const auto& c = layout_.part(part);
        positions[i] = {c.x, c.y, c.r};
        active[i] = solid(part);
    }
    return positions;
}

void TouchEditor::drag_part(float x, float y) {
    std::array<bool, kTouchParts> active{};
    const auto at = circles(active);
    const auto index = static_cast<std::size_t>(chosen_);
    const def::touch::Circle point{x, y, at[index].radius};
    const bool check_neighbors = active[index];
    active[index] = false;
    const auto candidate = check_neighbors
        ? def::touch::slide(point, at, active, layout_.w, layout_.h, 0.004f * layout_.unit)
        : std::optional(def::touch::clamp_inside(point, layout_.w, layout_.h));
    if (!candidate) return;
    spot(chosen_) = touch_spot_at(layout_, candidate->x, candidate->y, spot(chosen_));
    refresh();
}

bool TouchEditor::part_them() {
    refresh();
    std::array<bool, kTouchParts> active{};
    auto at = circles(active);
    const float gap = 0.004f * layout_.unit;
    std::array<bool, kTouchParts> pushed{};
    if (!def::touch::separate(at, active, layout_.w, layout_.h, gap, 300, 0.25f, pushed)) return false;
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
    note_ = "Move other buttons first";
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
                note_ = "Menu must stay visible";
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
            if (chosen_ != TouchPart::Count) {
                next.spots[static_cast<std::size_t>(chosen_)] = default_touch_spot(chosen_);
                try_change(next);
                break;
            }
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
    if (panel_.down(x / scale_, y / scale_)) {
        drag_ = Drag::Panel;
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
        panel_.move(x / scale_, y / scale_);
    }
}

TouchEditor::Result TouchEditor::up(float x, float y) {
    const auto button = panel_.up(x / scale_, y / scale_);
    drag_ = Drag::None;
    return button ? press(static_cast<Button>(*button)) : Result::Open;
}

void TouchEditor::lost() {
    drag_ = Drag::None;
    panel_.lost();
}

void TouchEditor::draw(UiCanvas& c, int scale) {
    const double k = 1.0 / std::max(1, scale);
    for (std::size_t i = 0; i < kTouchParts; ++i) {
        const auto p = static_cast<TouchPart>(i);
        if (!on_screen(p)) continue;
        draw_touch_part(c, p, layout_.part(p), k, {drag_ == Drag::Part && p == chosen_, false, spot(p).hidden, p == chosen_, opacity_});
    }
    if (drag_ == Drag::Part && moved_) return;   // the panel makes way for what is dragged

    constexpr int width = 216, row_height = 24, header = 34, height = header + 5 * row_height + 10;
    const Rect output{0, 0, c.width(), c.height()};
    panel_.layout(output, {(output.w - width) / 2, (output.h - height) / 2, width, height}, true);
    const bool one = chosen_ != TouchPart::Count;
    panel_.caption({0, 4, width, 14}, one ? kPartNames[static_cast<std::size_t>(chosen_)] : "TOUCH BUTTONS", true);
    panel_.caption({0, 17, width, 14}, note_ ? note_ : one ? "Drag to reposition" : "Drag buttons or this panel");

    const auto button = [&](Button b, int x, int y, int w, std::string label, bool on = false, bool enabled = true) {
        panel_.button(static_cast<int>(b), {x, y, w, row_height - 4}, std::move(label), on, enabled);
    };
    const auto row = [&](int i) { return header + i * row_height; };
    const auto middle = [&](int x, int w, int i, std::string label) {
        panel_.caption({x, row(i), w, row_height - 4}, std::move(label));
    };
    constexpr int left = 8, half = (width - 20) / 2, right = left + half + 4, third = (width - 24) / 3;
    using enum Button;
    button(Smaller, left, row(0), 24, "-");
    middle(left + 24, 80, 0, one ? "Size " + std::to_string(spot(chosen_).size) : "All sizes");
    button(Larger, left + 104, row(0), 24, "+");
    button(Hide, left + 136, row(0), 64, one && spot(chosen_).hidden ? "Show" : "Hide", false,
           one && chosen_ != TouchPart::Menu && chosen_ != TouchPart::Stick);
    button(Fainter, left, row(1), 24, "-");
    middle(left + 24, 152, 1, "Opacity " + std::to_string(opacity_) + "%");
    button(Stronger, left + 176, row(1), 24, "+");
    button(LeftHanded, left, row(2), 2 * half + 4, "Left-handed", now_.left_handed);
    button(FixedStick, left, row(3), half, "Fixed stick", now_.fixed_stick);
    button(LookAlways, right, row(3), half, "Always LOOK", now_.look_always);
    button(Reset, left, row(4) + 6, third, "Reset");
    button(Cancel, left + third + 4, row(4) + 6, third, "Cancel");
    button(Done, left + 2 * (third + 4), row(4) + 6, third, "Done");
    c.paint(panel_.draw());
}

} // namespace pre2::app