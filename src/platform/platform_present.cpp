#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

#include "platform/platform_impl.hpp"

// Presenting: one streaming texture, drawn letterboxed into the window.

namespace pre2::platform {

PixelRect fit_frame(int out_w, int out_h, int frame_w, int frame_h, double pixel_aspect, bool integer_scaling) {
    if (out_w <= 0 || out_h <= 0 || frame_w <= 0 || frame_h <= 0) return {};
    const double pa = pixel_aspect > 0.0 ? pixel_aspect : 1.0;
    const double shown_w = frame_w * pa;   // width of the frame at one row of pixels per frame row
    const double shown_h = frame_h;
    double scale = std::min(out_w / shown_w, out_h / shown_h);
    if (integer_scaling && scale >= 1.0) scale = std::floor(scale);
    PixelRect r;
    r.w = std::max(1, static_cast<int>(std::lround(shown_w * scale)));
    r.h = std::max(1, static_cast<int>(std::lround(shown_h * scale)));
    r.w = std::min(r.w, out_w);
    r.h = std::min(r.h, out_h);
    r.x = (out_w - r.w) / 2;
    r.y = (out_h - r.h) / 2;
    return r;
}

void Platform::present(const VideoFrame& frame, const UiLayer* ui) {
    if (!impl_->draw(frame, ui)) return;
    SDL_RenderPresent(impl_->renderer);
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
    SDL_RenderPresent(impl_->renderer);
    ++impl_->presented;
    return made != nullptr;
}

// Everything but showing it. False: nothing was drawn.
bool Platform::Impl::draw(const VideoFrame& frame, const UiLayer* ui) {
    Impl& s = *this;
    if (s.suspended.load()) return false;
    if (frame.width <= 0 || frame.height <= 0 ||
        frame.xrgb.size() < static_cast<std::size_t>(frame.width) * static_cast<std::size_t>(frame.height)) {
        return false;
    }
    if (s.texture == nullptr || s.tex_w != frame.width || s.tex_h != frame.height) {
        if (s.texture != nullptr) SDL_DestroyTexture(s.texture);
        s.texture = SDL_CreateTexture(s.renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING,
                                      frame.width, frame.height);
        if (s.texture == nullptr) {
            SDL_Log("present: cannot create the frame texture: %s", SDL_GetError());
            SDL_ClearError();
            s.tex_w = s.tex_h = 0;
            return false;
        }
        SDL_SetTextureScaleMode(s.texture, s.cfg.filter == Filter::Linear ? SDL_SCALEMODE_LINEAR
                                                                           : SDL_SCALEMODE_NEAREST);
        s.tex_w = frame.width;
        s.tex_h = frame.height;
    }
    if (!SDL_UpdateTexture(s.texture, nullptr, frame.xrgb.data(), frame.width * 4)) {
        SDL_Log("present: texture update failed: %s", SDL_GetError());
        SDL_ClearError();
        return false;
    }
    int out_w = 0, out_h = 0;
    SDL_GetCurrentRenderOutputSize(s.renderer, &out_w, &out_h);
    s.last_dst = fit_frame(out_w, out_h, frame.width, frame.height, frame.pixel_aspect, s.cfg.integer_scaling);
    s.last_out_w = out_w;
    s.last_out_h = out_h;
    s.have_frame = true;

    SDL_SetRenderDrawColor(s.renderer, 0, 0, 0, 255);
    SDL_RenderClear(s.renderer);
    const SDL_FRect dst{static_cast<float>(s.last_dst.x), static_cast<float>(s.last_dst.y),
                        static_cast<float>(s.last_dst.w), static_cast<float>(s.last_dst.h)};
    SDL_RenderTexture(s.renderer, s.texture, nullptr, &dst);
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
    fx = (px - static_cast<float>(s.last_dst.x)) * static_cast<float>(s.tex_w) / static_cast<float>(s.last_dst.w);
    fy = (py - static_cast<float>(s.last_dst.y)) * static_cast<float>(s.tex_h) / static_cast<float>(s.last_dst.h);
    return true;
}

}  // namespace pre2::platform
