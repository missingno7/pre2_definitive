// The player's controls: which key of the keyboard and which gamepad button asks for which action,
// and what each gives the game (always keys of the original). The settings hold the bindings, the
// settings overlay edits them by action, app::Host routes the devices through them.
//
// Every action has a primary and a secondary key, and likewise buttons. The original's other keys
// (F11 for a strike, the letters of its French keyboard) keep working in play unless an action took
// them. The game's own screens always understand the arrows, Space, Enter and the digits; an
// action's key works there as well unless it is one of those. While a level code is typed nothing is
// translated. The gamepad's d-pad and left stick always move.
#pragma once

#include <array>
#include <string>
#include <string_view>

#include "app/settings.hpp"

namespace pre2::app {

const char* action_label(Action a);

// The game's keys an action holds down, in the order they are pressed (Key::None: unused).
using GameKeys = std::array<Key, 2>;
GameKeys action_keys(Action a);
constexpr bool has_key(Action a) { return a < Action::Menu; }   // the menu's key is F10, always
constexpr bool has_button(Action a) { return a >= Action::Jump && a < Action::Count; }
std::array<Key, kBindings> default_keys(Action a);
std::array<PadSlot, kBindings> default_buttons(Action a);

// ---- names --------------------------------------------------------------------------------------

// A key's name in the settings file ("space", "a": the letter's place on a US keyboard) and back.
const char* key_name(Key k);
bool find_key(std::string_view name, Key& k);
// The characters the keys carry on the player's own keyboard, 0 where it has none in ASCII.
using KeyChars = std::array<char, kKeyCount>;
std::string key_label(Key k, const KeyChars& chars);
// Esc (leaves a menu, ends the program) and F10 (the settings) keep their meaning.
constexpr bool key_can_be_bound(Key k) { return k != Key::None && k != Key::Esc && k != Key::F10; }

// What is printed on the buttons. The names are by position, so "South" is A, Cross or B.
enum class PadStyle : u8 { Xbox, PlayStation, Nintendo };
const char* button_name(PadSlot s, PadStyle style);   // "-" for none
// A button's name in the settings file ("south", "none") and back.
const char* button_key(PadSlot s);
bool find_button(std::string_view name, PadSlot& s);

// ---- bindings -----------------------------------------------------------------------------------

// Makes the key or button the primary (which 0) or secondary (1) one of `a`; none clears it. Where it
// was before, the one it replaces goes: the two change places. False, and nothing changed, when it
// cannot be bound or the menu would be left without a button.
bool bind_key(Settings& s, Action a, std::size_t which, Key k);
bool bind_button(Settings& s, Action a, std::size_t which, PadSlot b);
Key bound_key(const Settings& s, Action a, std::size_t which);
PadSlot bound_button(const Settings& s, Action a, std::size_t which);

// What the button asks for (Count: nothing). Start opens the menu when no button is set to do it.
Action button_action(const Settings& s, PadSlot b);

// Where the game is, as far as the controls differ.
enum class ControlContext : u8 { Play, Screens, CodeEntry };
GameKeys keyboard_keys(const Settings& s, Key k, ControlContext context);
GameKeys button_keys(Action a, ControlContext context);

}  // namespace pre2::app
