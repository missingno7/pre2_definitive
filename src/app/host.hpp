// Host: what stands between the player's devices and a GameSession. Settings in force, the
// settings overlay and the pause dialog, the touch controls, and the routing of keys. No SDL:
// the shell turns platform events into the plain inputs below.
//
// Rules (docs/REUSE.md 1.10-1.12):
//  - The game gets key events only. Keyboard, gamepad (already mapped to keys by the platform)
//    and touch are merged per key: down when the first source presses it, up when the last
//    releases it.
//  - While the overlay or the pause dialog is open the game is paused: logical time does not
//    advance, the wall time that passes is dropped (no catch-up afterwards), and no key reaches
//    the game. A key the game holds that is released meanwhile gets its release on resume; a
//    key pressed during the pause never reaches the game.
//  - Settings change presentation, window, audio output and input mapping only.
#pragma once

#include <array>
#include <span>
#include <vector>

#include "app/game_session.hpp"
#include "app/overlay.hpp"
#include "app/settings.hpp"
#include "app/touch_controls.hpp"
#include "app/ui_canvas.hpp"

namespace pre2::app {

struct HostOptions {
    bool touch = false;            // on-screen touch controls (Android; --touch on desktop)
    bool windowed = true;          // the program has a window to size (false on Android)
    bool audio_available = true;
    bool vsync_supported = true;
};

// Gamepad controls as the menus read them (the game reads the platform's key mapping).
enum class PadInput : u8 { Up, Down, Left, Right, South, East, West, North, Back, Guide, Start, LeftShoulder, RightShoulder, Other };

struct PointerInput {
    enum class Phase : u8 { Down, Move, Up, Cancel };
    Phase phase = Phase::Down;
    u64 id = 0;
    float x = 0, y = 0;   // window pixels
};

// The user-interface layer drawn over the picture: window / scale pixels, 0xAARRGGBB with
// straight alpha, stretched over the whole window. `version` changes when the pixels do.
struct UiLayer {
    int width = 0, height = 0;
    std::span<const u32> argb;
    u64 version = 0;
};

class Host {
public:
    static constexpr LogicalDuration kPulse = LogicalDuration::from_ns(100'000'000);   // one touch tap

    Host(GameSession& session, SettingsStore& settings, const HostOptions& options);

    void set_options(const HostOptions& options) { options_ = options; }
    void set_window(int width, int height);   // window pixels

    // Input.
    void key(Key key, bool down);              // keyboard and mapped gamepad keys, repeats as extra downs
    void pad(PadInput input, bool down);       // raw gamepad controls (menus, Guide)
    void pointer(const PointerInput& p);       // mouse (as one finger with touch on) and fingers
    void back();                               // Android Back
    void focus_lost();                         // drops touches
    void note_fullscreen(bool on);             // the platform toggled it (Alt+Enter): run-only

    // Runs the game for `wall` of real time unless paused.
    void advance(LogicalDuration wall);

    // Menus.
    bool paused() const { return overlay_.is_open() || pause_.is_open(); }
    void open_overlay();
    void open_pause();
    void close_menus();
    bool quit_requested() const { return quit_ || session_.quit_requested(); }
    const Overlay& overlay() const { return overlay_; }
    const PauseMenu& pause_menu() const { return pause_; }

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
    bool touch_gameplay() const { return gameplay_; }
    bool touch_code_entry() const { return code_entry_; }
    bool touch_menu() const { return menu_picture_; }

private:
    enum Source : u8 { kDevice = 1, kTouch = 2 };
    void set_source(Key k, Source src, bool down);
    void forward(Key k);                       // brings the game's view of k in line with its sources
    void resume();                             // after the menus close
    void menu_command(UiCommand c);
    void handle(const UiAction& a);
    void update_presentation();
    void update_context();
    void apply_touch();
    void pulse(Key k);
    OverlayContext overlay_context() const;
    void draw_touch(UiCanvas& c, int scale);

    GameSession& session_;
    SettingsStore& store_;
    HostOptions options_;
    int window_w_ = 960, window_h_ = 720;

    std::array<u8, kKeyCount> sources_{};      // Source bits per key
    std::array<bool, kKeyCount> game_down_{};  // what the game was last told
    Overlay overlay_;
    PauseMenu pause_;
    bool overlay_from_pause_ = false;
    bool quit_ = false;
    std::vector<SettingId> changes_;

    TouchControls touch_;
    MenuGestures gestures_;
    bool gameplay_ = false;                    // touch context: gameplay controls, else gestures
    bool code_entry_ = false;                  // the level-code screen is up: its keypad is shown
    bool menu_picture_ = false;                // the menu picture is up: its ENTER CODE button is shown
    TouchKeys touch_keys_;
    Key pulse_key_ = Key::None;
    LogicalTime pulse_end_{};
    bool ui_pointer_down_ = false;
    u64 ui_pointer_id_ = 0;
    float ui_down_x_ = 0, ui_down_y_ = 0;

    FrameView view_;
    UiCanvas canvas_;
    std::vector<u32> shown_ui_;
    u64 ui_version_ = 0;
};

}  // namespace pre2::app
