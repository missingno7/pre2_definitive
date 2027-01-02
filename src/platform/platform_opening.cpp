#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>

#include "platform/platform_impl.hpp"

// A transition over the picture that is already drawn. Shapes are drawn in the display's pixels, so
// the picture under them needs no other density and keeps its filter.

namespace pre2::platform {

// Black inside or outside of a circle of the original's pixels, whose place and size on the output
// are (x, y) and the scales. Rows of whole black, and single pixels where its edge is, in sixteen
// shades that add up to full black with those of the other side.
bool Platform::Impl::black_circle(int width, int height, float x, float y, float radius, float scale_x, float scale_y, bool inside) {
    constexpr int kFull = kShades - 1;
    for (auto& shade : shades) shade.clear();
    const auto add = [&](int shade, int from, int to, int row) {
        if (shade && to > from) shades[shade].push_back({float(from), float(row), float(to - from), 1});
    };
    const float pixel = 1 / std::min(scale_x, scale_y);
    for (int row = 0; row < height; ++row) {
        const float down = (float(row) + .5f - y) / scale_y;
        // Half of the row's width in a circle one pixel wider or narrower, none when it misses the row.
        const auto half = [&](float r) { return r > std::abs(down) ? std::sqrt(r * r - down * down) * scale_x : -1.f; };
        const float outer = half(radius + pixel), inner = half(radius - pixel);
        const int left = outer < 0 ? width : std::clamp(int(std::floor(x - outer)), 0, width);
        const int right = outer < 0 ? width : std::clamp(int(std::ceil(x + outer)), left, width);
        const int open_left = inner < 0 ? right : std::clamp(int(std::ceil(x - inner)), left, right);
        const int open_right = inner < 0 ? right : std::clamp(int(std::floor(x + inner)), open_left, right);
        add(inside ? 0 : kFull, 0, left, row);
        add(inside ? 0 : kFull, right, width, row);
        add(inside ? kFull : 0, open_left, open_right, row);
        const auto edge = [&](int from, int to) {
            for (int at = from; at < to; ++at) {
                const float in = (radius - std::hypot((float(at) + .5f - x) / scale_x, down)) * scale_y + .5f;
                const int shade = int(std::lround(std::clamp(in, 0.f, 1.f) * kFull));
                add(inside ? shade : kFull - shade, at, at + 1, row);
            }
        };
        edge(left, open_left);
        edge(open_right, right);
    }
    for (int shade = 1; shade < kShades; ++shade)
        if (!shades[shade].empty() && !(SDL_SetRenderDrawBlendMode(renderer, shade == kFull ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND) &&
                                        SDL_SetRenderDrawColor(renderer, 0, 0, 0, u8(shade * 255 / kFull)) &&
                                        SDL_RenderFillRects(renderer, shades[shade].data(), int(shades[shade].size()))))
            return false;
    return SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE) && SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
}

bool Platform::Impl::lay_opening(const VideoFrame& frame, const def::FrameBounds& at) {
    const Opening& o = frame.opening;
    const float scale_x = at.w * float(frame.density) / float(frame.width), scale_y = at.h * float(frame.density) / float(frame.height);
    if (!SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE) || !SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255)) return false;
    for (const Opening::Bar& bar : o.bars) {
        const float x0 = std::round(at.x + float(bar.x0) * scale_x), x1 = std::round(at.x + float(bar.x1) * scale_x);
        const float y0 = std::round(at.y + float(bar.y0) * scale_y), y1 = std::round(at.y + float(bar.y1) * scale_y);
        const SDL_FRect black{x0, y0, x1 - x0, y1 - y0};
        if (black.w > 0 && black.h > 0 && !SDL_RenderFillRect(renderer, &black)) return false;
    }
    if (!o.iris) return true;
    int width = 0, height = 0;
    if (!SDL_GetCurrentRenderOutputSize(renderer, &width, &height)) return false;
    const auto circle = [&](bool inside) {
        return black_circle(width, height, at.x + float(o.x) * scale_x, at.y + float(o.y) * scale_y, float(o.radius), scale_x, scale_y, inside);
    };
    if (!circle(false)) return false;
    if (frame.kept.empty()) return true;
    // Only the part that is not black, and room for the filter.
    int left = frame.width, top = frame.height, right = 0, bottom = 0;
    for (int y = 0; y < frame.height; ++y) {
        const auto row = frame.kept.subspan(std::size_t(y) * std::size_t(frame.width), std::size_t(frame.width));
        const auto lit = [](u32 colour) { return (colour & 0xFFFFFFu) != 0; };
        const auto first = std::ranges::find_if(row, lit);
        if (first == row.end()) continue;
        const auto last = std::find_if(row.rbegin(), row.rend(), lit);
        left = std::min(left, int(first - row.begin()));
        right = std::max(right, int(last.base() - row.begin()));
        top = std::min(top, y);
        bottom = y + 1;
    }
    if (left >= right) return true;
    const auto place = [&](int from, float start, float scale, int margin) { return start + (float(from) / float(frame.density) + float(margin)) * scale; };
    const int x0 = std::max(int(place(left, at.x, scale_x, -2)), 0), x1 = std::min(int(place(right, at.x, scale_x, 2)) + 1, width);
    const int y0 = std::max(int(place(top, at.y, scale_y, -2)), 0), y1 = std::min(int(place(bottom, at.y, scale_y, 2)) + 1, height);
    const SDL_Rect clip{x0, y0, x1 - x0, y1 - y0};
    const SDL_FRect part{float(clip.x), float(clip.y), float(clip.w), float(clip.h)};
    if (clip.w <= 0 || clip.h <= 0) return true;
    // It goes through the same filter as the picture, loses the inside of the circle in a buffer of
    // its own, and is added to the black outside.
    if (!outside || outside->w != width || outside->h != height) {
        outside.reset(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_TARGET, width, height));
        if (!outside || !SDL_SetTextureBlendMode(outside.get(), SDL_BLENDMODE_ADD)) return false;
    }
    if (!kept) kept = std::make_unique<def::sdl::Picture>(renderer);
    kept->upload_xrgb(frame.width, frame.height, frame.kept, cfg.filter, frame.density > 1, 0);
    const SDL_FRect bounds{at.x, at.y, at.w, at.h};
    if (!SDL_SetRenderTarget(renderer, outside.get())) return false;
    const bool drawn = SDL_SetRenderClipRect(renderer, &clip) && SDL_RenderFillRect(renderer, &part) &&
                       SDL_RenderTexture(renderer, kept->get(), nullptr, &bounds) && circle(true);
    return SDL_SetRenderTarget(renderer, nullptr) && drawn && SDL_RenderTexture(renderer, outside.get(), &part, &part);
}

}  // namespace pre2::platform
