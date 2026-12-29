// On-screen touch controls (docs/REUSE.md 1.11), pure math: no SDL, no game state. An idea port
// of the Python port's pre2/native/touch.py (TouchControls, MenuGestures).
//
// Gameplay: a floating, hidden analog stick in the left zone (the base is planted where the thumb
// lands; dead zone, then a per-axis threshold gives left/right/down, and up only while BASH is
// held or the hero flies, so walking up a slope never jumps); round buttons on the right for JUMP
// (up), BASH (fire), the strike upwards (up and fire) and LOOK (look around). Only buttons the hero
// can use now are there (TouchOffer, from the game's state); one under a finger stays until it is
// let go, and none ever moves by itself. A finger slides from one of the first three to another.
// Menus: the whole screen is the input; a tap is one fire pulse, a vertical swipe is one arrow (only
// where the screen reads arrows). Recognition is edge-driven: a finger that goes down and up between
// two polls still counts once.
//
// The player arranges the controls (TouchArrangement, app/touch_editor.hpp): each has a corner of the
// screen that it keeps its distance from, in units of the screen's shorter side, a size, and may be
// hidden. So an arrangement fits every screen. Coordinates are window pixels, origin top-left.
#pragma once

#include <array>
#include <cstddef>

#include "core/int.hpp"
#include "core/keys.hpp"

namespace pre2::app {

enum class TouchButton : u8 { Jump, Bash, BashUp, Look, Pause, Count };
inline constexpr std::size_t kTouchButtons = static_cast<std::size_t>(TouchButton::Count);
// What can be arranged: the buttons (the same values), the menu corner, the stick.
enum class TouchPart : u8 { Jump, Bash, BashUp, Look, Pause, Menu, Stick, Count };
inline constexpr std::size_t kTouchParts = static_cast<std::size_t>(TouchPart::Count);

// The place of one control.
struct TouchSpot {
    static constexpr int kMost = 4000, kMinSize = 60, kMaxSize = 200;
    bool right = false, bottom = false;   // the corner
    u16 x = 0, y = 0;                     // from it to the centre, thousandths of the shorter side
    u8 size = 100;                        // percent
    bool hidden = false;                  // never the menu
    bool operator==(const TouchSpot&) const = default;
};
TouchSpot default_touch_spot(TouchPart p);

struct TouchArrangement {
    std::array<TouchSpot, kTouchParts> spots;
    bool left_handed = false;   // everything mirrored; the spots stay as they are for the right hand
    bool fixed_stick = false;   // the stick has a place (its spot) and is always seen; otherwise it comes to the thumb
    bool look_always = false;   // LOOK does not wait until it is of use
    TouchArrangement();
    bool operator==(const TouchArrangement&) const = default;
};

struct TouchCircle {
    float x = 0, y = 0, r = 0;
};

struct TouchLayout {
    float w = 0, h = 0, unit = 0;
    std::array<TouchCircle, kTouchButtons> buttons{};
    std::array<bool, kTouchButtons> hidden{};
    TouchCircle menu;                      // the button that opens and closes the pause dialog
    TouchCircle stick;                     // its place when it is fixed; its size always
    float knob_radius = 0;
    bool fixed_stick = false, left_handed = false;
    float zone_from = 0, zone_to = 0;      // a finger between these x may take a stick that is not fixed
    float top_band = 0;                    // y < this does not (the menu corner lives here)
    const TouchCircle& button(TouchButton b) const { return buttons[static_cast<std::size_t>(b)]; }
    const TouchCircle& part(TouchPart p) const { return p == TouchPart::Menu ? menu : p == TouchPart::Stick ? stick : buttons[static_cast<std::size_t>(p)]; }
    bool takes_stick(float x, float y) const;
};

TouchLayout touch_layout(float w, float h, const TouchArrangement& arrangement = {});
// The spot whose centre is at the point (kept inside the screen), with the size and visibility of `from`.
TouchSpot touch_spot_at(const TouchLayout& layout, float x, float y, const TouchSpot& from);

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
    bool left = false, right = false, up = false, down = false, fire = false, look = false, pause = false;
    bool operator==(const TouchKeys&) const = default;
};

class TouchControls {
public:
    static constexpr float kDeadZone = 0.28f;    // of the stick radius
    static constexpr float kThreshold = 0.34f;   // per axis, of the stick radius

    void set_size(float w, float h);
    void set_arrangement(const TouchArrangement& a);   // drops every finger when it changes something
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

    TouchArrangement arrangement_;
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
// BACK on the level-code screen, in the upper corner that the menu button leaves free.
struct TouchLayout;
TouchButtonRect code_back_button(const TouchLayout& layout);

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
