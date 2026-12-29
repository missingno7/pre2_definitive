// The editor of the touch controls: over the frozen picture of the game every control is dragged to
// its place, made smaller or larger, hidden or shown. A panel in the middle, which can be dragged as
// well, has the rest. Model and drawing, no SDL; app::Host gives it one finger.
//
// Nobody can lock himself out: the menu button cannot be hidden, no control can lie on another or
// leave the screen, and hidden ones stay faintly visible here. Nothing changes before finish(true).
#pragma once

#include <cstddef>

#include "app/settings.hpp"
#include "app/touch_controls.hpp"
#include "app/ui_canvas.hpp"

namespace pre2::app {

struct TouchPartLook {
    bool held = false;
    bool flying = false;     // JUMP climbs then
    bool faint = false;      // hidden, in the editor
    bool chosen = false;     // the same
    int opacity = 60;        // percent (Settings::touch_opacity)
};
// Draws a control at window pixels `at`; `k`: canvas pixels for one of the window.
void draw_touch_part(UiCanvas& canvas, TouchPart part, const TouchCircle& at, double k, const TouchPartLook& look);

class TouchEditor {
public:
    void open(const Settings& s, float w, float h);
    void set_size(float w, float h);
    bool is_open() const { return open_; }
    // Closes it. `keep`: `s` gets the arrangement; returns whether that changed anything.
    bool finish(bool keep, Settings& s);

    // One finger, window pixels; `scale`: window pixels for one of the canvas.
    enum class Result : u8 { Open, Done, Cancel };
    void down(float x, float y, int scale);
    void move(float x, float y);
    Result up(float x, float y);
    void lost();   // the finger is gone without being lifted

    void draw(UiCanvas& canvas, int scale);

    const TouchArrangement& arrangement() const { return now_; }
    const TouchLayout& layout() const { return layout_; }
    TouchPart chosen() const { return chosen_; }   // Count: none

    // What the panel's buttons do.
    enum class Button : u8 { Smaller, Larger, Hide, Fainter, Stronger, LeftHanded, FixedStick, LookAlways, Reset, Cancel, Done, Count };
    Result press(Button b);
    Rect button_rect(Button b) const { return buttons_[static_cast<std::size_t>(b)]; }   // canvas pixels, of the last draw()

private:
    static constexpr std::size_t kButtons = static_cast<std::size_t>(Button::Count);
    enum class Drag : u8 { None, Part, Panel, Button };

    TouchSpot& spot(TouchPart p) { return now_.spots[static_cast<std::size_t>(p)]; }
    const TouchSpot& spot(TouchPart p) const { return now_.spots[static_cast<std::size_t>(p)]; }
    bool on_screen(TouchPart p) const { return p != TouchPart::Stick || now_.fixed_stick; }   // to be arranged at all
    bool solid(TouchPart p) const { return on_screen(p) && !spot(p).hidden; }                 // others keep away from it
    void refresh() { layout_ = touch_layout(layout_.w, layout_.h, now_); }
    bool free_at(TouchPart p, float x, float y) const;
    void drag_part(float x, float y);
    bool part_them();   // moves controls apart that touch each other; false: there is no room
    bool try_change(const TouchArrangement& next);
    void resize(int by);

    bool open_ = false;
    TouchArrangement now_;
    int opacity_ = 60;
    TouchLayout layout_ = touch_layout(1, 1);
    TouchPart chosen_ = TouchPart::Count;
    const char* note_ = nullptr;

    Drag drag_ = Drag::None;
    bool moved_ = false;                    // far enough to be meant
    float down_x_ = 0, down_y_ = 0;
    float grip_x_ = 0, grip_y_ = 0;         // from the finger to the centre of what it drags
    Button pressed_ = Button::Count;
    int scale_ = 1;
    int panel_dx_ = 0, panel_dy_ = 0;       // from the middle, canvas pixels
    Rect panel_{};
    Rect buttons_[kButtons]{};
};

}  // namespace pre2::app
