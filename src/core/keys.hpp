// Key identities.
//
// The original identifies keys by PC set-1 scan codes (the byte the AT keyboard controller
// delivers on port 60h; docs/specification/input.md section 3). `Key` is that identity space:
// the value of a key is its set-1 make code, 0x01..0x7F. It is not hardware emulation: there
// are no break codes, no E0 prefixes and no typematic timing here. An E0-prefixed twin has the
// identity of its unprefixed key (grey Up = keypad 8 = Key::Up; right Ctrl = Key::Ctrl; right
// Alt = Key::Alt; keypad Enter = Key::Enter), exactly as the original's key table treats them.
//
// Letters are named by the US layout position (the original's labels). On the French AZERTY
// layout the game is played with, the same *physical* key keeps its identity: Key::Q (0x10) is
// the key that carries "A" on AZERTY and is the game's "up".
#pragma once

#include "core/int.hpp"

namespace pre2 {

enum class Key : u8 {
    None = 0x00,

    Esc = 0x01,
    N1 = 0x02, N2 = 0x03, N3 = 0x04, N4 = 0x05, N5 = 0x06,
    N6 = 0x07, N7 = 0x08, N8 = 0x09, N9 = 0x0A, N0 = 0x0B,
    Minus = 0x0C, Equals = 0x0D, Backspace = 0x0E, Tab = 0x0F,

    Q = 0x10,   // game: up (AZERTY A)
    W = 0x11,   // credits gate with Ctrl+Alt (AZERTY Z)
    E = 0x12,   // intro-picture gate with Ctrl+Alt
    R = 0x13, T = 0x14, Y = 0x15, U = 0x16, I = 0x17, O = 0x18,
    P = 0x19,   // pause
    LeftBracket = 0x1A, RightBracket = 0x1B,
    Enter = 0x1C,   // fire; front end MODE request (also keypad Enter)
    Ctrl = 0x1D,    // left or right

    A = 0x1E,   // game: down (AZERTY Q)
    S = 0x1F, D = 0x20, F = 0x21, G = 0x22, H = 0x23, J = 0x24, K = 0x25,
    L = 0x26,   // game: left
    Semicolon = 0x27,   // game: right (AZERTY M)
    Apostrophe = 0x28,
    Grave = 0x29,       // game: up ("Sc29")
    LeftShift = 0x2A,
    Backslash = 0x2B,   // game: left ("Sc2B")
    Z = 0x2C, X = 0x2D, C = 0x2E, V = 0x2F, B = 0x30, N = 0x31, M = 0x32,
    Comma = 0x33, Period = 0x34, Slash = 0x35,
    RightShift = 0x36,
    PadMultiply = 0x37,
    Alt = 0x38,         // left or right
    Space = 0x39,       // fire
    CapsLock = 0x3A,

    F1 = 0x3B,   // lose a life, restart
    F2 = 0x3C,   // give up
    F3 = 0x3D,   // sound toggle
    F4 = 0x3E,   // ends button waits like fire
    F5 = 0x3F, F6 = 0x40, F7 = 0x41, F8 = 0x42, F9 = 0x43, F10 = 0x44,

    NumLock = 0x45,
    ScrollLock = 0x46,

    // The arrows and the keypad share identities: grey Up and keypad 8 are both 0x48.
    Home = 0x47, Pad7 = 0x47,
    Up = 0x48, Pad8 = 0x48,
    PageUp = 0x49, Pad9 = 0x49,
    PadMinus = 0x4A,    // game: down
    Left = 0x4B, Pad4 = 0x4B,
    Pad5 = 0x4C,        // game: look
    Right = 0x4D, Pad6 = 0x4D,
    PadPlus = 0x4E,     // game: right
    End = 0x4F, Pad1 = 0x4F,
    Down = 0x50, Pad2 = 0x50,
    PageDown = 0x51, Pad3 = 0x51,
    Insert = 0x52, Pad0 = 0x52,
    Delete = 0x53, PadPeriod = 0x53,

    IsoBackslash = 0x56,   // the extra key of ISO keyboards, left of Z
    F11 = 0x57,         // game: fire
    F12 = 0x58,

    // Identities no standard AT key produces; the game reads them as extra inputs.
    Sc74 = 0x74,        // fire
    Sc79 = 0x79,        // right
    Sc7A = 0x7A,        // left
    Sc7B = 0x7B,        // down
    Sc7C = 0x7C,        // up
    Last = 0x7F,
};

inline constexpr unsigned kKeyCount = 0x80;   // identities are 0..0x7F

constexpr unsigned key_index(Key k) { return static_cast<unsigned>(static_cast<u8>(k)); }

// A key changing state, in the identity space above. `down` repeated for a key that is already
// down is a typematic repeat (the original's keyboard sends the make code again).
struct KeyEvent {
    Key key = Key::None;
    bool down = false;
};

}  // namespace pre2
