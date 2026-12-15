// The music files (*.TRK): SQZ-packed ProTracker modules, kept as bytes for the audio engine.
//
// A damaged music file is not a reason to refuse the game. The original does not check one: the
// size in the header only reserves memory, the decoder stops at the stream's end code, and the
// module is played as it came out (LoadSqzFile, ActivateResourceSlot). The same is done here as
// far as it is defined; where the original would read memory it does not own, the track is
// silent instead.
#pragma once

#include <span>
#include <string_view>
#include <vector>

#include "core/int.hpp"

namespace pre2::assets {

enum class MusicCondition {
    Intact,    // decodes to the declared size and describes a module
    Altered,   // decodes to another size, but still describes a module: played as it is
    Unusable,  // does not decode, or describes no module the player can follow: silent
};

struct MusicFile {
    std::vector<u8> module;   // never empty: silent_module() when Unusable
    MusicCondition condition = MusicCondition::Intact;
};

// `name` is used in error messages only. Never throws for the file's content.
MusicFile decode_music(std::span<const u8> file, std::string_view name);

// Whether the loader's rebuild can describe the module: a complete header, 1..128 orders, and
// patterns that end within the 64 KiB the rebuild walks.
bool is_playable_module(std::span<const u8> module);

// A valid module of one empty pattern and no samples.
std::vector<u8> silent_module();

}  // namespace pre2::assets
