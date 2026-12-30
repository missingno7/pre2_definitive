#include "platform/platform.hpp"

#include <SDL3/SDL.h>

#include <stdexcept>
#include <string>

#include "platform/icon_data.hpp"
#include "platform/platform_impl.hpp"

// The window, the SDL subsystems and the app lifecycle. Input is in platform_input.cpp,
// presenting in platform_present.cpp.

#if defined(__vita__)
#include <psp2/power.h>

// The C library and the system read these before main().
extern "C" {
extern unsigned int _newlib_heap_size_user, sceUserMainThreadStackSize;
unsigned int _newlib_heap_size_user = 128u << 20;
unsigned int sceUserMainThreadStackSize = 2u << 20;
}
#endif

namespace pre2::platform {

namespace {

void teardown(Platform::Impl& s) {
    s.lifecycle.reset();
    s.audio.reset();
    s.gamepads.clear();
    for (auto& pad : s.pads) pad = {};
    if (s.ui_texture != nullptr) SDL_DestroyTexture(s.ui_texture);
    s.ui_texture = nullptr;
    s.overlay.reset();
    s.picture.reset();
    s.display.reset();
    SDL_Quit();
}

[[noreturn]] void fail(const char* what) {
    throw std::runtime_error(std::string(what) + " failed: " + SDL_GetError());
}

}  // namespace

Platform::Platform(const PlatformConfig& config) : impl_(std::make_unique<Impl>()) {
    Impl& s = *impl_;
    s.cfg = config;
#if defined(__vita__)
    scePowerSetArmClockFrequency(444);   // its full speed; an app starts with less
#endif
    if (!config.video_driver.empty()) SDL_SetHint(SDL_HINT_VIDEO_DRIVER, config.video_driver.c_str());
    if (!config.audio_driver.empty()) SDL_SetHint(SDL_HINT_AUDIO_DRIVER, config.audio_driver.c_str());
    SDL_SetHint(SDL_HINT_APP_NAME, "Prehistorik 2");
    // Touches and mice are separate pointer sources here (see PointerEvent); SDL's synthetic
    // mouse events from touches would act a second time.
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
    // Android Back arrives as a key (the pause dialog) instead of ending the activity.
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    // The Vita's touch pad on the back is where the fingers hold it.
    SDL_SetHint(SDL_HINT_VITA_ENABLE_BACK_TOUCH, "0");
    // Keep the pad working while the window is not focused? No: focus loss releases keys.

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) fail("SDL_Init(video)");
    try {
        if (config.audio) {
            s.audio_inited = SDL_InitSubSystem(SDL_INIT_AUDIO);
            if (!s.audio_inited) {
                SDL_Log("audio unavailable: %s", SDL_GetError());
                SDL_ClearError();
            }
        }
        if (config.gamepad) {
            s.gamepad_inited = SDL_InitSubSystem(SDL_INIT_GAMEPAD);
            if (!s.gamepad_inited) {
                SDL_Log("gamepads unavailable: %s", SDL_GetError());
                SDL_ClearError();
            }
        }

        int width = config.window_width, height = config.window_height;
        SDL_WindowFlags flags = 0;
#if defined(__SWITCH__)
        // SDL makes no window there unless OpenGL is asked for with it. It is the whole screen, and
        // SDL gives it the new size when the console goes into its dock or out of it.
        if (config.video_driver.empty()) flags |= SDL_WINDOW_OPENGL;   // but not in a test without a screen
        if (const SDL_DisplayMode* screen = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay())) {
            width = screen->w;
            height = screen->h;
        }
#endif
        s.display = std::make_unique<def::sdl::Display>(config.title.c_str(), width, height, 320, 200, config.vsync, flags);
        s.window = s.display->window();
        s.renderer = s.display->renderer();
#if !defined(__ANDROID__)
        // The window icon (title bar, taskbar); a failure only leaves the default one.
        if (SDL_Surface* icon = SDL_CreateSurfaceFrom(kWindowIconSize, kWindowIconSize, SDL_PIXELFORMAT_RGBA32,
                                                      const_cast<unsigned char*>(kWindowIconRgba.data()),
                                                      kWindowIconSize * 4)) {
            SDL_SetWindowIcon(s.window, icon);
            SDL_DestroySurface(icon);
        }
        SDL_ClearError();
#endif
        if (config.fullscreen || def::sdl::fixed_display()) set_fullscreen(true);
        s.audio = std::make_unique<AudioOutput>(def::sdl::AudioOutputConfig{0, 2, false, 500});
        if (s.audio->available() && (s.stats.enabled || s.audio->stats().startup_timeout))
            SDL_Log("Audio startup %.1f ms%s", static_cast<double>(s.audio->stats().startup_ns) / 1e6,
                    s.audio->stats().startup_timeout ? " (timeout)" : "");
        s.lifecycle = std::make_unique<def::sdl::Lifecycle>(*s.audio);

        if (s.gamepad_inited) {
            int count = 0;
            SDL_JoystickID* ids = SDL_GetGamepads(&count);
            if (ids != nullptr) {
                for (int i = 0; i < count; ++i) s.open_pad(ids[i]);
                SDL_free(ids);
            } else {
                SDL_ClearError();
            }
        }
    } catch (...) {
        teardown(s);
        throw;
    }
}

Platform::~Platform() {
    if (impl_) teardown(*impl_);
}

i64 Platform::now_ns() const { return static_cast<i64>(SDL_GetTicksNS()); }

void Platform::delay_ns(i64 ns) {
    if (ns > 0) SDL_DelayNS(static_cast<Uint64>(ns));
}

AudioOutput& Platform::audio() { return *impl_->audio; }

void Platform::set_fullscreen(bool on) { impl_->set_fullscreen(on); }
void Platform::toggle_fullscreen() { impl_->set_fullscreen(!impl_->fullscreen); }
bool Platform::fullscreen() const { return impl_->fullscreen; }

void Platform::Impl::set_fullscreen(bool on) {
    if (window == nullptr) return;
#if defined(__SWITCH__)
    fullscreen = true;   // as it is; SDL would not follow the dock in its own full screen mode
    return;
#endif
    if (def::sdl::fixed_display()) on = true;
    if (!def::sdl::Display::fullscreen(window, on)) {
        SDL_Log("fullscreen: %s", SDL_GetError());
        SDL_ClearError();
        return;
    }
    fullscreen = on;
}

void Platform::set_frame_scale(def::FrameScale mode) { impl_->cfg.frame_scale = mode; }
void Platform::set_integer_scaling(bool on) { set_frame_scale(on ? def::FrameScale::integer : def::FrameScale::fit); }

void Platform::set_filter(Filter f) {
    impl_->cfg.filter = f;
}

void Platform::set_title(const std::string& title) { SDL_SetWindowTitle(impl_->window, title.c_str()); }

void Platform::set_vsync(bool on) {
    Impl& s = *impl_;
    s.display->set_vsync(on);
    s.cfg.vsync = on;
}

void Platform::set_window_size(int width, int height) {
    Impl& s = *impl_;
    if (s.window == nullptr || s.fullscreen || width <= 0 || height <= 0) return;
    // The size is asked in pixels; SDL sizes windows in its own units (points on high density
    // displays).
    const float density = SDL_GetWindowPixelDensity(s.window);
    const float k = density > 0 ? density : 1.0f;
    SDL_RestoreWindow(s.window);
    if (!SDL_SetWindowSize(s.window, static_cast<int>(width / k), static_cast<int>(height / k))) SDL_ClearError();
}


void Platform::window_size(int& width, int& height) const {
    width = height = 0;
    SDL_GetWindowSizeInPixels(impl_->window, &width, &height);
}

bool Platform::vsync_active() const { return impl_->display->vsync(); }
bool Platform::suspended() const { return impl_->lifecycle->suspended(); }
bool Platform::take_resume() { return impl_->lifecycle->take_resume(); }
def::Diagnostics& Platform::diagnostics() { return impl_->stats; }
u64 Platform::frames_presented() const { return impl_->presented; }

}  // namespace pre2::platform
