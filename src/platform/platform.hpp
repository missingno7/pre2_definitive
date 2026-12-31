// The platform layer: everything that talks to SDL3.
//
// Plain-data interface: nothing here exposes an SDL type. The engine produces VideoFrames and
// audio, consumes KeyEvents, and never learns what window system, device API or controller
// is underneath. Windows, Linux and macOS are driven the same way; on Android the same calls
// work and the lifecycle (background / foreground) arrives as WindowEvents.
//
// Threading: all calls from the thread that created the Platform (the main thread).
#pragma once

#include <array>
#include <definitive/scaler.hpp>
#include <definitive/diagnostics.hpp>
#include <definitive/sdl_audio_output.hpp>
#include <memory>
#include <string>
#include <vector>

#include "core/int.hpp"
#include "core/keys.hpp"
#include "platform/video_frame.hpp"

namespace pre2::platform {

using Filter = def::Filter;
using AudioOutput = def::sdl::AudioOutput;

struct PlatformConfig {
    std::string title = "Prehistorik 2";
    int window_width = 960;
    int window_height = 600;
    bool fullscreen = false;        // borderless fullscreen at the desktop resolution
    def::FrameScale frame_scale = def::FrameScale::fit;
    Filter filter = Filter::Nearest;
    bool vsync = true;
    bool audio = true;              // false: no audio subsystem, AudioOutput is a no-op
    bool gamepad = true;
    bool fullscreen_hotkeys = true; // Alt+Enter and F11 toggle fullscreen and are not forwarded
    bool f11_fullscreen = true;     // with fullscreen_hotkeys: false leaves F11 to the game
                                    // (Alt+Enter alone toggles)
    bool forward_key_repeat = true; // typematic repeats arrive as extra `down` events (like the PC)
    // Headless runs (CI): "dummy" for either driver. Empty: SDL's choice.
    std::string video_driver;
    std::string audio_driver;
};

// Gamepad buttons (a layout-neutral subset of SDL's, named by position).
enum class PadButton : u8 {
    South, East, West, North,           // A B X Y on an Xbox pad
    Back, Guide, Start,
    LeftStick, RightStick,
    LeftShoulder, RightShoulder,
    LeftTrigger, RightTrigger,          // analogue triggers, pressed past half
    Count
};

enum class PadDirection : u8 { Up, Down, Left, Right };

// What is printed on the gamepad's buttons.
enum class PadLabels : u8 { Xbox, PlayStation, Nintendo };

// A gamepad control pressed or released: a button, or a direction of the d-pad or the left stick
// (pressed past half of its way, released below a third: no flutter at the edge). What it means is
// the caller's business.
struct PadEvent {
    u8 pad = 0;              // which gamepad, 0..3
    bool is_direction = false;
    bool stick = false;      // the direction is the left stick's
    PadButton button = PadButton::Count;
    PadDirection direction = PadDirection::Up;
    bool down = false;
    PadLabels labels = PadLabels::Xbox;
};

// Window-level happenings besides keys and pointers.
struct WindowEvent {
    enum class Kind : u8 {
        Resized,            // width/height: new size in pixels
        FocusGained,
        FocusLost,          // every held key has already been released (key-up events)
        Minimized,
        Restored,
        FullscreenChanged,  // fullscreen: the new state
        Suspended,          // Android: app went to the background (present() is skipped, audio paused)
        Resumed,
        GraphicsReset,      // the graphics device was lost and rebuilt; nothing for the caller to do
    };
    Kind kind = Kind::Resized;
    int width = 0;
    int height = 0;
    bool fullscreen = false;
};

// Mouse and touch. Positions are normalised window coordinates (0..1, origin top-left);
// multiply by window_size() for window pixels. Mouse motion is reported with id 0, buttons with
// their number (1 = left). Platform::window_to_frame converts positions to frame pixels.
struct PointerEvent {
    enum class Device : u8 { Mouse, Finger };
    enum class Phase : u8 { Down, Move, Up, Cancel };
    Device device = Device::Mouse;
    Phase phase = Phase::Down;
    u64 id = 0;         // finger id; mouse button number (1 = left) for Mouse
    float x = 0, y = 0;
};

struct InputEvents {
    std::vector<KeyEvent> keys;           // in order
    std::vector<PointerEvent> pointers;   // in order
    std::vector<WindowEvent> window;      // in order
    std::vector<PadEvent> pads;           // in order
    bool pad_removed = false;             // a gamepad was unplugged (what it held is released)
    bool back = false;                    // Android Back (trapped: it does not end the app)
    bool quit = false;                    // window closed, system quit, Android terminating
    void clear() {
        keys.clear();
        pointers.clear();
        window.clear();
        pads.clear();
        pad_removed = false;
        back = false;
        quit = false;
    }
};

class Platform {
public:
    // Starts SDL and opens the window, renderer and (config.audio) the audio device.
    // Throws std::runtime_error when the window system or renderer cannot be started.
    explicit Platform(const PlatformConfig& config);
    ~Platform();
    Platform(const Platform&) = delete;
    Platform& operator=(const Platform&) = delete;

    // Collects pending input and window events (clears `out` first).
    //
    // Keyboard: SDL scancodes name physical positions, so the identity of a key does not depend
    // on the layout: the key labelled A on AZERTY is Key::Q. Several physical keys with one
    // identity (grey and keypad arrows, left and right Ctrl/Alt, Enter and keypad Enter) share
    // it: `down` is reported when the first is pressed, `up` when the last is released.
    // Gamepads give PadEvents. Focus loss and gamepad removal release everything held.
    void poll(InputEvents& out);
    bool has_touchscreen() const;

    // Shows a picture (letterboxed, aspect-correct) and, when given, a user-interface layer
    // stretched over the whole window and blended on top; returns once the frame is queued
    // (with vsync, after waiting for the display). Skipped while suspended.
    void present(const VideoFrame& frame, const UiLayer* ui = nullptr);

    bool software_renderer() const;

    // The same, and gives what the display's renderer made of it, read back from the graphics
    // chip: XRGB pixels, `width` x `height`. False if that is not possible. Slow, for tests.
    bool present_and_read(const VideoFrame& frame, const UiLayer* ui, std::vector<u32>& xrgb, int& width, int& height);

    // Monotonic nanoseconds since an unspecified start. Never goes backwards.
    i64 now_ns() const;
    void delay_ns(i64 ns);   // sleeps (for loops without vsync)

    AudioOutput& audio();

    // Window state.
    void set_fullscreen(bool on);
    void toggle_fullscreen();
    bool fullscreen() const;
    void set_frame_scale(def::FrameScale mode);
    void set_integer_scaling(bool on);
    void set_filter(Filter f);
    void set_title(const std::string& title);
    void set_vsync(bool on);
    // Resizes the window (not while fullscreen; pixels are logical window units scaled by the
    // display's density).
    void set_window_size(int width, int height);
    void window_size(int& width, int& height) const;   // pixels
    // True when present() paces itself to the display. Without it the caller should delay.
    bool vsync_active() const;
    bool suspended() const;
    bool take_resume();
    def::Diagnostics& diagnostics();
    u64 frames_presented() const;

    // Where a normalised window position falls in the last presented frame (pixels of the
    // frame, may be outside 0..width/height on the letterbox bars). False before any frame.
    bool window_to_frame(float nx, float ny, float& fx, float& fy) const;

    // The character the key carries on the player's keyboard layout, 0 when it is none in ASCII.
    char key_char(Key key) const;

    // Exercises the keyboard and gamepad paths with synthetic events (no devices needed).
    // Returns true on success, else describes the first failure in `why`. For --platform-selftest.
    bool self_test_input(std::string& why);

    // Part of self_test_input: plugs and unplugs a virtual gamepad.
    bool self_test_hotplug(std::string& why);

    struct Impl;   // private to src/platform; public only so its translation units can name it

private:
    std::unique_ptr<Impl> impl_;
};

}  // namespace pre2::platform
