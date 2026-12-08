// Player animation scripts: AdvancePlayerAnim, SetPlayerAnim, SetPlayerAnimLocked,
// IdleAnimFromDispatch (recon c/player.c; MODULE3; animation.md 2, player.md 9).
#include "core/trap.hpp"
#include "game/player.hpp"
#include "game/player_internal.hpp"

namespace pre2 {

namespace {

using tables::kAnimSeqPtrTable;
using tables::kNoPlayerAnim;
using tables::kPlayerAnimScripts;
using tables::PlayerAnimRef;

u16 anim_script_word(u16 index) {
    if (index >= kPlayerAnimScripts.size()) unreachable_quirk("player animation script read outside ds:7B9F..7CDE");
    return kPlayerAnimScripts[index];
}

PlayerAnimRef anim_seq_entry(u8 seq) {
    if (seq >= kAnimSeqPtrTable.size()) unreachable_quirk("AnimSeqPtrTable index past the table");
    return kAnimSeqPtrTable[seq];
}

}  // namespace

// AdvancePlayerAnim (MODULE3 cs:638B): one step of the script at PlayerAnimPtr.
void advance_player_anim(Sim& g) {
    PlayerSlot& p = g.st.slots.player;
    u16 ax = 0;
    PlayerAnimRef next{};
    if (p.anim_ptr == kNoPlayerAnim) {
        // quirk: PlayerAnimPtr 0000h (left by ResetRenderSlots, reached by SetPlayerAnim with a key
        // equal to CurrentAnimId 0): the word at ds:0000 (5651h, non-negative: no jump) is the
        // frame word and the pointer moves to ds:0002 (STATE_MAP.md open question 1).
        ax = null_record_x(g);
        if (s16(ax) < 0) unreachable_quirk("AdvancePlayerAnim: jump word at ds:0000");
        next = kPlayerAnimPastNullRecord;
    } else if (p.anim_ptr == kPlayerAnimPastNullRecord) {
        // quirk: a second step from ds:0002 (5756h, then the jump B957h) needs AL = 0 again with
        // PlayerVelX still 0: not reachable (STATE_MAP.md open question 1).
        unreachable_quirk("AdvancePlayerAnim: second step from PlayerAnimPtr ds:0002");
    } else {
        u16 index = p.anim_ptr.index;
        ax = anim_script_word(index);
        if (s16(ax) < 0) {
            // one relative jump in bytes; the target word is used as it is (animation.md 2)
            index = w16(index + s16(ax) / 2);
            ax = anim_script_word(index);
        }
        next = PlayerAnimRef{w16(index + 1)};
    }
    g.st.per_life.frame_flags_raw = hi8(ax);
    const u8 ah = static_cast<u8>((hi8(ax) & 0x1F) | (lo8(p.facing) & 0x80));
    p.frame = make16(lo8(ax), ah);
    p.anim_ptr = next;
}

// SetPlayerAnim (MODULE3): keyed by CurrentAnimId; a new key loads AnimSeqPtrTable[seq].
void set_player_anim(Sim& g, u8 key, u8 seq) {
    PlayerSlot& p = g.st.slots.player;
    if (p.current_anim_id == key) return;
    p.current_anim_id = key;
    p.anim_ptr = anim_seq_entry(seq);
}

// SetPlayerAnimLocked (MODULE3): keyed by SubAnimKey; a new key loads AnimSeqPtrTable[seq].
void set_player_anim_locked(Sim& g, u8 key, u8 seq) {
    PlayerSlot& p = g.st.slots.player;
    if (p.sub_anim_key == key) return;
    p.sub_anim_key = key;
    p.anim_ptr = anim_seq_entry(seq);
}

// IdleAnimFromDispatch (UpdatePlayerStateIdle loc_5DED): PlayerAnimPtr = AnimSeqPtrTable[seq],
// the first script word as the frame (high byte ORed with the facing mirror, no masking, no
// jump, FrameFlagsRaw untouched), SubAnimKey = 0.
void idle_anim_from_dispatch(Sim& g, u8 seq) {
    PlayerSlot& p = g.st.slots.player;
    const PlayerAnimRef ptr = anim_seq_entry(seq);
    p.anim_ptr = ptr;
    // quirk: an entry 0000h would read the word at ds:0000 (the idle dispatch indices 0, 2, 4
    // all have scripts; kept for completeness)
    const u16 ax = (ptr == kNoPlayerAnim) ? null_record_x(g) : anim_script_word(ptr.index);
    const u8 dh = lo8(p.facing) & 0x80;
    p.frame = make16(lo8(ax), static_cast<u8>(hi8(ax) | dh));
    p.sub_anim_key = 0;
}

u8 player_anim_ptr_low_byte(const Sim& g) {
    const PlayerAnimRef ptr = g.st.slots.player.anim_ptr;
    if (ptr == kNoPlayerAnim) return 0x00;           // ds:0000
    if (ptr == kPlayerAnimPastNullRecord) return 0x02;   // ds:0002
    return lo8(w16(0x7B9F + 2 * ptr.index));
}

}  // namespace pre2
