// On-screen touch controls (docs/REUSE.md 1.11), pure math: no SDL, no game state. An idea port
// of the Python port's pre2/native/touch.py (TouchControls, MenuGestures).
//
// Gameplay: a floating, hidden analog stick in the left zone (the base is planted where the thumb
// lands; dead zone, then a per-axis threshold gives left/right/down, and up only while BASH is
// held or the hero flies, so walking up a slope never jumps); round buttons on the right for JUMP
// (up), BASH (fire), the strike upwards (up and fire) and LOOK (look around). Only buttons the hero
// can use now are there (TouchOffer, from the game's state); one under a finger stays until it is
// let go, and none ever moves. A finger slides from one of the first three to another. Menus: the whole screen is the input; a tap is one fire pulse, a vertical swipe is one
// arrow (only where the screen reads arrows). Recognition is edge-driven: a finger that goes down
// and up between two polls still counts once.
//
// Coordinates are window pixels, origin top-left. The layout is derived from the window size, so
// it follows resizes and rotation.
#pragma once

#include <array>
#include <cstddef>

#include "core/int.hpp"
#include "core/keys.hpp"

namespace pre2::app {

enum class TouchButton : u8 { Jump, Bash, BashUp, Look, Count };
inline constexpr std::size_t kTouchButtons = static_cast<std::size_t>(TouchButton::Count);

struct TouchCircle {
    float x = 0, y = 0, r = 0;
};

struct TouchLayout {
    float w = 0, h = 0, unit = 0;
    float rest_x = 0, rest_y = 0;          // where the idle stick would be (it is not drawn)
    float stick_radius = 0, knob_radius = 0;
    float left_zone_x = 0;                 // a finger at x <= this may take the stick
    float top_band = 0;                    // y < this does not take the stick (the menu corner lives here)
    std::array<TouchCircle, kTouchButtons> buttons{};
    TouchCircle menu;                      // the corner button that opens and closes the pause dialog
    const TouchCircle& button(TouchButton b) const { return buttons[static_cast<std::size_t>(b)]; }
};

TouchLayout touch_layout(float w, float h);

// Whether a finger at the point means the circle: a third more than its picture.
bool touch_hits(const TouchCircle& c, float x, float y);

// What the hero can do now.
struct TouchOffer {
    bool strikes = true;    // BASH and the strike upwards (not with the hang glider)
    bool look = false;      // standing still where the view can move
    bool flying = false;    // the hang glider in the air: up and down steer it
    bool operator==(const TouchOffer&) const = default;
};

struct TouchKeys {
    bool left = false, right = false, up = false, down = false, fire = false, look = false;
    bool operator==(const TouchKeys&) const = default;
};

class TouchControls {
public:
    static constexpr float kDeadZone = 0.28f;    // of the stick radius
    static constexpr float kThreshold = 0.34f;   // per axis, of the stick radius

    void set_size(float w, float h);
    void set_offer(const TouchOffer& offer) { offer_ = offer; }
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
    const TouchOffer& offer() const { return offer_; }
    bool held(TouchButton b) const { return buttons_[static_cast<std::size_t>(b)].finger >= 0 || buttons_[static_cast<std::size_t>(b)].tapped; }
    bool shown(TouchButton b) const { return offered(b) || held(b); }

private:
    struct Finger {
        u64 id = 0;
        float x = 0, y = 0;
        bool used = false;
    };
    struct ButtonState {
        int finger = -1;        // the finger slot that holds it
        bool polled = false;    // this press has been reported
        bool tapped = false;    // released before it was: still to be reported
    };
    static constexpr int kFingers = 10;
    int find(u64 id) const;
    bool offered(TouchButton b) const;
    void press(std::size_t button, int finger);
    void release(std::size_t button);
    void update_knob();

    TouchLayout layout_ = touch_layout(1, 1);
    std::array<Finger, kFingers> fingers_{};
    int stick_ = -1;            // the finger slot that holds the stick
    std::array<ButtonState, kTouchButtons> buttons_{};
    TouchOffer offer_;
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
