// A developer overlay of the presentation camera: draws the facts of Presenter::camera_debug()
// over the picture the presenter rendered (logical pixels, thin lines in distinct colours):
//   yellow   the follow camera's horizontal dead zone (two columns)
//   green    the ground band (two rows)          cyan     the air band (two rows)
//   magenta  the fall line in force (a row, while a fall moves it)
//   white    the body anchor (a small cross, kBodyAbove above the feet)
//   red      the simulation's window             blue     the coverage of the scene's lists
//   orange   the region's bounds
//   lime     regular sprites                     pink     margin sprites (the cel boxes as placed)
// Bands and the zone only with the follow camera. Pure: writes only `frame`.
#pragma once

#include "render/presenter.hpp"

namespace pre2::render {

void draw_camera_debug(const CameraDebug& debug, RgbFrame& frame);

}  // namespace pre2::render
