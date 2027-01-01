// Whether two published scenes show the same picture (the presenter's repeat test and the
// palette-fade pairing). Field by field over everything the renderers read.
#pragma once

#include "game/scene.hpp"

namespace pre2::render {

// Same picture: every field the renderers read is equal (kind, counters, palette, transition,
// the gameplay record, the screen).
bool same_picture(const Scene& a, const Scene& b);
bool same_hud(const HudStrip& a, const HudStrip& b);

}  // namespace pre2::render
