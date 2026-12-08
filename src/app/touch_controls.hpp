// On-screen touch controls (docs/REUSE.md 1.11), pure math: no SDL, no game state. An idea port
// of the Python port's pre2/native/touch.py (TouchControls, MenuGestures).
//
// Gameplay: a floating, hidden analog stick in the left zone (the base is planted where the thumb
// lands; dead zone, then a per-axis threshold gives left/right/down, and up only while BASH is
// held so walking up a slope never jumps); JUMP (the up key) and BASH (fire) round buttons on the
// right. Menus: the whole screen is the input; a tap is one fire pulse, a vertical swipe is one
// arrow (only where the screen reads arrows). Recognition is edge-driven: a finger that goes down
// and up between two polls still counts once.
//
// Coordinates are window pixels, origin top-left. The layout is derived from the window size, so
// it follows resizes and rotation.
#pragma once

#include <array>

#include "core/int.hpp"
#include "core/keys.hpp"

namespace pre2::app {

struct TouchLayout {
    float w = 0, h = 0, unit = 0;
    float rest_x = 0, rest_y = 0;          // where the idle stick would be (it is not drawn)
    float stick_radius = 0, knob_radius = 0;
    float left_zone_x = 0;                 // a finger at x <= this may take the stick
    float top_band = 0;                    // y < this is not a control (the pause corner lives here)
    float jump_x = 0, jump_y = 0, bash_x = 0, bash_y = 0, button_radius = 0;
    float pause_x = 0, pause_y = 0, pause_radius = 0;   // the pause corner button
};

TouchLayout touch_layout(float w, float h);

struct TouchKeys {
    bool left = false, right = false, up = false, down = false, fire = false;
    bool operator==(const TouchKeys&) const = default;
};

class TouchControls {
public:
    static constexpr float kDeadZone = 0.28f;    // of the stick radius
    static constexpr float kThreshold = 0.34f;   // per axis, of the stick radius

    void set_size(float w, float h);
    void down(u64 id, float x, float y);
    void move(u64 id, float x, float y);
    void up(u64 id);
    void reset();   // drops every finger (pause, focus loss, context change)

    // The keys held now. A button pressed and released since the last poll counts as held for
    // this poll.
    TouchKeys poll();

    // Render model.
    const TouchLayout& layout() const { return layout_; }
    bool stick_active() const { return stick_ >= 0; }
    float base_x() const { return base_x_; }
    float base_y() const { return base_y_; }
    float knob_x() const { return knob_x_; }
    float knob_y() const { return knob_y_; }
    bool jump_held() const { return jump_ >= 0 || jump_tap_; }
    bool bash_held() const { return bash_ >= 0 || bash_tap_; }

private:
    struct Finger {
        u64 id = 0;
        float x = 0, y = 0;
        bool used = false;
    };
    static constexpr int kFingers = 10;
    int find(u64 id) const;
    void update_knob();

    TouchLayout layout_ = touch_layout(1, 1);
    std::array<Finger, kFingers> fingers_{};
    int stick_ = -1, jump_ = -1, bash_ = -1;   // finger slots owning each control
    bool jump_tap_ = false, bash_tap_ = false; // released since the last poll, not yet reported
    float base_x_ = 0, base_y_ = 0, knob_x_ = 0, knob_y_ = 0;
};

// The keypad of the level-code screen, which reads the keys 0..9 and A..F and has no other way
// to be typed on a touch screen: 16 keys in two rows of eight along the bottom of the window.
struct CodeKeypad {
    float x0 = 0, y0 = 0;          // top-left of key 0
    float key_w = 0, key_h = 0;    // one key's cell
    float gap = 0;                 // margin inside a cell on every side
};
inline constexpr int kCodeKeypadKeys = 16;
inline constexpr int kCodeKeypadColumns = 8;

CodeKeypad code_keypad(float w, float h);
// The key (0..15 = the hex digit) under the point, or -1.
int code_keypad_hit(const CodeKeypad& k, float x, float y);
// The keyboard key the code screen reads as that digit (CodeScanCharTable).
Key code_keypad_key(int digit);
inline constexpr char kCodeKeypadLabels[kCodeKeypadKeys + 1] = "0123456789ABCDEF";

// The buttons of the menu picture (the menu reads the keys 1 and 2; a tap anywhere is the menu's
// own Space, which starts a game, so the code screen needs a control of its own): CONTINUE (the
// level select) on the left and PASSWORD on the right, the same size, side by side at the bottom.
struct TouchButtonRect {
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};
TouchButtonRect menu_continue_button(float w, float h);
TouchButtonRect menu_code_button(float w, float h);

// Menu gestures. One finger owns a gesture at a time (the first down).
class MenuGestures {
public:
    static constexpr float kSwipeFraction = 0.06f;   // of min(w, h)

    struct Result {
        bool fire = false;
        int arrow = 0;   // -1 up, +1 down
    };

    void set_swipe(bool enabled) { swipe_ = enabled; }
    void down(u64 id, float x, float y);
    void move(u64 id, float x, float y, float w, float h);
    void up(u64 id);
    void reset();
    // What happened since the last poll: at most one tap and one arrow.
    Result poll();

private:
    bool owned_ = false, swiped_ = false, swipe_ = false;
    u64 owner_ = 0;
    float start_y_ = 0;
    Result pending_;
};

}  // namespace pre2::app
