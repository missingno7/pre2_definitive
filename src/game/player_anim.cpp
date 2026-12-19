// Player animation scripts: stepping a script, choosing one, showing a script's first frame
// (recon c/player.c AdvancePlayerAnim, SetPlayerAnim, SetPlayerAnimLocked, IdleAnimFromDispatch;
// animation.md 2, player.md 9).
//
// A script is a list of frame words in tables::kPlayerAnimScripts; a negative word jumps back
// (normally to loop). The high byte of a frame word carries script flags (bit 6: the attack's
// release frame), which the step reports in per_life.player.frame_flags_raw.
#include "core/trap.hpp"
#include "game/player.hpp"
#include "game/original_layout.hpp"
#include "game/player_internal.hpp"
#include "game/script.hpp"

namespace pre2 {

namespace {

using tables::kAnimSeqPtrTable;
using tables::kNoPlayerAnim;
using tables::kPlayerAnimScripts;
using tables::PlayerAnimRef;

u16 script_word(int index) {
    if (index < 0 || index >= static_cast<int>(kPlayerAnimScripts.size())) {
        unreachable_quirk("player animation script read outside its table");
    }
    return kPlayerAnimScripts[static_cast<std::size_t>(index)];
}

PlayerAnimRef script_start(PlayerAnim script) {
    if (index_of(script) >= kAnimSeqPtrTable.size()) unreachable_quirk("AnimSeqPtrTable index past the table");
    return kAnimSeqPtrTable[index_of(script)];
}

}  // namespace

// Original: AdvancePlayerAnim.
void advance_player_anim(Sim& g) {
    PlayerSlot& p = g.st.slots.player;
    u16 word = 0;
    PlayerAnimRef next{};
    if (p.anim_cursor == kNoPlayerAnim) {
        // quirk: no script loaded in this life (the reset leaves none; a first SetPlayerAnim with
        // key 0 keeps it). The original reads the word at the start of its data (0x5651,
        // non-negative: no jump) as the frame word and moves on to the next word
        // (STATE_MAP.md open question 1).
        word = null_record_x(g);
        if (static_cast<i16>(word) < 0) unreachable_quirk("AdvancePlayerAnim: jump word in the null data word");
        next = kPlayerAnimPastNullRecord;
    } else if (p.anim_cursor == kPlayerAnimPastNullRecord) {
        // set_player_anim replaces this cursor before any caller can step it (DEVIATIONS.md,
        // "null animation walk").
        unreachable_quirk("AdvancePlayerAnim: step from the cursor past the null data word");
    } else {
        const ScriptWord step = read_script_step(p.anim_cursor.index, FollowJumps::One, script_word);
        word = step.word;
        next = PlayerAnimRef{static_cast<u16>(step.index + 1)};
    }
    g.st.per_life.player.frame_flags_raw = hi8(word);
    p.frame = frame_number(word) | mirror_bit(faces_left(p));
    p.anim_cursor = next;
}

// Original: SetPlayerAnim. Starts the script `script` when `key` differs from the current
// animation key; the same key lets the running script continue.
void set_player_anim(Sim& g, AnimKey key, PlayerAnim script) {
    PlayerSlot& p = g.st.slots.player;
    if (p.current_anim_id == key) {
        // deviation (DEVIATIONS.md, "null animation walk"): with no script loaded since
        // ResetRenderSlots and key 0 on two frames running (charge held against a wall from the
        // first frame of a life), the original steps on from its data word 2: a jump word into the font
        // sheet, then font bytes, palette and map tables and finally live state as frame words,
        // each frame's size read from unrelated memory. That walk is a property of the DOS
        // memory image, which this program does not have; the script the caller names is loaded
        // instead, as for any other key.
        if (p.anim_cursor == kPlayerAnimPastNullRecord) p.anim_cursor = script_start(script);
        return;
    }
    p.current_anim_id = key;
    p.anim_cursor = script_start(script);
}

// Original: SetPlayerAnimLocked. As set_player_anim, for the idle variations, keyed by their own
// key (sub_anim_key, cleared on every state change).
void set_player_anim_locked(Sim& g, PlayerAnim key, PlayerAnim script) {
    PlayerSlot& p = g.st.slots.player;
    if (p.sub_anim_key == key) return;
    p.sub_anim_key = key;
    p.anim_cursor = script_start(script);
}

// Original: IdleAnimFromDispatch (inside UpdatePlayerStateIdle). Loads the script and shows its
// first word as the frame, as it is: mirrored from the facing, flag bits not stripped, no jump
// followed, the script flags not reported. Clears the idle-variation key.
void show_first_frame_of_script(Sim& g, PlayerAnim script) {
    PlayerSlot& p = g.st.slots.player;
    const PlayerAnimRef start = script_start(script);
    p.anim_cursor = start;
    // quirk: a script without words would show the data word the unset cursor reads (the idle
    // scripts 0, 2 and 4 that reach this all have words; kept for completeness)
    const u16 word = (start == kNoPlayerAnim) ? null_record_x(g) : script_word(start.index);
    p.frame = word | mirror_bit(faces_left(p));
    p.sub_anim_key = kNoIdleVariation;
}

}  // namespace pre2
