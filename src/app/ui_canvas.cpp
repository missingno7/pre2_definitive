#include "app/ui_canvas.hpp"
#include "app/vga_font8x8.hpp"

namespace pre2::app {
UiCanvas::UiCanvas(bool commands) : Canvas8(commands ? nullptr : &kVgaFont8x8) {}
}  // namespace pre2::app
