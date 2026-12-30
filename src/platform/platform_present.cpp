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
    const auto r = def::fit_frame({0, 0, out_w, out_h}, frame_w, frame_h,
                                  pixel_aspect > 0.0 ? pixel_aspect : 1.0, mode);
    return {r.x, r.y, r.w, r.h};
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
        if (!impl_->overlay) impl_->overlay = std::make_unique<def::sdl::Overlay>(impl_->renderer);
        impl_->overlay->debug(impl_->stats);
    }
#endif
    impl_->display->present();
    ++impl_->presented;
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
    if (frame.width <= 0 || frame.height <= 0 || frame.density < 1 || frame.density > 4 ||
        frame.xrgb.size() < static_cast<std::size_t>(frame.width) * static_cast<std::size_t>(frame.height)) {
        return false;
    }
    if (!s.picture) s.picture = std::make_unique<def::sdl::Picture>(s.renderer);
    if (!frame.serial || frame.serial != s.uploaded || !s.picture->get() || s.uploaded_filter != s.cfg.filter) {
        const auto count = static_cast<std::size_t>(frame.width) * frame.height;
        s.rgba.resize(count);
        for (std::size_t i = 0; i < count; ++i) {
            const auto rgb = frame.xrgb[i];
            s.rgba[i] = {u8(rgb >> 16), u8(rgb >> 8), u8(rgb), 255};
        }
        s.picture->upload(frame.width, frame.height, s.rgba, def::scaler(s.cfg.filter), frame.density > 1);
        // The game picture is opaque. Blending it over the cleared window is
        // especially costly on SDL's software renderer. The UI blends separately.
        if (!SDL_SetTextureBlendMode(s.picture->get(), SDL_BLENDMODE_NONE))
            throw std::runtime_error(SDL_GetError());
        s.uploaded = frame.serial;
        s.uploaded_filter = s.cfg.filter;
    }
    s.tex_w = frame.width / frame.density;
    s.tex_h = frame.height / frame.density;
    int out_w = 0, out_h = 0;
    SDL_GetCurrentRenderOutputSize(s.renderer, &out_w, &out_h);
    s.last_dst = fit_frame(out_w, out_h, s.tex_w, s.tex_h, frame.pixel_aspect, s.cfg.frame_scale);
    s.last_out_w = out_w;
    s.last_out_h = out_h;
    s.have_frame = true;

    SDL_SetRenderDrawColor(s.renderer, 0, 0, 0, 255);
    SDL_RenderClear(s.renderer);
    const SDL_FRect dst{static_cast<float>(s.last_dst.x), static_cast<float>(s.last_dst.y),
                        static_cast<float>(s.last_dst.w), static_cast<float>(s.last_dst.h)};
    SDL_RenderTexture(s.renderer, s.picture->get(), nullptr, &dst);
#ifdef PRE2_TTF
    if (ui && !ui->drawing.empty()) {
        if (!s.overlay) s.overlay = std::make_unique<def::sdl::Overlay>(s.renderer);
        SDL_SetRenderDrawBlendMode(s.renderer, SDL_BLENDMODE_BLEND);
        s.overlay->paint(ui->width, ui->height, ui->drawing);
        return true;
    }
#endif
    if (ui != nullptr && ui->width > 0 && ui->height > 0 &&
        ui->argb.size() >= static_cast<std::size_t>(ui->width) * static_cast<std::size_t>(ui->height)) {
        if (s.ui_texture == nullptr || s.ui_w != ui->width || s.ui_h != ui->height) {
            if (s.ui_texture != nullptr) SDL_DestroyTexture(s.ui_texture);
            s.ui_texture = SDL_CreateTexture(s.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, ui->width, ui->height);
            s.ui_w = s.ui_h = 0;
            if (s.ui_texture != nullptr) {
                SDL_SetTextureScaleMode(s.ui_texture, SDL_SCALEMODE_NEAREST);   // the 8x8 font stays sharp
                SDL_SetTextureBlendMode(s.ui_texture, SDL_BLENDMODE_BLEND);
                s.ui_w = ui->width;
                s.ui_h = ui->height;
                s.ui_version = ui->version - 1;   // upload
            } else {
                SDL_Log("present: cannot create the UI texture: %s", SDL_GetError());
                SDL_ClearError();
            }
        }
        if (s.ui_texture != nullptr) {
            if (s.ui_version != ui->version) {
                if (SDL_UpdateTexture(s.ui_texture, nullptr, ui->argb.data(), ui->width * 4)) s.ui_version = ui->version;
                else SDL_ClearError();
            }
            const SDL_FRect all{0, 0, static_cast<float>(out_w), static_cast<float>(out_h)};
            SDL_RenderTexture(s.renderer, s.ui_texture, nullptr, &all);
        }
    }
    return true;
}

bool Platform::window_to_frame(float nx, float ny, float& fx, float& fy) const {
    const Impl& s = *impl_;
    if (!s.have_frame || s.last_dst.w <= 0 || s.last_dst.h <= 0) return false;
    const float px = nx * static_cast<float>(s.last_out_w);
    const float py = ny * static_cast<float>(s.last_out_h);
    const auto& r = s.last_dst;
    const auto point = def::frame_point({r.x, r.y, r.w, r.h}, s.tex_w, s.tex_h, px, py);
    if (!point) return false;
    fx = point->x;
    fy = point->y;
    return true;
}

}  // namespace pre2::platform
