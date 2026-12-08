// Display layout: how wide the presented picture is, what shape its pixels have and how big the
// window is, from the settings and the window (docs/REUSE.md 1.5 and 1.13). Pure functions.
//
// Pixel shape: `square` shows a 320x200 picture 16:10, `crt` shows it 4:3 (each pixel 6/5 taller
// than wide, as the original's display did). The 640x480 intro picture has square pixels and is
// 4:3 either way. A wider gameplay picture keeps the pixel shape of the 320x200 one.
//
// Width: in widescreen mode the picture is W = ceil(200 * a / p / 2) * 2 columns, clamped to
// 320..2048, where a is the chosen display aspect (or the window's) and p the pixel shape
// (1 square, 5/6 crt): with square pixels 16:9 gives 356, 16:10 gives 320, 21:9 gives 468.
// Otherwise it is 320.
#pragma once

#include "app/settings.hpp"
#include "render/presenter.hpp"

namespace pre2::app {

inline constexpr double kCrtPixelAspect = 5.0 / 6.0;   // width / height of one 320x200 pixel at 4:3

// The display aspect `aspect` stands for; the window's (w/h) for Aspect::Window.
double aspect_ratio(Aspect aspect, int window_w, int window_h);

// Displayed width / height of one pixel of a frame_w x frame_h picture.
double frame_pixel_aspect(const Settings& s, int frame_w, int frame_h);

// The presented width (even, 320..2048).
int presentation_width(const Settings& s, int window_w, int window_h);

// The TRUE WIDESCREEN SIMULATION's requested view width (docs/WIDESCREEN_SIMULATION.md): with
// simulation = widescreen and mode = widescreen, the presentation width rounded down to a
// multiple of 16 and clamped to 320..640; otherwise 320 (the classic simulation).
int simulation_width(const Settings& s, int window_w, int window_h);

// The presenter's settings for these settings and this window: faithful forces everything off
// but the interpolation the modern camera implies.
render::PresenterSettings presenter_settings(const Settings& s, int window_w, int window_h);

// The window size for window_scale: the picture's displayed height (200 rows, 240 with crt)
// times the scale, and the width of the displayed picture at that height (the chosen aspect in
// widescreen mode with a fixed aspect, else the 320-column picture's).
void window_size_for(const Settings& s, int& width, int& height);

// Integer scale of the user-interface canvas for a window: the overlay and the touch controls
// are drawn on a canvas of (window / scale) pixels, enlarged by the GPU. Touch layouts are coarser
// (bigger targets).
int ui_scale(int window_w, int window_h, bool touch);

}  // namespace pre2::app
