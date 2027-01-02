// The size and the hot spot of a sprite frame, as the rules measure it: collision, contacts, the
// view test.
#pragma once

#include "core/int.hpp"
#include "game/tables/sprites.hpp"

namespace pre2 {

struct Sim;

// Two frames outside the sprite tables are measured in play: the hero's opening charge
// (kOpeningChargeWord, player.hpp) and a free slot (a leaf of the tree, tested before its slot
// shows it). The original reads the data behind its tables for them, and the rules go by what
// they find there.
tables::FrameMetrics frame_metrics(const Sim& g, u16 frame_number);

}  // namespace pre2
