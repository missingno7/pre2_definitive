#include "app/controls.hpp"

#include <definitive/bindings.hpp>
#include <definitive/key_names.hpp>
#include <definitive/pad.hpp>
#include <algorithm>
#include <iterator>

namespace pre2::app {

namespace {

constexpr PadSlot kNoButton = PadSlot::Count;

struct ActionInfo {
    const char* label;
    GameKeys game;
    std::array<Key, kBindings> keys;          // at first
    std::array<PadSlot, kBindings> buttons;   // the same
};

constexpr ActionInfo kActionInfo[] = {
    {"Move left", {Key::Left, Key::None}, {Key::Left, Key::None}, {kNoButton, kNoButton}},
    {"Move right", {Key::Right, Key::None}, {Key::Right, Key::None}, {kNoButton, kNoButton}},
    {"Crouch", {Key::Down, Key::None}, {Key::Down, Key::None}, {kNoButton, kNoButton}},
    {"Jump", {Key::Up, Key::None}, {Key::Up, Key::None}, {PadSlot::South, kNoButton}},
    {"Strike", {Key::Space, Key::None}, {Key::Space, Key::Enter}, {PadSlot::West, PadSlot::RightTrigger}},
    {"Strike up", {Key::Up, Key::Space}, {Key::None, Key::None}, {PadSlot::East, PadSlot::LeftShoulder}},
    {"Look around", {Key::Pad5, Key::None}, {Key::Pad5, Key::None}, {PadSlot::North, PadSlot::RightShoulder}},
    {"Pause", {Key::P, Key::None}, {Key::P, Key::None}, {PadSlot::Back, kNoButton}},
    {"Menu", {Key::None, Key::None}, {Key::None, Key::None}, {PadSlot::Start, kNoButton}},
};
static_assert(std::size(kActionInfo) == static_cast<std::size_t>(Action::Count));
static_assert(static_cast<std::size_t>(Action::Menu) == kKeyActions);

const ActionInfo& info(Action a) { return kActionInfo[static_cast<std::size_t>(a)]; }

struct ButtonName {
    def::PadControl control;
    const char* label[3];   // by PadStyle
};
using def::PadControl;
constexpr ButtonName kButtonNames[] = {   // by PadSlot
    {PadControl::south, {"A", "Cross", "B"}},
    {PadControl::east, {"B", "Circle", "A"}},
    {PadControl::west, {"X", "Square", "Y"}},
    {PadControl::north, {"Y", "Triangle", "X"}},
    {PadControl::back, {"Back", "Select", "Minus"}},
    {PadControl::start, {"Start", "Start", "Plus"}},
    {PadControl::left_stick, {"L stick", "L3", "L stick"}},
    {PadControl::right_stick, {"R stick", "R3", "R stick"}},
    {PadControl::left_shoulder, {"LB", "L1", "L"}},
    {PadControl::right_shoulder, {"RB", "R1", "R"}},
    {PadControl::left_trigger, {"LT", "L2", "ZL"}},
    {PadControl::right_trigger, {"RT", "R2", "ZR"}},
    {PadControl::count, {"-", "-", "-"}},
};
static_assert(std::size(kButtonNames) == kPadSlots + 1);

std::size_t button_row(Action a) { return static_cast<std::size_t>(a) - static_cast<std::size_t>(Action::Jump); }

// Read by the game's own screens (menus, map, codes), whatever the keys mean in play.
bool screen_key(Key k) {
    switch (k) {
        case Key::Up: case Key::Down: case Key::Left: case Key::Right:
        case Key::Space: case Key::Enter: case Key::N1: case Key::N2: return true;
        default: return false;
    }
}

}  // namespace

const char* action_label(Action a) { return info(a).label; }
GameKeys action_keys(Action a) { return info(a).game; }
std::array<Key, kBindings> default_keys(Action a) { return info(a).keys; }
std::array<PadSlot, kBindings> default_buttons(Action a) { return info(a).buttons; }

const char* key_name(Key k) {
    const auto* row = def::keyboard::by_pc(key_index(k));
    return row ? row->legacy : "none";
}

bool find_key(std::string_view name, Key& k) {
    if (name == "none") {
        k = Key::None;
        return true;
    }
    for (const auto& row : def::keyboard::names) {
        if (*row.legacy && name == row.legacy) {
            k = static_cast<Key>(row.pc_make);
            return true;
        }
    }
    return false;
}

std::string key_label(Key k, const KeyChars& chars) {
    if (const char c = chars[key_index(k)]; c > ' ' && c < 0x7F) return std::string(1, c);
    const auto* row = def::keyboard::by_pc(key_index(k));
    return row ? row->label : k == Key::None ? "-" : "?";
}

const char* button_name(PadSlot s, PadStyle style) { return kButtonNames[static_cast<std::size_t>(s)].label[static_cast<std::size_t>(style)]; }
const char* button_key(PadSlot s) {
    return s == kNoButton ? "none" : def::pad_control_name(kButtonNames[static_cast<std::size_t>(s)].control);
}

bool find_button(std::string_view name, PadSlot& s) {
    for (std::size_t i = 0; i < std::size(kButtonNames); ++i) {
        if (name != button_key(static_cast<PadSlot>(i))) continue;
        s = static_cast<PadSlot>(i);
        return true;
    }
    return false;
}

Key bound_key(const Settings& s, Action a, std::size_t which) { return s.keys[static_cast<std::size_t>(a)][which]; }
PadSlot bound_button(const Settings& s, Action a, std::size_t which) { return s.buttons[button_row(a)][which]; }

bool bind_key(Settings& s, Action a, std::size_t which, Key k) {
    if (!has_key(a) || (k != Key::None && !key_can_be_bound(k))) return false;
    return def::rebind(s.keys, static_cast<std::size_t>(a), which, k, Key::None);
}

bool bind_button(Settings& s, Action a, std::size_t which, PadSlot b) {
    if (!has_button(a)) return false;
    return def::rebind(s.buttons, button_row(a), which, b, kNoButton, button_row(Action::Menu));
}

Action button_action(const Settings& s, PadSlot b) {
    if (b == kNoButton) return Action::Count;
    const auto& menu = s.buttons[button_row(Action::Menu)];
    if (b == PadSlot::Start && std::all_of(menu.begin(), menu.end(), [](PadSlot m) { return m == kNoButton; })) return Action::Menu;
    if (const auto row = def::action_for(s.buttons, b, kNoButton))
        return static_cast<Action>(static_cast<std::size_t>(Action::Jump) + *row);
    return Action::Count;
}

GameKeys keyboard_keys(const Settings& s, Key k, ControlContext context) {
    const GameKeys same{k, Key::None};
    if (context == ControlContext::CodeEntry || (context == ControlContext::Screens && screen_key(k))) return same;
    if (k == Key::None) return {};
    const auto in = [k](const std::array<Key, kBindings>& keys) { return std::find(keys.begin(), keys.end(), k) != keys.end(); };
    if (const auto row = def::action_for(s.keys, k, Key::None)) {
        const auto action = static_cast<Action>(*row);
        return in(default_keys(action)) ? same : action_keys(action);   // Enter stays Enter
    }
    // A key an action had at first and has no more.
    if (context == ControlContext::Play)
        for (std::size_t i = 0; i < kKeyActions; ++i)
            if (in(default_keys(static_cast<Action>(i)))) return {};
    return same;
}

GameKeys button_keys(Action a, ControlContext context) {
    if (context == ControlContext::CodeEntry || a == Action::Menu) return {};
    // The game's own screens: every button goes on, but for those with a meaning there.
    if (context == ControlContext::Screens) return a == Action::Pause ? GameKeys{} : GameKeys{Key::Space, Key::None};
    return a == Action::Count ? GameKeys{} : action_keys(a);
}

}  // namespace pre2::app
