#include "app/ui_canvas.hpp"

namespace pre2::app {
UiCanvas::UiCanvas(bool commands) : Canvas8(commands ? nullptr : &def::font8) {}
}  // namespace pre2::app
