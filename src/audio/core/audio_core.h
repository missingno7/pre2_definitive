// The names under which tests/audio/parity_test.cpp reads the reference data (the C core's
// interface before the core became typed C++). New code uses reference_data.hpp.
#pragma once

#include "audio/core/reference_data.hpp"

namespace pre2::audio {

inline constexpr const auto& ac_ref_song_tail = reference::kSongTails;
inline constexpr const auto& ac_ref_irq_table = reference::kAfterOrderTable;
inline constexpr const auto& ac_ref_char_table = reference::kAfterVolumeTable;

}  // namespace pre2::audio
