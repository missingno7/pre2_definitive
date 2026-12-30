#include <SDL3/SDL.h>
#include <definitive/sdl_bitmap.hpp>

#include <algorithm>
#include <cstddef>
#include <cstring>

#include "platform/platform_impl.hpp"

// Presenting: one streaming texture, drawn letterboxed into the window.

namespace pre2::platform {

PixelRect fit_frame(int out_w, int out_h, int frame_w, int frame_h, double pixel_aspect, def::FrameScale mode) {
    if (out_w <= 0 || out_h <= 0 || frame_w <= 0 || frame_h <= 0) return {};
    return def::fit_frame({0, 0, out_w, out_h}, frame_w, frame_h,
                          pixel_aspect > 0.0 ? pixel_aspect : 1.0, mode);
}

std::vector<u8> load_tiles(const std::filesystem::path& file, int& side) {
    side = 0;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(file, ec) || std::filesystem::file_size(file, ec) > 2 * 1024 * 1024) return {};
    auto bytes = file.u8string();
    auto path = reinterpret_cast<const char*>(bytes.c_str());
    auto image = def::sdl::indexed_sheet(path, {16, 16, 16}, 4);
    if (!image.width) SDL_Log("Ignoring invalid tile sheet %s", path);
    side = image.width;
    return std::move(image.pixels);
}

#ifdef PRE2_TTF
// Software control for the same design-space commands in screenshot tests.
void paint_ui(std::span<u32> output, int width, int height, const UiLayer& ui) {
    if (output.size() != std::size_t(width) * height) throw std::invalid_argument("window dimensions");
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> surface(
        SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_XRGB8888, output.data(), 4 * width), SDL_DestroySurface);
    if (!surface) throw std::runtime_error(SDL_GetError());
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer(
        SDL_CreateSoftwareRenderer(surface.get()), SDL_DestroyRenderer);
    if (!renderer) throw std::runtime_error(SDL_GetError());
    SDL_SetRenderDrawBlendMode(renderer.get(), SDL_BLENDMODE_BLEND);
    def::sdl::Overlay canvas(renderer.get());
    canvas.paint(ui.width, ui.height, ui.drawing);
    SDL_FlushRenderer(renderer.get());
}
#endif

void Platform::present(const VideoFrame& frame, const UiLayer* ui) {
    if (!impl_->draw(frame, ui)) return;
#ifdef PRE2_TTF
    if (impl_->stats.overlay) {
        def::Measure timing(&impl_->stats, def::Phase::ui);
        if (!impl_->overlay) impl_->overlay = std::make_unique<def::sdl::Overlay>(impl_->renderer);
        impl_->overlay->debug(impl_->stats);
    }
#endif
    {
        def::Measure timing(&impl_->stats, def::Phase::present);
        impl_->display->present();
    }
    ++impl_->presented;
}

bool Platform::software_renderer() const {
    const char* name = SDL_GetRendererName(impl_->renderer);
    return name && std::strcmp(name, "software") == 0;
}

bool Platform::present_and_read(const VideoFrame& frame, const UiLayer* ui, std::vector<u32>& xrgb, int& width, int& height) {
#if defined(__vita__)
    // SDL reads what the display shows there, not what has just been drawn: it has to get there first.
    for (int i = 0; i < 6; ++i) {
        present(frame, ui);
        SDL_Delay(20);
    }
#endif
    if (!impl_->draw(frame, ui)) return false;
    SDL_Surface* read = SDL_RenderReadPixels(impl_->renderer, nullptr);
    SDL_Surface* made = read != nullptr ? SDL_ConvertSurface(read, SDL_PIXELFORMAT_XRGB8888) : nullptr;
    if (made != nullptr) {
        width = made->w;
        height = made->h;
        xrgb.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
        for (int y = 0; y < height; ++y)
            std::memcpy(xrgb.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(width),
                        static_cast<const u8*>(made->pixels) + static_cast<std::ptrdiff_t>(y) * made->pitch, static_cast<std::size_t>(width) * 4);
    } else {
        SDL_Log("reading the picture back: %s", SDL_GetError());
        SDL_ClearError();
    }
    SDL_DestroySurface(made);
    SDL_DestroySurface(read);
    impl_->display->present();
    ++impl_->presented;
    return made != nullptr;
}

// Everything but showing it. False: nothing was drawn.
bool Platform::Impl::draw(const VideoFrame& frame, const UiLayer* ui) {
    Impl& s = *this;
    if (s.lifecycle->suspended()) return false;
    if (frame.density < 1 || frame.density > 4) return false;
    auto picture = frame;
    if (!(picture.pixel_aspect > 0.0)) picture.pixel_aspect = 1.0;
    if (!s.presenter->draw(picture, s.cfg.filter, s.cfg.frame_scale)) return false;
#ifdef PRE2_TTF
    if (ui && !ui->drawing.empty()) {
        def::Measure timing(&s.stats, def::Phase::ui);
        if (!s.overlay) s.overlay = std::make_unique<def::sdl::Overlay>(s.renderer);
        SDL_SetRenderDrawBlendMode(s.renderer, SDL_BLENDMODE_BLEND);
        s.overlay->paint(ui->width, ui->height, ui->drawing);
        return true;
    }
#endif
    if (!s.presenter->bitmap(ui)) {
        SDL_Log("present: cannot draw the UI: %s", SDL_GetError());
        SDL_ClearError();
    }
    return true;
}

bool Platform::window_to_frame(float nx, float ny, float& fx, float& fy) const {
    const auto point = impl_->presenter->window_to_frame(nx, ny);
    if (!point) return false;
    fx = point->x;
    fy = point->y;
    return true;
}

}  // namespace pre2::platform
