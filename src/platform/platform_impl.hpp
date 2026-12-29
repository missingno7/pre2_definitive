// Private: the state behind Platform. Only src/platform/*.cpp include this (it has SDL types).
#pragma once

#include <SDL3/SDL.h>
#include <definitive/sdl_picture.hpp>
#include <definitive/sdl_overlay.hpp>

#include <array>
#include <atomic>
#include <memory>
#include <string>

#include "platform/platform.hpp"

namespace pre2::platform {

inline constexpr int kMaxPads = 4;

enum PadControl : int {
    kDpadUp = 0, kDpadDown, kDpadLeft, kDpadRight,
    kStickUp, kStickDown, kStickLeft, kStickRight,
    kButtonBase = 8,   // + PadButton
    kPadControls = kButtonBase + static_cast<int>(PadButton::Count)
};

Key key_from_scancode(SDL_Scancode sc);

struct Platform::Impl {
    PlatformConfig cfg;

    // window and drawing
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    std::unique_ptr<def::sdl::Picture> picture;
    std::vector<def::Color> rgba;
    u64 uploaded = 0;
    Filter uploaded_filter = Filter::Nearest;
    std::unique_ptr<def::sdl::Overlay> overlay;
    int tex_w = 0, tex_h = 0;
    SDL_Texture* ui_texture = nullptr;
    int ui_w = 0, ui_h = 0;
    u64 ui_version = 0;
    bool vsync_active = false;
    bool fullscreen = false;
    std::atomic<bool> suspended{false};
    u64 presented = 0;
    PixelRect last_dst{};
    int last_out_w = 0, last_out_h = 0;
    bool have_frame = false;
    bool watch_installed = false;

    // subsystems
    bool audio_inited = false;
    bool gamepad_inited = false;
    std::unique_ptr<AudioOutput> audio;

    // input
    std::array<u8, SDL_SCANCODE_COUNT> source_key{};   // the Key each physical key holds (0 = none)
    std::array<u8, kKeyCount> holders{};               // physical keys holding each Key
    std::array<bool, SDL_SCANCODE_COUNT> kb_down{};
    std::array<bool, SDL_SCANCODE_COUNT> kb_consumed{};   // taken by a platform hotkey
    struct Pad {
        SDL_JoystickID id = 0;
        SDL_Gamepad* handle = nullptr;
        PadLabels labels = PadLabels::Xbox;
        int stick_x = 0, stick_y = 0;   // -32768..32767
        std::array<bool, kPadControls> down{};
    };
    std::array<Pad, kMaxPads> pads{};
    InputEvents* sink = nullptr;         // where press/release deliver during poll()

    // input.cpp
    void press(int source, Key key, bool repeat = false);
    void release(int source);
    void release_all();
    void handle_key(const SDL_KeyboardEvent& e);
    void pad_control(int slot, int control, bool down);
    void pad_button(int slot, SDL_GamepadButton b, bool down);
    void pad_axis(int slot, SDL_GamepadAxis a, int value);
    void pad_stick_update(int slot);
    void open_pad(SDL_JoystickID id);
    void close_pad(SDL_JoystickID id);
    int pad_slot(SDL_JoystickID id) const;
    void dispatch(const SDL_Event& e);
    void set_fullscreen(bool on);
    bool draw(const VideoFrame& frame, const UiLayer* ui);
    void push_window(WindowEvent::Kind k, int w = 0, int h = 0, bool fs = false);
};

}  // namespace pre2::platform
