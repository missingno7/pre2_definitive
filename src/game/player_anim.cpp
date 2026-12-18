// Player animation scripts: stepping a script, choosing one, showing a script's first frame
// (recon c/player.c AdvancePlayerAnim, SetPlayerAnim, SetPlayerAnimLocked, IdleAnimFromDispatch;
// animation.md 2, player.md 9).
//
// A script is a list of frame words in tables::kPlayerAnimScripts; a negative word jumps back
// (normally to loop). The high byte of a frame word carries script flags (bit 6: the attack's
// release frame), which the step reports in per_life.frame_flags_raw.
#include "core/trap.hpp"
#include "game/player.hpp"
#include "game/player_internal.hpp"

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

PlayerAnimRef script_start(u8 script) {
    if (script >= kAnimSeqPtrTable.size()) unreachable_quirk("AnimSeqPtrTable index past the table");
    return kAnimSeqPtrTable[script];
}

}  // namespace

// Original: AdvancePlayerAnim.
void advance_player_anim(Sim& g) {
    PlayerSlot& p = g.st.slots.player;
    u16 word = 0;
    PlayerAnimRef next{};
    if (p.anim_ptr == kNoPlayerAnim) {
        // quirk: no script loaded in this life (the reset leaves none; a first SetPlayerAnim with
        // key 0 keeps it). The original reads the word at the start of its data (0x5651,
        // non-negative: no jump) as the frame word and moves on to the next word
        // (STATE_MAP.md open question 1).
        word = null_record_x(g);
        if (static_cast<i16>(word) < 0) unreachable_quirk("AdvancePlayerAnim: jump word in the null data word");
        next = kPlayerAnimPastNullRecord;
    } else if (p.anim_ptr == kPlayerAnimPastNullRecord) {
        // set_player_anim replaces this cursor before any caller can step it (DEVIATIONS.md,
        // "null animation walk").
        unreachable_quirk("AdvancePlayerAnim: step from the cursor past the null data word");
    } else {
        int index = p.anim_ptr.index;
        word = script_word(index);
        const i16 jump_bytes = static_cast<i16>(word);
        if (jump_bytes < 0) {
            // one jump back, by bytes (two per word); the word it lands on is the frame
            index += jump_bytes / 2;
            word = script_word(index);
        }
        next = PlayerAnimRef{static_cast<u16>(index + 1)};
    }
    g.st.per_life.frame_flags_raw = hi8(word);
    p.frame = static_cast<u16>((word & kFrameNumberMask) | facing_mirror(p));
    p.anim_ptr = next;
}

// Original: SetPlayerAnim. Starts the script `script` when `key` differs from the current
// animation key; the same key lets the running script continue.
void set_player_anim(Sim& g, u8 key, u8 script) {
    PlayerSlot& p = g.st.slots.player;
    if (p.current_anim_id == key) {
        // deviation (DEVIATIONS.md, "null animation walk"): with no script loaded since
        // ResetRenderSlots and key 0 on two frames running (charge held against a wall from the
        // first frame of a life), the original steps on from its data word 2: a jump word into the font
        // sheet, then font bytes, palette and map tables and finally live state as frame words,
        // each frame's size read from unrelated memory. That walk is a property of the DOS
        // memory image, which this program does not have; the script the caller names is loaded
        // instead, as for any other key.
        if (p.anim_ptr == kPlayerAnimPastNullRecord) p.anim_ptr = script_start(script);
        return;
    }
    p.current_anim_id = key;
    p.anim_ptr = script_start(script);
}

// Original: SetPlayerAnimLocked. As set_player_anim, for the idle variations, keyed by their own
// key (sub_anim_key, cleared on every state change).
void set_player_anim_locked(Sim& g, u8 key, u8 script) {
    PlayerSlot& p = g.st.slots.player;
    if (p.sub_anim_key == key) return;
    p.sub_anim_key = key;
    p.anim_ptr = script_start(script);
}

// Original: IdleAnimFromDispatch (inside UpdatePlayerStateIdle). Loads the script and shows its
// first word as the frame, as it is: mirrored from the facing, flag bits not stripped, no jump
// followed, the script flags not reported. Clears the idle-variation key.
void show_first_frame_of_script(Sim& g, u8 script) {
    PlayerSlot& p = g.st.slots.player;
    const PlayerAnimRef start = script_start(script);
    p.anim_ptr = start;
    // quirk: a script without words would show the data word the unset cursor reads (the idle
    // scripts 0, 2 and 4 that reach this all have words; kept for completeness)
    const u16 word = (start == kNoPlayerAnim) ? null_record_x(g) : script_word(start.index);
    p.frame = word | facing_mirror(p);
    p.sub_anim_key = 0;
}

// The cursor's low byte as the original program held it: a data address, the scripts starting
// at 0x7B9F, or 0 / 2 for the unset cursor and the one after it.
u8 player_anim_cursor_low_byte(const Sim& g) {
    constexpr u16 kScriptsAddress = 0x7B9F;
    const PlayerAnimRef cursor = g.st.slots.player.anim_ptr;
    if (cursor == kNoPlayerAnim) return 0x00;
    if (cursor == kPlayerAnimPastNullRecord) return 0x02;
    return lo8(static_cast<u16>(kScriptsAddress + 2 * cursor.index));
}

}  // namespace pre2
