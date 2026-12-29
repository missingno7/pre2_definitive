#include "app/controls.hpp"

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

struct KeyName {
    Key key;
    const char* name;    // in the settings file
    const char* label;   // on the screen
};

constexpr KeyName kKeyNames[] = {
    {Key::None, "none", "-"},
    {Key::Esc, "esc", "Esc"},
    {Key::N1, "1", "1"}, {Key::N2, "2", "2"}, {Key::N3, "3", "3"}, {Key::N4, "4", "4"}, {Key::N5, "5", "5"},
    {Key::N6, "6", "6"}, {Key::N7, "7", "7"}, {Key::N8, "8", "8"}, {Key::N9, "9", "9"}, {Key::N0, "0", "0"},
    {Key::Minus, "minus", "-"}, {Key::Equals, "equals", "="}, {Key::Backspace, "backspace", "Backspace"}, {Key::Tab, "tab", "Tab"},
    {Key::Q, "q", "Q"}, {Key::W, "w", "W"}, {Key::E, "e", "E"}, {Key::R, "r", "R"}, {Key::T, "t", "T"},
    {Key::Y, "y", "Y"}, {Key::U, "u", "U"}, {Key::I, "i", "I"}, {Key::O, "o", "O"}, {Key::P, "p", "P"},
    {Key::LeftBracket, "left_bracket", "["}, {Key::RightBracket, "right_bracket", "]"},
    {Key::Enter, "enter", "Enter"}, {Key::Ctrl, "ctrl", "Ctrl"},
    {Key::A, "a", "A"}, {Key::S, "s", "S"}, {Key::D, "d", "D"}, {Key::F, "f", "F"}, {Key::G, "g", "G"},
    {Key::H, "h", "H"}, {Key::J, "j", "J"}, {Key::K, "k", "K"}, {Key::L, "l", "L"},
    {Key::Semicolon, "semicolon", ";"}, {Key::Apostrophe, "apostrophe", "'"}, {Key::Grave, "grave", "`"},
    {Key::LeftShift, "left_shift", "Left Shift"}, {Key::Backslash, "backslash", "\\"},
    {Key::Z, "z", "Z"}, {Key::X, "x", "X"}, {Key::C, "c", "C"}, {Key::V, "v", "V"}, {Key::B, "b", "B"},
    {Key::N, "n", "N"}, {Key::M, "m", "M"},
    {Key::Comma, "comma", ","}, {Key::Period, "period", "."}, {Key::Slash, "slash", "/"},
    {Key::RightShift, "right_shift", "Right Shift"}, {Key::PadMultiply, "keypad_multiply", "Keypad *"},
    {Key::Alt, "alt", "Alt"}, {Key::Space, "space", "Space"}, {Key::CapsLock, "caps_lock", "Caps Lock"},
    {Key::F1, "f1", "F1"}, {Key::F2, "f2", "F2"}, {Key::F3, "f3", "F3"}, {Key::F4, "f4", "F4"}, {Key::F5, "f5", "F5"},
    {Key::F6, "f6", "F6"}, {Key::F7, "f7", "F7"}, {Key::F8, "f8", "F8"}, {Key::F9, "f9", "F9"}, {Key::F10, "f10", "F10"},
    {Key::NumLock, "num_lock", "Num Lock"}, {Key::ScrollLock, "scroll_lock", "Scroll Lock"},
    {Key::Home, "home", "Home"}, {Key::Up, "up", "Up"}, {Key::PageUp, "page_up", "Page Up"},
    {Key::PadMinus, "keypad_minus", "Keypad -"}, {Key::Left, "left", "Left"}, {Key::Pad5, "keypad_5", "Keypad 5"},
    {Key::Right, "right", "Right"}, {Key::PadPlus, "keypad_plus", "Keypad +"}, {Key::End, "end", "End"},
    {Key::Down, "down", "Down"}, {Key::PageDown, "page_down", "Page Down"}, {Key::Insert, "insert", "Insert"},
    {Key::Delete, "delete", "Delete"}, {Key::IsoBackslash, "iso_backslash", "<"}, {Key::F11, "f11", "F11"}, {Key::F12, "f12", "F12"},
};

struct ButtonName {
    const char* key;
    const char* label[3];   // by PadStyle
};
constexpr ButtonName kButtonNames[] = {   // by PadSlot
    {"south", {"A", "Cross", "B"}},
    {"east", {"B", "Circle", "A"}},
    {"west", {"X", "Square", "Y"}},
    {"north", {"Y", "Triangle", "X"}},
    {"back", {"Back", "Select", "Minus"}},
    {"start", {"Start", "Start", "Plus"}},
    {"left_stick", {"L stick", "L3", "L stick"}},
    {"right_stick", {"R stick", "R3", "R stick"}},
    {"left_shoulder", {"LB", "L1", "L"}},
    {"right_shoulder", {"RB", "R1", "R"}},
    {"left_trigger", {"LT", "L2", "ZL"}},
    {"right_trigger", {"RT", "R2", "ZR"}},
    {"none", {"-", "-", "-"}},
};
static_assert(std::size(kButtonNames) == kPadSlots + 1);

std::size_t button_row(Action a) { return static_cast<std::size_t>(a) - static_cast<std::size_t>(Action::Jump); }

// Puts `value` at `at`; the place that had it gets what was there.
template <class T, std::size_t N>
void change_places(std::array<std::array<T, kBindings>, N>& all, T& at, T value, T none) {
    const T old = at;
    if (value != none)
        for (auto& row : all)
            for (T& other : row)
                if (other == value) other = old;
    at = value;
}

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
    for (const KeyName& n : kKeyNames)
        if (n.key == k) return n.name;
    return "none";
}

bool find_key(std::string_view name, Key& k) {
    for (const KeyName& n : kKeyNames) {
        if (name != n.name) continue;
        k = n.key;
        return true;
    }
    return false;
}

std::string key_label(Key k, const KeyChars& chars) {
    if (const char c = chars[key_index(k)]; c > ' ' && c < 0x7F) return std::string(1, c);
    for (const KeyName& n : kKeyNames)
        if (n.key == k) return n.label;
    return "?";
}

const char* button_name(PadSlot s, PadStyle style) { return kButtonNames[static_cast<std::size_t>(s)].label[static_cast<std::size_t>(style)]; }
const char* button_key(PadSlot s) { return kButtonNames[static_cast<std::size_t>(s)].key; }

bool find_button(std::string_view name, PadSlot& s) {
    for (std::size_t i = 0; i < std::size(kButtonNames); ++i) {
        if (name != kButtonNames[i].key) continue;
        s = static_cast<PadSlot>(i);
        return true;
    }
    return false;
}

Key bound_key(const Settings& s, Action a, std::size_t which) { return s.keys[static_cast<std::size_t>(a)][which]; }
PadSlot bound_button(const Settings& s, Action a, std::size_t which) { return s.buttons[button_row(a)][which]; }

bool bind_key(Settings& s, Action a, std::size_t which, Key k) {
    if (!has_key(a) || (k != Key::None && !key_can_be_bound(k))) return false;
    change_places(s.keys, s.keys[static_cast<std::size_t>(a)][which], k, Key::None);
    return true;
}

bool bind_button(Settings& s, Action a, std::size_t which, PadSlot b) {
    if (!has_button(a)) return false;
    auto changed = s.buttons;
    change_places(changed, changed[button_row(a)][which], b, kNoButton);
    const auto& menu = changed[button_row(Action::Menu)];
    if (std::all_of(menu.begin(), menu.end(), [](PadSlot m) { return m == kNoButton; })) return false;
    s.buttons = changed;
    return true;
}

Action button_action(const Settings& s, PadSlot b) {
    if (b == kNoButton) return Action::Count;
    const auto& menu = s.buttons[button_row(Action::Menu)];
    if (b == PadSlot::Start && std::all_of(menu.begin(), menu.end(), [](PadSlot m) { return m == kNoButton; })) return Action::Menu;
    for (std::size_t i = 0; i < kButtonActions; ++i)
        if (std::find(s.buttons[i].begin(), s.buttons[i].end(), b) != s.buttons[i].end()) return static_cast<Action>(static_cast<std::size_t>(Action::Jump) + i);
    return Action::Count;
}

GameKeys keyboard_keys(const Settings& s, Key k, ControlContext context) {
    const GameKeys same{k, Key::None};
    if (context == ControlContext::CodeEntry || (context == ControlContext::Screens && screen_key(k))) return same;
    if (k == Key::None) return {};
    const auto in = [k](const std::array<Key, kBindings>& keys) { return std::find(keys.begin(), keys.end(), k) != keys.end(); };
    for (std::size_t i = 0; i < kKeyActions; ++i)
        if (in(s.keys[i])) return in(default_keys(static_cast<Action>(i))) ? same : action_keys(static_cast<Action>(i));   // Enter stays Enter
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
