// Private: the state behind Platform. Only src/platform/*.cpp include this (it has SDL types).
#pragma once

#include <SDL3/SDL.h>
#include <definitive/sdl_framebuffer.hpp>
#include <definitive/sdl_overlay.hpp>
#include <definitive/sdl_gamepads.hpp>
#include <definitive/bindings.hpp>

#include <array>
#include <definitive/sdl_host.hpp>
#include <memory>
#include <optional>
#include <string>

#include "platform/platform.hpp"

namespace pre2::platform {

inline constexpr int kMaxPads = 4;

Key key_from_scancode(SDL_Scancode sc);

struct Platform::Impl {
    std::optional<def::sdl::Runtime> runtime;
    PlatformConfig cfg;

    // window and drawing
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    std::unique_ptr<def::sdl::Display> display;
    std::unique_ptr<def::sdl::FramePresenter> presenter;
    std::unique_ptr<def::sdl::Picture> kept;   // VideoFrame::kept
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> outside{nullptr, SDL_DestroyTexture};
    static constexpr int kShades = 17;
    std::array<std::vector<SDL_FRect>, kShades> shades;   // black_circle's, kept between pictures
#ifdef PRE2_TTF
    std::unique_ptr<def::sdl::Overlay> overlay;
#endif
    def::Diagnostics stats = def::Diagnostics::environment();
    bool fullscreen = false;
    static constexpr def::PauseReasons background = 1;
    def::PauseReasons pause_reasons{};
    u64 presented = 0;

    // subsystems
    bool audio_inited = false;
    bool gamepad_inited = false;

    // input
    def::HeldKeys<Key, SDL_SCANCODE_COUNT, kKeyCount> keyboard;
    def::sdl::Gamepads<kMaxPads> gamepads;
    std::array<PadLabels, kMaxPads> pad_labels{};
    InputEvents* sink = nullptr;         // where press/release deliver during poll()
    std::unique_ptr<AudioOutput> audio;
    std::unique_ptr<def::sdl::Lifecycle> lifecycle;

    // input.cpp
    void press(int source, Key key, bool repeat = false);
    void release(int source);
    void release_all();
    void handle_key(const SDL_KeyboardEvent& e);
    void release_pad(int slot);
    void pad_control(int slot, def::PadControl control, bool down);
    void open_pad(SDL_JoystickID id);
    void close_pad(SDL_JoystickID id);
    void dispatch(const SDL_Event& e);
    void set_fullscreen(bool on);
    bool draw(const VideoFrame& frame, const UiLayer* ui);
    bool lay_opening(const VideoFrame& frame, const def::FrameBounds& at);
    bool black_circle(int width, int height, float x, float y, float radius, float scale_x, float scale_y, bool inside);
    void push_window(WindowEvent::Kind k, int w = 0, int h = 0, bool fs = false);
};

}  // namespace pre2::platform
