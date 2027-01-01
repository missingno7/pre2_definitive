#include "app/display_layout.hpp"

#include <algorithm>
#include <cmath>

#include "game/view.hpp"

namespace pre2::app {

namespace {
double crt_factor(const Settings& s) { return s.pixel_aspect == PixelAspect::Crt ? kCrtPixelAspect : 1.0; }
}  // namespace

double aspect_ratio(Aspect aspect, int window_w, int window_h) {
    switch (aspect) {
        case Aspect::R16x9: return 16.0 / 9.0;
        case Aspect::R16x10: return 16.0 / 10.0;
        case Aspect::R21x9: return 21.0 / 9.0;
        case Aspect::Window: break;
    }
    return window_w > 0 && window_h > 0 ? static_cast<double>(window_w) / static_cast<double>(window_h) : 16.0 / 10.0;
}

double frame_pixel_aspect(const Settings& s, int frame_w, int frame_h) {
    if (frame_h == kScreenHeight) return crt_factor(s);
    // Anything else (the 640x480 intro picture) is shown 4:3.
    return frame_w > 0 && frame_h > 0 ? (4.0 / 3.0) * frame_h / frame_w : 1.0;
}

int presentation_width(const Settings& s, int window_w, int window_h) {
    if (s.mode != Mode::Widescreen) return kScreenWidth;
    const double a = aspect_ratio(s.aspect, window_w, window_h);
    const double w = std::ceil(kScreenHeight * a / crt_factor(s) / 2.0 - 1e-9) * 2.0;
    if (!(w >= kScreenWidth)) return kScreenWidth;
    return w > render::kMaxPresentWidth ? render::kMaxPresentWidth : static_cast<int>(w);
}

int simulation_width(const Settings& s, int window_w, int window_h) {
    if (s.simulation != Simulation::Widescreen || s.mode != Mode::Widescreen) return kClassicViewWidth;
    const int w = presentation_width(s, window_w, window_h) / kWideViewStep * kWideViewStep;
    return std::clamp<int>(w, kClassicViewWidth, kWideViewMaxWidth);
}

render::PresenterSettings presenter_settings(const Settings& s, int window_w, int window_h) {
    render::PresenterSettings p;
    p.tile_levels = s.hd_tiles ? 0xFFFFu : 0u;
    p.run_ahead = s.run_ahead;   // matters only with a smooth setting on
    // Faithful keeps the authored viewport, HUD and timing. A requested modern camera
    // interpolates its fine steps in every mode.
    if (s.mode == Mode::Faithful) {
        p.interpolation = s.modern_camera;
        return p;
    }
    p.interpolation = s.interpolate || s.modern_camera;
    p.smooth_transitions = s.smooth_transitions;
    p.smooth_fades = s.smooth_fades;
    p.width = presentation_width(s, window_w, window_h);
    p.backdrop = s.backdrop;
    p.hud = s.hud;
    return p;
}

void window_size_for(const Settings& s, int& width, int& height) {
    const int scale = std::clamp(s.window_scale, 1, 6);
    height = (s.pixel_aspect == PixelAspect::Crt ? 240 : 200) * scale;
    double a = kScreenWidth * crt_factor(s) / kScreenHeight;
    if (s.mode == Mode::Widescreen && s.aspect != Aspect::Window) a = aspect_ratio(s.aspect, 0, 0);
    width = static_cast<int>(std::lround(height * a));
}

int ui_scale(int window_w, int window_h, bool touch) {
    // Desktop: a canvas of at least about 400x300; touch: about 270 rows and more (larger targets;
    // the PlayStation Vita's 544 are twice 272).
    const int s = touch ? std::min(window_h / 272, window_w / 360) : std::min(window_w / 400, window_h / 300);
    return std::max(1, s);
}

}  // namespace pre2::app
