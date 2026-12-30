// What the platform presents.
#pragma once

#include <span>
#include <filesystem>
#include <vector>
#include <definitive/overlay.hpp>

#include "core/int.hpp"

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
struct VideoFrame {
    int width = 0;
    int height = 0;
    std::span<const u32> xrgb;
    double pixel_aspect = 1.0;
    int density = 1;
    u64 serial = 0;    // Zero disables upload reuse.
};

// A user-interface layer: 0xAARRGGBB with straight alpha, `width * height` pixels, stretched
// over the whole window (nearest neighbour) and blended over the picture. `version` changes
// whenever the pixels do (an unchanged layer is not uploaded again).
struct UiLayer {
    int width = 0;
    int height = 0;
    std::span<const u32> argb;
    u64 version = 0;
    std::span<const def::UiDraw> drawing{};
};

std::vector<u8> load_tiles(const std::filesystem::path& file, int& side);
void paint_ui(std::span<u32> output, int width, int height, const UiLayer& ui);

inline constexpr double kPixelAspect320x200On4x3 = (4.0 / 3.0) * 200.0 / 320.0;   // 5/6

// A rectangle in window pixels.
struct PixelRect {
    int x = 0, y = 0, w = 0, h = 0;
};

// Where a frame goes in a window of out_w x out_h pixels: centred, aspect-correct, letterboxed.
// With `integer_scaling` the vertical scale is a whole number (at least 1 while it fits; the
// largest whole number that fits, else the picture is shrunk to fit instead) and the width
// follows from the aspect. Pure function: used by present() and by pointer mapping.
PixelRect fit_frame(int out_w, int out_h, int frame_w, int frame_h, double pixel_aspect,
                    def::FrameScale mode);
inline PixelRect fit_frame(int out_w, int out_h, int frame_w, int frame_h, double pixel_aspect, bool integer_scaling) {
    return fit_frame(out_w, out_h, frame_w, frame_h, pixel_aspect, integer_scaling ? def::FrameScale::integer : def::FrameScale::fit);
}

}  // namespace pre2::platform
