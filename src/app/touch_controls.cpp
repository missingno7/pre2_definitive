#include "app/touch_controls.hpp"

#include <algorithm>
#include <cmath>

namespace pre2::app {

namespace {
bool in_circle(const TouchCircle& c, float x, float y, float reach) { return std::hypot(x - c.x, y - c.y) <= reach * c.r; }
}  // namespace

bool touch_hits(const TouchCircle& c, float x, float y) { return in_circle(c, x, y, 1.33f); }

namespace {
// Radius at 100%, in units of the shorter side of the screen.
constexpr float kPartRadius[kTouchParts] = {0.11f, 0.11f, 0.085f, 0.07f, 0.06f, 0.06f, 0.15f};
}  // namespace

// The buttons lie around the right thumb, measured from the corner it reaches from, so that they are
// as far apart on every screen: JUMP at its rest, BASH beside it, the strike upwards above JUMP,
// LOOK, needed only while standing, farthest. The menu is in the opposite corner: nothing for the
// thumbs is near it. The pause button is there for those who want it.
TouchSpot default_touch_spot(TouchPart p) {
    switch (p) {
        case TouchPart::Jump: return {true, true, 200, 250, 100, false};
        case TouchPart::Bash: return {true, true, 470, 330, 100, false};
        case TouchPart::BashUp: return {true, true, 230, 520, 100, false};
        case TouchPart::Look: return {true, true, 160, 760, 100, false};
        case TouchPart::Pause: return {false, false, 260, 100, 100, true};
        case TouchPart::Menu: return {false, false, 100, 100, 100, false};
        default: return {false, true, 300, 280, 100, false};
    }
}

TouchArrangement::TouchArrangement() {
    for (std::size_t i = 0; i < kTouchParts; ++i) spots[i] = default_touch_spot(static_cast<TouchPart>(i));
}

TouchLayout touch_layout(float w, float h, const TouchArrangement& a) {
    // Landscape is assumed (the game is played sideways); portrait still works, cramped.
    TouchLayout l;
    l.w = w;
    l.h = h;
    l.unit = std::min(w, h);
    l.left_handed = a.left_handed;
    l.fixed_stick = a.fixed_stick;
    const auto place = [&](TouchPart p) {
        const TouchSpot& s = a.spots[static_cast<std::size_t>(p)];
        const float r = std::min(kPartRadius[static_cast<std::size_t>(p)] * l.unit * static_cast<float>(s.size) / 100.0f, 0.5f * l.unit);
        const float dx = static_cast<float>(s.x) * l.unit / 1000.0f, dy = static_cast<float>(s.y) * l.unit / 1000.0f;
        const float x = std::clamp(s.right ? w - dx : dx, r, std::max(r, w - r));
        return TouchCircle{a.left_handed ? w - x : x, std::clamp(s.bottom ? h - dy : dy, r, std::max(r, h - r)), r};
    };
    for (std::size_t i = 0; i < kTouchButtons; ++i) {
        l.buttons[i] = place(static_cast<TouchPart>(i));
        l.hidden[i] = a.spots[i].hidden;
    }
    l.menu = place(TouchPart::Menu);
    l.stick = place(TouchPart::Stick);
    l.knob_radius = 0.47f * l.stick.r;
    l.zone_from = a.left_handed ? 0.52f * w : 0;
    l.zone_to = a.left_handed ? w : 0.48f * w;
    l.top_band = 0.16f * h;
    return l;
}

bool TouchLayout::takes_stick(float x, float y) const {
    if (fixed_stick) return std::hypot(x - stick.x, y - stick.y) <= 1.5f * stick.r;
    return x >= zone_from && x <= zone_to && y >= top_band;
}

TouchSpot touch_spot_at(const TouchLayout& l, float x, float y, const TouchSpot& from) {
    if (l.left_handed) x = l.w - x;
    TouchSpot s = from;
    s.right = x > 0.5f * l.w;
    s.bottom = y > 0.5f * l.h;
    const auto part = [&](float distance) { return static_cast<u16>(std::clamp(std::lround(1000.0f * distance / std::max(1.0f, l.unit)), 0l, static_cast<long>(TouchSpot::kMost))); };
    s.x = part(s.right ? l.w - x : x);
    s.y = part(s.bottom ? l.h - y : y);
    return s;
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

TouchButtonRect code_back_button(const TouchLayout& l) {
    const float unit = std::min(l.w, l.h), margin = 0.04f * unit;
    TouchButtonRect r{0, margin, 0.26f * unit, 0.12f * unit};
    r.x = l.menu.x > l.w / 2 ? margin : l.w - r.w - margin;
    return r;
}

// ---- gameplay -----------------------------------------------------------------------------------

void TouchControls::set_size(float w, float h) {
    if (w != layout_.w || h != layout_.h) layout_ = touch_layout(w, h, arrangement_);
    update_knob();
}

void TouchControls::set_arrangement(const TouchArrangement& a) {
    if (a == arrangement_) return;
    arrangement_ = a;
    layout_ = touch_layout(layout_.w, layout_.h, a);
    reset();
}

int TouchControls::find(u64 id) const {
    for (int i = 0; i < kFingers; ++i)
        if (fingers_[static_cast<std::size_t>(i)].used && fingers_[static_cast<std::size_t>(i)].id == id) return i;
    return -1;
}

bool TouchControls::offered(TouchButton b) const {
    if (layout_.hidden[static_cast<std::size_t>(b)]) return false;
    switch (b) {
        case TouchButton::Bash:
        case TouchButton::BashUp: return offer_.strikes;
        case TouchButton::Look: return offer_.look || arrangement_.look_always;
        default: return true;
    }
}

void TouchControls::press(std::size_t button, int finger) { buttons_[button] = {finger, false, false}; }

void TouchControls::release(std::size_t button) {
    // Released before anyone saw it pressed: it still counts once.
    buttons_[button] = {-1, false, !buttons_[button].polled};
}

void TouchControls::down(u64 id, float x, float y) {
    if (find(id) >= 0) return;
    int slot = -1;
    for (int i = 0; i < kFingers && slot < 0; ++i)
        if (!fingers_[static_cast<std::size_t>(i)].used) slot = i;
    if (slot < 0) return;
    // The nearest button within reach; buttons win over the stick where they overlap. A finger
    // that takes nothing is ignored.
    std::size_t hit = kTouchButtons;
    float nearest = 0;
    for (std::size_t b = 0; b < kTouchButtons; ++b) {
        const TouchCircle& c = layout_.buttons[b];
        if (buttons_[b].finger >= 0 || !shown(static_cast<TouchButton>(b)) || !touch_hits(c, x, y)) continue;
        const float distance = std::hypot(x - c.x, y - c.y);
        if (hit != kTouchButtons && distance >= nearest) continue;
        hit = b;
        nearest = distance;
    }
    if (hit != kTouchButtons) {
        press(hit, slot);
    } else if (stick_ < 0 && layout_.takes_stick(x, y)) {
        stick_ = slot;
        base_x_ = layout_.fixed_stick ? layout_.stick.x : x;   // floating stick: the base goes under the thumb
        base_y_ = layout_.fixed_stick ? layout_.stick.y : y;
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
    // A thumb that rolls from one button onto another lets go of the first. LOOK takes no part: it
    // is held, and must not be left or met by accident.
    constexpr std::size_t kSliding = static_cast<std::size_t>(TouchButton::Look);
    for (std::size_t from = 0; from < kSliding; ++from) {
        if (buttons_[from].finger != i) continue;
        for (std::size_t to = 0; to < kSliding; ++to) {
            if (to == from || buttons_[to].finger >= 0 || !shown(static_cast<TouchButton>(to)) || !in_circle(layout_.buttons[to], x, y, 1.0f)) continue;
            release(from);
            press(to, i);
            break;
        }
        break;
    }
    update_knob();
}

void TouchControls::up(u64 id) {
    const int i = find(id);
    if (i < 0) return;
    fingers_[static_cast<std::size_t>(i)].used = false;
    for (std::size_t b = 0; b < kTouchButtons; ++b)
        if (buttons_[b].finger == i) release(b);
    if (i == stick_) stick_ = -1;
    update_knob();
}

void TouchControls::reset() {
    fingers_ = {};
    stick_ = -1;
    buttons_ = {};
    update_knob();
}

void TouchControls::update_knob() {
    if (stick_ < 0) {
        base_x_ = knob_x_ = layout_.stick.x;
        base_y_ = knob_y_ = layout_.stick.y;
        return;
    }
    const Finger& f = fingers_[static_cast<std::size_t>(stick_)];
    float reach_x = f.x - base_x_, reach_y = f.y - base_y_;
    const float dist = std::hypot(reach_x, reach_y), r = layout_.stick.r;
    if (dist > r && dist > 0) {   // the knob stays on the ring
        reach_x *= r / dist;
        reach_y *= r / dist;
    }
    knob_x_ = base_x_ + reach_x;
    knob_y_ = base_y_ + reach_y;
}

TouchKeys TouchControls::poll() {
    TouchKeys k;
    const bool bash_up = held(TouchButton::BashUp);
    const bool jump = held(TouchButton::Jump) || bash_up, bash = held(TouchButton::Bash) || bash_up;
    k.look = held(TouchButton::Look);
    k.pause = held(TouchButton::Pause);
    for (ButtonState& b : buttons_) {
        b.polled = b.finger >= 0;
        b.tapped = false;
    }
    if (stick_ >= 0) {
        const float r = layout_.stick.r;
        const float tilt_x = knob_x_ - base_x_, tilt_y = knob_y_ - base_y_;
        if (std::hypot(tilt_x, tilt_y) >= kDeadZone * r) {
            const float t = kThreshold * r;
            if (tilt_x <= -t) k.left = true;
            else if (tilt_x >= t) k.right = true;
            if (tilt_y >= t) k.down = true;
            else if (tilt_y <= -t && (bash || offer_.flying)) k.up = true;   // the strike upwards, or climbing; walking up a slope never jumps
        }
    }
    if (jump) {
        k.up = true;
        k.down = false;   // a stray crouch must not cancel the jump or the strike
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
