#include "audio/core/quirks.hpp"

namespace pre2::audio::core {

u8 pattern_at_order(const State& s, u16 order) {
    if (order < kOrderTableBytes) return s.song.orders[order];
    const unsigned past = order - kOrderTableBytes;
    return past < sizeof reference::kAfterOrderTable ? reference::kAfterOrderTable[past] : u8{0};
}

void store_loop_end_at_instrument_index(State& s, u16 instrument, u16 loop_end) {
    Channel& first = s.channels[0];
    switch (instrument) {
        case 0: first.end = loop_end; break;
        case 1: first.effect = loop_end; break;
        case 2: first.note = loop_end; break;
        case 3: first.volume_slide = loop_end; break;
        default: s.instruments[instrument - 4u].length = loop_end; break;
    }
}

}  // namespace pre2::audio::core
