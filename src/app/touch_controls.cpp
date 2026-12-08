#include "app/touch_controls.hpp"

#include <algorithm>
#include <cmath>

namespace pre2::app {

namespace {
bool in_circle(float x, float y, float cx, float cy, float r) { return std::hypot(x - cx, y - cy) <= r; }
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
    l.jump_x = 0.75f * w;
    l.jump_y = 0.60f * h;
    l.bash_x = 0.90f * w;
    l.bash_y = 0.76f * h;
    l.button_radius = 0.11f * l.unit;
    l.pause_radius = 0.06f * l.unit;
    l.pause_x = w - 1.4f * l.pause_radius;
    l.pause_y = 1.4f * l.pause_radius;
    return l;
}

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
    float dx = f.x - base_x_, dy = f.y - base_y_;
    const float dist = std::hypot(dx, dy), r = layout_.stick_radius;
    if (dist > r && dist > 0) {   // the knob stays on the ring
        dx *= r / dist;
        dy *= r / dist;
    }
    knob_x_ = base_x_ + dx;
    knob_y_ = base_y_ + dy;
}

TouchKeys TouchControls::poll() {
    TouchKeys k;
    const bool jump = jump_held(), bash = bash_held();
    jump_tap_ = bash_tap_ = false;
    if (stick_ >= 0) {
        const float r = layout_.stick_radius;
        const float dx = knob_x_ - base_x_, dy = knob_y_ - base_y_;
        if (std::hypot(dx, dy) >= kDeadZone * r) {
            const float t = kThreshold * r;
            if (dx <= -t) k.left = true;
            else if (dx >= t) k.right = true;
            if (dy >= t) k.down = true;
            else if (dy <= -t && bash) k.up = true;   // an upward bash; walking up a slope never jumps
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
