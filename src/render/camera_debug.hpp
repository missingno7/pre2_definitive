// A developer overlay of the gameplay camera: draws the facts of Presenter::camera_debug() over
// the picture the presenter rendered (logical pixels, thin lines in distinct colours):
//   yellow   the modern camera's horizontal dead zone (two columns)
//   green    the modern camera's vertical band (two rows)
//   white    the body anchor (a small cross, kBodyAbove above the feet; magenta while held)
//   cyan     the horizontal lead (a short row above the anchor, its length the lead)
//   red      the simulation's window             orange   the region's bounds
//   lime     regular sprites                     pink     margin sprites (the cel boxes as placed)
// The zone, band, anchor and lead only with the modern camera. Pure: writes only `frame`.
#pragma once

#include "render/presenter.hpp"

namespace pre2::render {

void draw_camera_debug(const CameraDebug& debug, RgbFrame& frame, int density = 1);

}  // namespace pre2::render
