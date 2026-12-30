#pragma once

#include <definitive/ui_canvas.hpp>
#include "core/int.hpp"

namespace pre2::app {

using Rect = def::Box;

constexpr u32 argb(u32 rgb, u32 alpha = 255) { return (alpha << 24) | (rgb & 0xFFFFFFu); }

// The colours the dialogs share (the settings overlay, the pause dialog, the level select).
namespace dialog_colour {
inline constexpr u32 kDim = argb(0x000000, 150);   // over the game picture
inline constexpr u32 kPanel = argb(0x1C2230, 240);
inline constexpr u32 kBorder = argb(0x8090B0);
inline constexpr u32 kTitle = argb(0xFFE080);
inline constexpr u32 kText = argb(0xE8E8E8);
inline constexpr u32 kMuted = argb(0x8890A0);
inline constexpr u32 kValue = argb(0x90D0FF);
inline constexpr u32 kSelected = argb(0x3A4A70);
}  // namespace dialog_colour

class UiCanvas : public def::Canvas8 {
public:
    explicit UiCanvas(bool commands = false);
};

}  // namespace pre2::app
