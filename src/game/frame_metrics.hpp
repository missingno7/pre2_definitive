// The size and the hot spot of a sprite frame, as the rules measure it: collision, contacts, the
// view test.
#pragma once

#include "core/int.hpp"
#include "game/tables/sprites.hpp"

namespace pre2 {

struct Sim;

// Three frames outside the sprite tables are measured in play. kFrameCount, the empty entry that
// ends them, has no size: a dropper killed by a grenade while it dies shows it. For the hero's
// opening charge (kOpeningChargeWord, player.hpp) and a free slot (a leaf of the tree, tested
// before its slot shows it) the original reads the data behind its tables, and the rules go by
// what they find there.
tables::FrameMetrics frame_metrics(const Sim& g, u16 frame_number);

}  // namespace pre2
