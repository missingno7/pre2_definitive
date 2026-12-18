// Animation scripts: the player's, the projectiles', the creatures', the intro scene's and the
// game-over orbits'. A script is a list of 16-bit words: a negative word jumps back by its value
// in bytes (two bytes a word), any other word is a frame (with flag bits of its own per script).
// One step reads the word at the cursor, following a jump; the cursor then moves past the word
// it read.
#pragma once

#include "core/int.hpp"

namespace pre2 {

constexpr bool is_script_jump(u16 word) { return (word & 0x8000) != 0; }

// How far a step follows jumps. The player's, the projectiles' and the intro scene's scripts
// follow one jump (the word it lands on is the frame, whatever it is); the creatures' and the
// game-over orbits' follow jumps until they reach a frame.
enum class FollowJumps : u8 { One, All };

struct ScriptWord {
    int index;   // where the frame word is
    u16 word;
};

// The frame word of a step from `index`; `word_at(index)` reads the script's table.
template <class WordAt>
constexpr ScriptWord read_script_step(int index, FollowJumps follow, WordAt word_at) {
    u16 word = word_at(index);
    while (is_script_jump(word)) {
        index += static_cast<i16>(word) / 2;
        word = word_at(index);
        if (follow == FollowJumps::One) break;
    }
    return {index, word};
}

}  // namespace pre2
