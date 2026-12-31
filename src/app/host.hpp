// Host: what stands between the player's devices and a GameSession. Settings in force, the
// settings overlay and the pause dialog, the touch controls, and the routing of keys. No SDL:
// the shell turns platform events into the plain inputs below.
//
// Rules (docs/REUSE.md 1.10-1.12):
//  - The game gets key events only. Keyboard and gamepad (through the player's bindings,
//    app/controls.hpp) and touch are merged per key: down when the first source presses it, up when the last
//    releases it.
//  - While the overlay or the pause dialog is open the game is paused: logical time does not
//    advance, the wall time that passes is dropped (no catch-up afterwards), and no key reaches
//    the game. A key the game holds that is released meanwhile gets its release on resume; a
//    key pressed during the pause never reaches the game.
//  - Settings change presentation, window, audio output and input mapping only.
//  - The level select (CONTINUE) starts a level the way a player with a keyboard would: the code
//    macro presses the menu's key 2 and types the level's code into the game's ENTER CODE screen
//    as ordinary key events (expert level 10, which has no code of its own, takes the screen's
//    own three-rejections sequence). Progress (the furthest level reached per mode) is recorded from the
//    scenes the game shows, never from inside the simulation.
#pragma once

#include <array>
#include <optional>
#include <span>
#include <vector>

#include <definitive/touch.hpp>
#include <definitive/bindings.hpp>

#include "app/controls.hpp"
#include "app/game_session.hpp"
#include "app/level_select.hpp"
#include "app/overlay.hpp"
#include "app/progress.hpp"
#include "app/settings.hpp"
#include "app/touch_controls.hpp"
#include "app/touch_editor.hpp"
#include "app/ui_canvas.hpp"

namespace pre2::app {

struct HostOptions {
    bool touch = false;            // show touch controls immediately on a touchscreen or with --touch
    bool pad_first = false;        // a console: its buttons are at hand, touch controls appear with the first touch
    bool windowed = true;          // the program has a window to size (false on Android)
    bool audio_available = true;
    bool vsync_supported = true;
    bool direct_start = false;     // the session started in a level (--level): progress is not recorded
};

// A gamepad's controls: the d-pad, the left stick, the buttons (South.. in the order of PadSlot).
enum class PadInput : u8 {
    Up, Down, Left, Right, StickUp, StickDown, StickLeft, StickRight,
    South, East, West, North, Back, Start, LeftStick, RightStick, LeftShoulder, RightShoulder, LeftTrigger, RightTrigger,
    Guide, Count
};
constexpr def::PadControl pad_control(PadInput input) {
    if (input == PadInput::Guide) return def::PadControl::guide;
    if (input == PadInput::Count) return def::PadControl::count;
    return static_cast<def::PadControl>(static_cast<int>(input) + (input >= PadInput::Start));
}
constexpr PadInput pad_input(def::PadControl control) {
    if (control == def::PadControl::guide) return PadInput::Guide;
    if (control == def::PadControl::count) return PadInput::Count;
    return static_cast<PadInput>(static_cast<int>(control) - (control >= def::PadControl::start));
}
inline constexpr std::size_t kPadInputs = static_cast<std::size_t>(PadInput::Count);
inline constexpr PadInput pad_input(PadSlot s) { return static_cast<PadInput>(static_cast<unsigned>(PadInput::South) + static_cast<unsigned>(s)); }
// None (PadSlot::Count) for the directions and Guide.
inline constexpr PadSlot pad_slot(PadInput p) {
    return p >= PadInput::South && p < PadInput::Guide ? static_cast<PadSlot>(static_cast<unsigned>(p) - static_cast<unsigned>(PadInput::South)) : PadSlot::Count;
}

struct PointerInput {
    enum class Phase : u8 { Down, Move, Up, Cancel };
    Phase phase = Phase::Down;
    u64 id = 0;
    float x = 0, y = 0;   // window pixels
    bool finger = false;  // only real contact can reveal a previously unknown touchscreen
};

// Overlay in window / scale units. The selected backend receives straight-alpha
// ARGB pixels or drawing commands. The version tracks changes to bitmap uploads.
using UiLayer = def::UiLayer;

class Host {
public:
    static constexpr LogicalDuration kPulse = LogicalDuration::from_ns(100'000'000);   // one touch tap
    static constexpr LogicalDuration kLookDelay = LogicalDuration::from_ns(400'000'000);   // of rest before LOOK is offered

    // Without a progress store the host keeps one in memory.
    Host(GameSession& session, SettingsStore& settings, const HostOptions& options, ProgressStore* progress = nullptr,
         bool command_ui = false);

    void set_options(const HostOptions& options) { options_ = options; }
    void set_window(int width, int height);   // window pixels
    void touch_pixels_per_mm(double value) { touch_pixels_per_mm_ = value; }

    // Input.
    void key(Key key, bool down);              // the keyboard, repeats as extra downs
    void pad(PadInput input, bool down, PadStyle style = PadStyle::Xbox, unsigned pad = 0);   // gamepad 0..7
    void pad_removed();                        // unplugged (or its battery empty): the game waits
    void set_key_chars(const KeyChars& chars) { key_chars_ = chars; }   // the player's keyboard layout, for the settings
    void pointer(const PointerInput& p);       // mouse (as one finger with touch on) and fingers
    void back();                               // Android Back
    void focus_lost();                         // drops touches
    void note_fullscreen(bool on);             // the platform toggled it (Alt+Enter): run-only

    // Runs the game for `wall` of real time unless paused.
    void advance(LogicalDuration wall);

    // Menus.
    bool paused() const { return overlay_.is_open() || pause_.is_open() || levels_.is_open() || editor_.is_open(); }
    void open_overlay();
    void open_pause();
    void open_level_select();
    void open_touch_editor();                  // from the settings or the pause dialog, where it leads back to
    void close_menus();
    bool quit_requested() const { return quit_ || session_.quit_requested(); }
    const Overlay& overlay() const { return overlay_; }
    const PauseMenu& pause_menu() const { return pause_; }
    const LevelSelect& level_select() const { return levels_; }
    const TouchEditor& touch_editor() const { return editor_; }
    const ProgressStore& progress() const { return *progress_; }

    // Output: the game picture (pixel_aspect as the settings show it) and the UI layer (empty
    // when nothing is drawn over the picture).
    const FrameView& frame();
    UiLayer ui();
    // Settings changed since the last call that the shell applies to the platform.
    std::vector<SettingId> take_changes();
    // Applies a change made in the overlay (also used by tests): commits that one field.
    void changed(SettingId id);

    const Settings& settings() const { return store_.active(); }
    GameSession& session() { return session_; }
    const TouchControls& touch_controls() const { return touch_; }
    bool touch_gameplay() const { return gameplay_; }
    bool touch_code_entry() const { return code_entry_; }
    bool touch_menu() const { return menu_picture_; }
    // The code macro is typing a level's code (pointer input is dropped meanwhile).
    bool pad_in_use() const { return last_device_ == Device::Pad; }
    bool code_macro_active() const { return macro_ != MacroPhase::Idle; }
    // Testing: false leaves out the macro's Tab, so the menu's '2' lands in the first box and the
    // macro has to clear the boxes first.
    void set_code_macro_tab(bool on) { macro_tab_ = on; }

    static constexpr LogicalDuration kMacroOpenHold = LogicalDuration::from_ns(100'000'000);
    static constexpr LogicalDuration kMacroRetry = LogicalDuration::from_ns(500'000'000);
    static constexpr LogicalDuration kMacroSettle = LogicalDuration::from_ns(150'000'000);
    static constexpr LogicalDuration kMacroKeyDown = LogicalDuration::from_ns(80'000'000);
    static constexpr LogicalDuration kMacroKeyGap = LogicalDuration::from_ns(120'000'000);
    static constexpr LogicalDuration kMacroTimeout = LogicalDuration::from_ns(30'000'000'000);

private:
    double touch_pixels_per_mm_{};
    enum Source : u8 { kDevice = 1, kTouch = 2, kMacro = 4, kPad = 8 };
    enum class Device : u8 { Keyboard, Pad, Touch };
    // The code macro: N2 and Tab on the menu (Open), a pause for the screen's first frames
    // (Settle), filler digits when the boxes are not empty (Fill), the wrong-code display
    // (WaitClear), a code (Type), the game's verdict (Typed). A level with a code of its own
    // takes one code; expert level 10 has none and takes the original's four-code sequence.
    enum class MacroPhase : u8 { Idle, Open, Settle, Fill, WaitClear, Type, Typed };
    void set_source(Key k, Source src, bool down);
    void forward(Key k);                       // brings the game's view of k in line with its sources
    void resume();                             // after the menus close
    void menu_command(UiCommand c);
    void handle(const UiAction& a);
    void update_presentation();
    void update_context();
    ControlContext control_context() const;
    void menu_key(Key k, bool repeat);
    void menu_pad(PadInput input);
    bool screen_pad(PadInput input);           // the hints and the code keypad; true: the press is used up
    void apply_pad();                          // what the gamepads hold down -> the game's keys
    void repeat_pad(LogicalDuration wall);     // a direction held in a menu
    void apply_touch();
    void pulse(Key k);
    void leave_code_screen();
    OverlayContext overlay_context() const;
    void draw_touch(UiCanvas& c, int scale);
    void draw_menu_corner(UiCanvas& c, int scale) const;
    void close_touch_editor(bool keep);
    void open_pause_menu();
    void commit_changed(SettingId from, SettingId to);   // of the settings [from, to) those that differ from the saved ones
    void update_offer();                       // what the touch controls show, from the hero's state
    void start_macro(int level, bool expert);
    void load_macro_code();
    void stop_macro();
    void step_macro();
    void press_open(LogicalTime now);
    bool press_digit(int digit, LogicalTime now);   // false while the previous key is held or in its gap
    void record_progress();

    GameSession& session_;
    SettingsStore& store_;
    HostOptions options_;
    ProgressStore own_progress_;
    ProgressStore* progress_;
    int window_w_ = 960, window_h_ = 720;

    std::array<u8, kKeyCount> sources_{};      // Source bits per key
    std::array<bool, kKeyCount> game_down_{};  // what the game was last told
    std::array<bool, kKeyCount> key_down_{};   // the keyboard
    def::HeldKeys<Key, kKeyCount, kKeyCount, 2> key_gives_;
    Key swallowed_ = Key::None;                // just bound: its repeats do nothing in the menu
    KeyChars key_chars_{};
    std::array<u8, kPadInputs> pad_held_{};    // a bit for each gamepad; presses in menus are not here
    std::array<bool, kKeyCount> pad_gives_{};
    PadStyle pad_style_ = PadStyle::Xbox;
    PadInput pad_repeat_ = PadInput::Count;
    LogicalDuration pad_repeat_in_{};
    Device last_device_ = Device::Keyboard;
    int keypad_at_ = 0;                        // the code keypad's key a gamepad is on
    Overlay overlay_;
    PauseMenu pause_;
    LevelSelect levels_;
    TouchEditor editor_;
    bool editor_from_overlay_ = false;
    bool overlay_from_pause_ = false;
    bool levels_from_pause_ = false;
    bool quit_ = false;
    std::vector<SettingId> changes_;

    TouchControls touch_;
    MenuGestures gestures_;
    LogicalTime look_changed_{};               // since when the hero has (or has not) been able to look around
    bool can_look_ = false;
    bool gameplay_ = false;                    // touch context: gameplay controls, else gestures
    bool code_entry_ = false;                  // the level-code screen is up: its keypad is shown
    bool menu_picture_ = false;                // the menu picture is up: its PASSWORD button is shown
    TouchKeys touch_keys_;
    Key pulse_key_ = Key::None;
    LogicalTime pulse_end_{};
    def::PointerCapture ui_pointer_;
    float ui_down_x_ = 0, ui_down_y_ = 0;
    bool ui_dragged_ = false;

    MacroPhase macro_ = MacroPhase::Idle;
    bool macro_tab_ = true;
    int macro_level_ = 0;
    std::array<u16, 19> macro_codes_{};           // every code the game accepts, by index 0..12h
    std::array<u16, 4> macro_sequence_{};         // the codes to type, in order
    int macro_sequence_count_ = 0;
    int macro_sequence_pos_ = 0;
    std::array<int, 4> macro_digits_{};           // the code being typed, top nibble first
    int macro_typed_ = 0;                         // digits of the code typed
    int macro_fill_left_ = 0;                     // filler digits still to type
    int macro_fill_digit_ = 0;
    bool macro_open_held_ = false;                // N2 (and Tab) down
    Key macro_key_ = Key::None;                   // the digit key down
    LogicalTime macro_start_{}, macro_open_up_{}, macro_retry_{}, macro_key_up_{}, macro_next_{};

    FrameView view_;
    // Inputs to draw_touch. A dialog replaces the same canvas and invalidates this snapshot.
    struct TouchPicture {
        int width, height, level;
        bool menu, keypad, gameplay, pad;
        int keypad_at;
        PadStyle style;
        Key pulse;
        TouchOffer offer;
        std::array<bool, kTouchButtons> held;
        bool stick;
        float base_x, base_y, knob_x, knob_y;
        bool operator==(const TouchPicture&) const = default;
    };
    std::optional<TouchPicture> shown_touch_;
    UiCanvas canvas_;
};

}  // namespace pre2::app
