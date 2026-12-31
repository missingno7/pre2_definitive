#pragma once

#include "app/display_layout.hpp"
#include "platform/platform.hpp"
#include "render/presenter.hpp"
#include <stdexcept>

namespace pre2::headless {

class ClientReadback {
public:
    ClientReadback(const assets::AssetStore& store, const render::SpriteSource& sprites, bool touch)
        : width_(touch ? 400 : 320), settings_(app::default_settings(touch)), platform_(config(width_)) {
        for (unsigned i = 0; i < kLevelCount; ++i) levels_.push_back(store.load_level(static_cast<int>(i)));
        presenter_ = std::make_unique<render::Presenter>(render::PresenterAssets{&store.assets(), levels_, &sprites});
    }

    void push(const ScenePublication& publication) { presenter_->push(publication.scene, publication.at); }

    // At a publication boundary the run-ahead target is the already admitted picture.
    // Use the same settings, compositor and SDL upload as the client.
    std::span<const u32> capture(LogicalTime at, const Scene& scene) {
        presenter_->render(at, app::presenter_settings(settings_, width_, kScreenHeight), frame_);
        if (frame_.height != kScreenHeight) return {};
        const platform::VideoFrame view{frame_.width, frame_.height, frame_.xrgb,
            app::frame_pixel_aspect(settings_, frame_.width, frame_.height)};
        int width = 0, height = 0;
        if (!platform_.present_and_read(view, nullptr, pixels_, width, height) ||
            width != width_ || height != kScreenHeight) {
            throw std::runtime_error("unexpected SDL readback size");
        }
        const int center = (width - kScreenWidth) / 2;
        const auto& camera = presenter_->camera_debug();
        const bool wider = width > kScreenWidth;
        const bool scroll = wider && scene.kind == SceneKind::Screen && scene.screen.kind == ScreenKind::Scroll;
        const int scroll_origin = scene.screen.scroll.screen == ScrollScreen::WorldMap
            ? width - kClassicScrollWidth : (width - kClassicScrollWidth) / 2;
        const auto border = scene.palette[0];
        const u32 border_rgb = scene.blank ? 0 :
            (u32(render::expand6(border.r)) << 16) | (u32(render::expand6(border.g)) << 8) | render::expand6(border.b);
        const int left = camera.gameplay ? scene.game.camera_x - camera.raster_x : center;
        const int top = camera.gameplay ? scene.game.camera_y - camera.raster_y : 0;
        if (left < 0 || left + kScreenWidth > width || (camera.gameplay && top != 0)) return {};
        original_.clear();
        for (int y = 0; y < kScreenHeight; ++y) {
            for (int x = 0; x < kScreenWidth; ++x) {
                if (scroll) {
                    // VGA's eight overscan columns are replaced by the wide artwork.
                    original_.push_back(x < kClassicScrollWidth ? pixels_[y * width + x + scroll_origin] : border_rgb);
                    continue;
                }
                int offset = left;
                // In the wide world, the default HUD anchors whole fields to the edges.
                if (y >= kHudTop && scene.kind == SceneKind::Gameplay) {
                    offset = center;
                    if (x < kHudFieldX[1]) offset = 0;
                    if (x >= kHudFieldX[2]) offset = width - kScreenWidth;
                }
                original_.push_back(pixels_[y * width + x + offset]);
            }
        }
        return original_;
    }

private:
    static platform::PlatformConfig config(int width) {
        platform::PlatformConfig c;
        c.video_driver = "dummy";
        c.audio_driver = "dummy";
        c.window_width = width;
        c.window_height = kScreenHeight;
        c.vsync = false;
        return c;
    }

    int width_;
    app::Settings settings_;
    platform::Platform platform_;
    std::vector<assets::LevelAssets> levels_;
    std::unique_ptr<render::Presenter> presenter_;
    render::RgbFrame frame_;
    std::vector<u32> pixels_, original_;
};

} // namespace pre2::headless
