#pragma once

#include <definitive/settings_menu.hpp>
#include "core/int.hpp"

namespace pre2::app {

using Rect = def::Box;

constexpr u32 argb(u32 rgb, u32 alpha = 255) { return (alpha << 24) | (rgb & 0xFFFFFFu); }

namespace dialog_colour = def::dialog_colour;

class UiCanvas : public def::Canvas8 {
public:
    explicit UiCanvas(bool commands = false);
};

}  // namespace pre2::app
