#include "app/touch_controls.hpp"

#include <algorithm>
#include <cmath>

namespace pre2::app {

namespace {
bool in_circle(float x, float y, float centre_x, float centre_y, float r) { return std::hypot(x - centre_x, y - centre_y) <= r; }
}  // namespace

TouchLayout touch_layout(float w, float h) {
    // Landscape is assumed (the game is played sideways); portrait still works, cramped. `unit`
    // keeps the controls one physical size across aspect ratios.
    TouchLayout l;
    l.w = w;
    l.h = h;
    l.unit = std::min(w, h);
    l.rest_x = 0.17f * w;
    l.rest_y = 0.72f * h;
    l.stick_radius = 0.15f * l.unit;
    l.knob_radius = 0.07f * l.unit;
    l.left_zone_x = 0.48f * w;
    l.top_band = 0.16f * h;
    // JUMP under the thumb's rest (low, at the edge), BASH up and inwards of it.
    l.jump_x = 0.90f * w;
    l.jump_y = 0.76f * h;
    l.bash_x = 0.75f * w;
    l.bash_y = 0.60f * h;
    l.button_radius = 0.11f * l.unit;
    l.pause_radius = 0.06f * l.unit;
    l.pause_x = w - 1.4f * l.pause_radius;
    l.pause_y = 1.4f * l.pause_radius;
    return l;
}

// ---- the code keypad ----------------------------------------------------------------------------

CodeKeypad code_keypad(float w, float h) {
    CodeKeypad k;
    const float unit = std::min(w, h);
    k.key_w = std::min(w / kCodeKeypadColumns, 0.13f * unit);
    k.key_h = k.key_w;
    k.gap = 0.06f * k.key_w;
    k.x0 = 0.5f * (w - kCodeKeypadColumns * k.key_w);
    k.y0 = h - 2 * k.key_h - 0.02f * h;
    return k;
}

int code_keypad_hit(const CodeKeypad& k, float x, float y) {
    if (k.key_w <= 0 || x < k.x0 || y < k.y0) return -1;
    const int col = static_cast<int>((x - k.x0) / k.key_w);
    const int row = static_cast<int>((y - k.y0) / k.key_h);
    if (col >= kCodeKeypadColumns || row >= kCodeKeypadKeys / kCodeKeypadColumns) return -1;
    return row * kCodeKeypadColumns + col;
}

Key code_keypad_key(int digit) {
    static constexpr Key keys[kCodeKeypadKeys] = {Key::N0, Key::N1, Key::N2, Key::N3, Key::N4, Key::N5, Key::N6, Key::N7,
                                                  Key::N8, Key::N9, Key::A,  Key::B,  Key::C,  Key::D,  Key::E,  Key::F};
    return digit >= 0 && digit < kCodeKeypadKeys ? keys[digit] : Key::None;
}

namespace {
// Button `i` (0 left, 1 right) of the menu pair.
TouchButtonRect menu_button(float w, float h, int i) {
    const float unit = std::min(w, h);
    const float gap = 0.04f * unit;
    TouchButtonRect r;
    r.w = std::min(0.42f * unit, 0.5f * (w - 3 * gap));
    r.h = 0.12f * unit;
    r.x = 0.5f * (w - 2 * r.w - gap) + static_cast<float>(i) * (r.w + gap);
    r.y = h - r.h - 0.03f * h;
    return r;
}
}  // namespace

TouchButtonRect menu_continue_button(float w, float h) { return menu_button(w, h, 0); }
TouchButtonRect menu_code_button(float w, float h) { return menu_button(w, h, 1); }

// ---- gameplay -----------------------------------------------------------------------------------

void TouchControls::set_size(float w, float h) {
    if (w != layout_.w || h != layout_.h) layout_ = touch_layout(w, h);
}

int TouchControls::find(u64 id) const {
    for (int i = 0; i < kFingers; ++i)
        if (fingers_[static_cast<std::size_t>(i)].used && fingers_[static_cast<std::size_t>(i)].id == id) return i;
    return -1;
}

void TouchControls::down(u64 id, float x, float y) {
    if (find(id) >= 0) return;
    int slot = -1;
    for (int i = 0; i < kFingers && slot < 0; ++i)
        if (!fingers_[static_cast<std::size_t>(i)].used) slot = i;
    if (slot < 0) return;
    // Buttons win over the stick where they overlap. A finger that takes nothing is ignored.
    const TouchLayout& l = layout_;
    if (jump_ < 0 && in_circle(x, y, l.jump_x, l.jump_y, l.button_radius)) {
        jump_ = slot;
    } else if (bash_ < 0 && in_circle(x, y, l.bash_x, l.bash_y, l.button_radius)) {
        bash_ = slot;
    } else if (stick_ < 0 && x <= l.left_zone_x && y >= l.top_band) {
        stick_ = slot;
        base_x_ = x;   // floating stick: the base goes under the thumb
        base_y_ = y;
    } else {
        return;
    }
    fingers_[static_cast<std::size_t>(slot)] = {id, x, y, true};
    update_knob();
}

void TouchControls::move(u64 id, float x, float y) {
    const int i = find(id);
    if (i < 0) return;
    fingers_[static_cast<std::size_t>(i)].x = x;
    fingers_[static_cast<std::size_t>(i)].y = y;
    update_knob();
}

void TouchControls::up(u64 id) {
    const int i = find(id);
    if (i < 0) return;
    fingers_[static_cast<std::size_t>(i)].used = false;
    // A button released before anyone saw it pressed still counts once.
    if (i == jump_) {
        jump_ = -1;
        jump_tap_ = true;
    }
    if (i == bash_) {
        bash_ = -1;
        bash_tap_ = true;
    }
    if (i == stick_) stick_ = -1;
    update_knob();
}

void TouchControls::reset() {
    fingers_ = {};
    stick_ = jump_ = bash_ = -1;
    jump_tap_ = bash_tap_ = false;
    update_knob();
}

void TouchControls::update_knob() {
    if (stick_ < 0) {
        base_x_ = knob_x_ = layout_.rest_x;
        base_y_ = knob_y_ = layout_.rest_y;
        return;
    }
    const Finger& f = fingers_[static_cast<std::size_t>(stick_)];
    float reach_x = f.x - base_x_, reach_y = f.y - base_y_;
    const float dist = std::hypot(reach_x, reach_y), r = layout_.stick_radius;
    if (dist > r && dist > 0) {   // the knob stays on the ring
        reach_x *= r / dist;
        reach_y *= r / dist;
    }
    knob_x_ = base_x_ + reach_x;
    knob_y_ = base_y_ + reach_y;
}

TouchKeys TouchControls::poll() {
    TouchKeys k;
    const bool jump = jump_held(), bash = bash_held();
    jump_tap_ = bash_tap_ = false;
    if (stick_ >= 0) {
        const float r = layout_.stick_radius;
        const float tilt_x = knob_x_ - base_x_, tilt_y = knob_y_ - base_y_;
        if (std::hypot(tilt_x, tilt_y) >= kDeadZone * r) {
            const float t = kThreshold * r;
            if (tilt_x <= -t) k.left = true;
            else if (tilt_x >= t) k.right = true;
            if (tilt_y >= t) k.down = true;
            else if (tilt_y <= -t && bash) k.up = true;   // an upward bash; walking up a slope never jumps
        }
    }
    if (jump) {
        k.up = true;
        k.down = false;   // a stray crouch must not cancel the jump
    }
    if (bash) k.fire = true;
    return k;
}

// ---- menus --------------------------------------------------------------------------------------

void MenuGestures::down(u64 id, float, float y) {
    if (owned_) return;
    owned_ = true;
    owner_ = id;
    start_y_ = y;
    swiped_ = false;
}

void MenuGestures::move(u64 id, float, float y, float w, float h) {
    if (!owned_ || id != owner_ || swiped_ || !swipe_) return;
    const float dy = y - start_y_;
    if (std::fabs(dy) >= kSwipeFraction * std::min(w, h)) {
        pending_.arrow = dy > 0 ? 1 : -1;
        swiped_ = true;   // one arrow per gesture, and the lift does not also fire
    }
}

void MenuGestures::up(u64 id) {
    if (!owned_ || id != owner_) return;
    if (!swiped_) pending_.fire = true;
    owned_ = false;
    swiped_ = false;
}

void MenuGestures::reset() {
    owned_ = swiped_ = false;
    pending_ = {};
}

MenuGestures::Result MenuGestures::poll() {
    const Result r = pending_;
    pending_ = {};
    return r;
}

}  // namespace pre2::app
