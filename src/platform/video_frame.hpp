// What the platform presents.
#pragma once

#include <span>
#include <filesystem>
#include <vector>
#include <definitive/framebuffer.hpp>

#include "core/int.hpp"
#include "core/opening.hpp"

namespace pre2::platform {

// One picture, as the renderer produced it. Pixels are 0x00RRGGBB, row-major, top row first,
// `width * height` of them (`xrgb.size() >= width * height`). The span only has to stay valid
// during the call to Platform::present.
//
// `pixel_aspect` is the displayed width of one pixel divided by its displayed height.
//   1.0       square pixels (an enhanced or widescreen image)
//   5/6       the original's 320x200 mode on a 4:3 display (kPixelAspect320x200On4x3):
//             the picture is shown 4:3, so each pixel is taller than wide.
// The displayed shape of the whole frame is therefore (width * pixel_aspect) : height.
struct VideoFrame : def::XrgbFrame {
    Opening opening{};            // black laid over the picture at the display's own resolution
    std::span<const u32> kept{};  // with an iris: pixels like `xrgb`, black but for what is seen outside of it
};

// Either straight-alpha ARGB stretched over the window with nearest sampling
// or commands for the output-resolution renderer. Version guards bitmap uploads.
using UiLayer = def::UiLayer;

void paint_ui(std::span<u32> output, int width, int height, const UiLayer& ui);

inline constexpr double kPixelAspect320x200On4x3 = (4.0 / 3.0) * 200.0 / 320.0;   // 5/6

// A rectangle in window pixels.
using PixelRect = def::Box;

// Where a frame goes in a window of out_w x out_h pixels: centred, aspect-correct, letterboxed.
// With `integer_scaling` the vertical scale is a whole number (at least 1 while it fits; the
// largest whole number that fits, else the picture is shrunk to fit instead) and the width
// follows from the aspect. Software verification uses the pixel-aligned policy.
PixelRect fit_frame(int out_w, int out_h, int frame_w, int frame_h, double pixel_aspect,
                    def::FrameScale mode);
inline PixelRect fit_frame(int out_w, int out_h, int frame_w, int frame_h, double pixel_aspect, bool integer_scaling) {
    return fit_frame(out_w, out_h, frame_w, frame_h, pixel_aspect, integer_scaling ? def::FrameScale::integer : def::FrameScale::fit);
}

}  // namespace pre2::platform
