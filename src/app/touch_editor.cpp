#include "app/touch_editor.hpp"
#include <definitive/bitmap_touch.hpp>
#include <definitive/settings_menu.hpp>

#include <algorithm>
#include <cmath>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace pre2::app {

using namespace def::dialog_colour;

namespace {

constexpr const char* kPartNames[kTouchParts] = {"JUMP", "BASH", "BASH UP", "LOOK", "PAUSE", "MENU", "STICK"};

// `alpha` is that of 60%, the default.
u32 with_opacity(u32 rgb, int alpha, int opacity) { return def::argb(rgb, static_cast<u32>(std::clamp(alpha * opacity / 60, 0, 255))); }

}  // namespace

// ---- a control ----------------------------------------------------------------------------------

void draw_touch_part(def::Canvas8& c, TouchPart part, const TouchCircle& at, double k, const TouchPartLook& look) {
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
        c.text(x - def::Canvas8::text_width(name) / 2 + shift, top + (height != 0 ? height + 2 : 0) + shift, name, color);
    }
}

// ---- the editor ---------------------------------------------------------------------------------

void TouchEditor::open(const Settings& s, float w, float h) {
    draft_.emplace(s.touch.spots, kPartRadius, s.touch_opacity);
    draft_->begin();
    left_handed_ = s.touch.left_handed;
    fixed_stick_ = s.touch.fixed_stick;
    look_always_ = s.touch.look_always;
    chosen_ = TouchPart::Count;
    note_ = nullptr;
    drag_ = Drag::None;
    panel_.reset();
    set_size(w, h);
}

void TouchEditor::set_size(float w, float h) {
    layout_ = touch_layout(w, h, arrangement());
    lost();
}

TouchArrangement TouchEditor::arrangement() const {
    TouchArrangement result;
    if (draft_) std::ranges::copy(draft_->anchors(), result.spots.begin());
    result.left_handed = left_handed_;
    result.fixed_stick = fixed_stick_;
    result.look_always = look_always_;
    return result;
}

bool TouchEditor::finish(bool keep, Settings& s) {
    if (!is_open()) return false;
    const auto next = arrangement();
    const auto opacity = draft_->opacity();
    const bool changed = keep && !(s.touch == next && s.touch_opacity == opacity);
    draft_->finish(keep);
    if (changed) {
        s.touch = next;
        s.touch_opacity = opacity;
    }
    return changed;
}

std::array<bool, kTouchParts> TouchEditor::obstacles(const TouchArrangement& settings) {
    std::array<bool, kTouchParts> active{};
    for (std::size_t i = 0; i < active.size(); ++i)
        active[i] = !settings.spots[i].hidden && (i != static_cast<std::size_t>(TouchPart::Stick) || settings.fixed_stick);
    return active;
}

void TouchEditor::drag_part(float x, float y) {
    if (draft_->move_anchor(static_cast<std::size_t>(chosen_), x, y, {layout_.w, layout_.h, left_handed_},
                            obstacles(arrangement())))
        refresh();
}

bool TouchEditor::try_change(const TouchArrangement& next) {
    if (!draft_->arrange_anchors(next.spots, {layout_.w, layout_.h, next.left_handed}, obstacles(next))) {
        note_ = "Move other buttons first";
        return false;
    }
    fixed_stick_ = next.fixed_stick;
    refresh();
    return true;
}

// The chosen control, or all of them.
void TouchEditor::resize(int by) {
    TouchArrangement next = arrangement();
    for (std::size_t i = 0; i < kTouchParts; ++i) {
        if (chosen_ != TouchPart::Count && static_cast<TouchPart>(i) != chosen_) continue;
        next.spots[i].size = static_cast<u8>(std::clamp(next.spots[i].size + by, TouchSpot::kMinSize, TouchSpot::kMaxSize));
    }
    try_change(next);
}

TouchEditor::Result TouchEditor::press(Button b) {
    note_ = nullptr;
    TouchArrangement next = arrangement();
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
        case Button::Fainter: draft_->set_opacity(draft_->opacity() - 10); break;
        case Button::Stronger: draft_->set_opacity(draft_->opacity() + 10); break;
        case Button::LeftHanded:
            left_handed_ = !left_handed_;
            refresh();
            break;
        case Button::FixedStick:
            next.fixed_stick = !fixed_stick_;
            if (try_change(next) && !fixed_stick_ && chosen_ == TouchPart::Stick) chosen_ = TouchPart::Count;
            break;
        case Button::LookAlways: look_always_ = !look_always_; break;
        case Button::Reset:
            if (chosen_ != TouchPart::Count) {
                next.spots[static_cast<std::size_t>(chosen_)] = default_touch_spot(chosen_);
                try_change(next);
                break;
            }
            draft_->reset_anchors(TouchArrangement{}.spots);
            draft_->set_opacity(Settings{}.touch_opacity);
            left_handed_ = fixed_stick_ = look_always_ = false;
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

void TouchEditor::draw(def::Canvas8& c, int scale) {
    const double k = 1.0 / std::max(1, scale);
    for (std::size_t i = 0; i < kTouchParts; ++i) {
        const auto p = static_cast<TouchPart>(i);
        if (!on_screen(p)) continue;
        draw_touch_part(c, p, layout_.part(p), k, {drag_ == Drag::Part && p == chosen_, false, spot(p).hidden, p == chosen_, draft_->opacity()});
    }
    if (drag_ == Drag::Part && moved_) return;   // the panel makes way for what is dragged

    constexpr int width = 216, row_height = 24, header = 34, height = header + 5 * row_height + 10;
    const def::Box output{0, 0, c.width(), c.height()};
    panel_.layout(output, {(output.w - width) / 2, (output.h - height) / 2, width, height}, true);
    const bool one = chosen_ != TouchPart::Count;
    panel_.caption({0, 4, width, 14}, one ? kPartNames[static_cast<std::size_t>(chosen_)] : "TOUCH BUTTONS", true);
    panel_.caption({0, 17, width, 14}, note_ ? note_ : one ? "Drag to reposition" : "Drag buttons or this panel");

    const auto button = [&](Button b, int x, int y, int w, std::string label, bool on = false, bool enabled = true) {
        panel_.button(static_cast<int>(b), {x, y, w, row_height - 4}, std::move(label), on, enabled,
                      b == Button::Reset);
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
    middle(left + 24, 152, 1, "Opacity " + std::to_string(draft_->opacity()) + "%");
    button(Stronger, left + 176, row(1), 24, "+");
    button(LeftHanded, left, row(2), 2 * half + 4, "Left-handed", left_handed_);
    button(FixedStick, left, row(3), half, "Fixed stick", fixed_stick_);
    button(LookAlways, right, row(3), half, "Always LOOK", look_always_);
    button(Reset, left, row(4) + 6, third, "Reset");
    button(Cancel, left + third + 4, row(4) + 6, third, "Cancel");
    button(Done, left + 2 * (third + 4), row(4) + 6, third, "Done");
    c.paint(panel_.draw());
}

} // namespace pre2::app
