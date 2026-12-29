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

// Android (and iOS) deliver "going to the background" as a last chance: the app may be frozen
// right after. The watch runs at once, on whatever thread SDL receives it, before poll() sees
// the event, so audio stops and drawing stops immediately.
bool SDLCALL lifecycle_watch(void* userdata, SDL_Event* e) {
    auto* impl = static_cast<Platform::Impl*>(userdata);
    switch (e->type) {
        case SDL_EVENT_WILL_ENTER_BACKGROUND:
            impl->suspended.store(true);
            if (impl->audio) impl->audio->pause(true);
            break;
        case SDL_EVENT_DID_ENTER_FOREGROUND:
            impl->suspended.store(false);
            if (impl->audio) impl->audio->pause(false);
            break;
        default:
            break;
    }
    return true;
}

void teardown(Platform::Impl& s) {
    if (s.watch_installed) SDL_RemoveEventWatch(lifecycle_watch, &s);
    s.watch_installed = false;
    s.audio.reset();
    for (auto& pad : s.pads) {
        if (pad.handle != nullptr) SDL_CloseGamepad(pad.handle);
        pad = {};
    }
    if (s.ui_texture != nullptr) SDL_DestroyTexture(s.ui_texture);
    s.ui_texture = nullptr;
    if (s.texture != nullptr) SDL_DestroyTexture(s.texture);
    if (s.renderer != nullptr) SDL_DestroyRenderer(s.renderer);
    if (s.window != nullptr) SDL_DestroyWindow(s.window);
    s.texture = nullptr;
    s.renderer = nullptr;
    s.window = nullptr;
    SDL_Quit();
}

[[noreturn]] void fail(const char* what) {
    throw std::runtime_error(std::string(what) + " failed: " + SDL_GetError());
}

// Without a desktop (a Raspberry Pi in text mode, PortMaster handhelds) the program has the screen to itself.
bool has_windows() {
    const char* driver = SDL_GetCurrentVideoDriver();
    return driver == nullptr || SDL_strcmp(driver, "kmsdrm") != 0;
}

// The screen mode to take there: the screen's own, but not a slow one. A 4K screen may do its full
// size only 30 times a second; then the largest of the same shape that is fast enough.
bool screen_mode(SDL_DisplayID display, SDL_DisplayMode& mode) {
    constexpr float kFastEnough = 50;
    const SDL_DisplayMode* own = SDL_GetDesktopDisplayMode(display);
    if (own == nullptr) return false;
    mode = *own;
    if (own->refresh_rate <= 0 || own->refresh_rate >= kFastEnough) return true;
    int count = 0;
    SDL_DisplayMode** modes = SDL_GetFullscreenDisplayModes(display, &count);   // the largest first, then the fastest
    for (int i = 0; modes != nullptr && i < count; ++i) {
        const SDL_DisplayMode& m = *modes[i];
        const double shape = static_cast<double>(m.w) * mode.h / (static_cast<double>(m.h) * mode.w);
        if (m.refresh_rate < kFastEnough || shape < 0.99 || shape > 1.01) continue;
        mode = m;
        break;
    }
    SDL_free(modes);
    return true;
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
        SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
#if defined(__SWITCH__)
        // SDL makes no window there unless OpenGL is asked for with it. It is the whole screen, and
        // SDL gives it the new size when the console goes into its dock or out of it.
        if (config.video_driver.empty()) flags |= SDL_WINDOW_OPENGL;   // but not in a test without a screen
        if (const SDL_DisplayMode* screen = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay())) {
            width = screen->w;
            height = screen->h;
        }
#endif
        s.window = SDL_CreateWindow(config.title.c_str(), width, height, flags);
        if (s.window == nullptr) fail("SDL_CreateWindow");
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
        SDL_SetWindowMinimumSize(s.window, 320, 200);
        SDL_SetWindowFullscreenMode(s.window, nullptr);   // borderless, desktop resolution
        s.renderer = SDL_CreateRenderer(s.window, nullptr);
        if (s.renderer == nullptr) fail("SDL_CreateRenderer");
        if (config.vsync) {
            s.vsync_active = SDL_SetRenderVSync(s.renderer, 1);
            if (!s.vsync_active) SDL_ClearError();
            // Offscreen and dummy drivers accept vsync but never wait for a display.
            const char* driver = SDL_GetCurrentVideoDriver();
            if (driver != nullptr && (SDL_strcmp(driver, "dummy") == 0 || SDL_strcmp(driver, "offscreen") == 0)) {
                s.vsync_active = false;
            }
        }
        if (config.fullscreen || !has_windows()) set_fullscreen(true);

        s.audio = std::make_unique<AudioOutput>();
        if (!SDL_AddEventWatch(lifecycle_watch, &s)) fail("SDL_AddEventWatch");
        s.watch_installed = true;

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
    if (!has_windows()) {
        // SDL takes the screen mode nearest to the window's size, unless it is told one.
        on = true;
        SDL_DisplayMode mode;
        if (screen_mode(SDL_GetDisplayForWindow(window), mode) && SDL_SetWindowFullscreenMode(window, &mode)) {
            SDL_Log("screen: %dx%d, %.0f Hz", mode.w, mode.h, static_cast<double>(mode.refresh_rate));
        } else {
            SDL_Log("screen mode: %s", SDL_GetError());
            SDL_ClearError();
        }
    }
    if (!SDL_SetWindowFullscreen(window, on)) {
        SDL_Log("fullscreen: %s", SDL_GetError());
        SDL_ClearError();
        return;
    }
    fullscreen = on;
}

void Platform::set_integer_scaling(bool on) { impl_->cfg.integer_scaling = on; }

void Platform::set_filter(Filter f) {
    impl_->cfg.filter = f;
    if (impl_->texture != nullptr) {
        SDL_SetTextureScaleMode(impl_->texture, f == Filter::Linear ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
    }
}

void Platform::set_title(const std::string& title) { SDL_SetWindowTitle(impl_->window, title.c_str()); }

void Platform::set_vsync(bool on) {
    Impl& s = *impl_;
    if (s.renderer == nullptr) return;
    bool active = SDL_SetRenderVSync(s.renderer, on ? 1 : 0) && on;
    if (!active) SDL_ClearError();
    const char* driver = SDL_GetCurrentVideoDriver();
    if (driver != nullptr && (SDL_strcmp(driver, "dummy") == 0 || SDL_strcmp(driver, "offscreen") == 0)) active = false;
    s.vsync_active = active;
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

bool Platform::vsync_active() const { return impl_->vsync_active; }
bool Platform::suspended() const { return impl_->suspended.load(); }
u64 Platform::frames_presented() const { return impl_->presented; }

}  // namespace pre2::platform
