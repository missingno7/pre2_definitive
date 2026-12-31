// The editor of the touch controls: over the frozen picture of the game every control is dragged to
// its place, made smaller or larger, hidden or shown. A panel in the middle, which can be dragged as
// well, has the rest. Model and drawing, no SDL; app::Host gives it one finger.
//
// Nobody can lock himself out: the menu button cannot be hidden, no control can lie on another or
// leave the screen, and hidden ones stay faintly visible here. Nothing changes before finish(true).
#pragma once

#include <cstddef>
#include <definitive/touch_panel.hpp>

#include "app/settings.hpp"
#include "app/touch_controls.hpp"
#include <definitive/ui_canvas.hpp>

namespace pre2::app {

struct TouchPartLook {
    bool held = false;
    bool flying = false;     // JUMP climbs then
    bool faint = false;      // hidden, in the editor
    bool chosen = false;     // the same
    int opacity = 60;        // percent (Settings::touch_opacity)
};
// Draws a control at window pixels `at`; `k`: canvas pixels for one of the window.
void draw_touch_part(def::Canvas8& canvas, TouchPart part, const TouchCircle& at, double k, const TouchPartLook& look);

class TouchEditor {
public:
    void open(const Settings& s, float w, float h);
    void set_size(float w, float h);
    bool is_open() const { return draft_ && draft_->editing(); }
    // Closes it. `keep`: `s` gets the arrangement; returns whether that changed anything.
    bool finish(bool keep, Settings& s);

    // One finger, window pixels; `scale`: window pixels for one of the canvas.
    enum class Result : u8 { Open, Done, Cancel };
    void down(float x, float y, int scale);
    void move(float x, float y);
    Result up(float x, float y);
    void lost();   // the finger is gone without being lifted

    void draw(def::Canvas8& canvas, int scale);

    TouchArrangement arrangement() const;
    const TouchLayout& layout() const { return layout_; }
    TouchPart chosen() const { return chosen_; }   // Count: none

    // What the panel's buttons do.
    enum class Button : u8 { Smaller, Larger, Hide, Fainter, Stronger, LeftHanded, FixedStick, LookAlways, Reset, Cancel, Done, Count };
    Result press(Button b);
    def::Box button_rect(Button b) const { return panel_.bounds(static_cast<int>(b)); }   // canvas pixels, of the last draw()

private:
    enum class Drag : u8 { None, Part, Panel };

    const TouchSpot& spot(TouchPart p) const { return draft_->anchors()[static_cast<std::size_t>(p)]; }
    bool on_screen(TouchPart p) const { return p != TouchPart::Stick || fixed_stick_; }
    void refresh() { layout_ = touch_layout(layout_.w, layout_.h, arrangement()); }
    static std::array<bool, kTouchParts> obstacles(const TouchArrangement& settings);
    void drag_part(float x, float y);
    bool try_change(const TouchArrangement& next);
    void resize(int by);

    std::optional<def::TouchLayout> draft_;
    bool left_handed_{}, fixed_stick_{}, look_always_{};
    TouchLayout layout_ = touch_layout(1, 1);
    TouchPart chosen_ = TouchPart::Count;
    const char* note_ = nullptr;

    Drag drag_ = Drag::None;
    bool moved_ = false;                    // far enough to be meant
    float down_x_ = 0, down_y_ = 0;
    float grip_x_ = 0, grip_y_ = 0;         // from the finger to the centre of what it drags
    int scale_ = 1;
    def::TouchPanel panel_;
};

} // namespace pre2::app
