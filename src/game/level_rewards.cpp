// Trail ring, extra lives and collection rewards: UpdatePopupRing (MODULE3 cs:581E), the
// UpdateHud head (cs:45AF..45DF) of c/level.c; IncrementPlayerLives (cs:65D6) and
// ApplyCollectionRewards (cs:67D7) of c/player.c. items-and-scoring.md, entities.md 4.
#include "core/trap.hpp"
#include "game/effects.hpp"
#include "game/level.hpp"
#include "game/level_internal.hpp"
#include "game/sim.hpp"

namespace pre2 {

// UpdatePopupRing (MODULE3 cs:581E): trail slots 6..10 backwards from PopupRingHead.
void update_popup_ring(Sim& g) {
    GameState& s = g.st;
    unsigned k = s.life.popup_ring_head;
    for (unsigned n = 0; n < kTrailSlots; ++n) {
        TrailSlot& t = s.slots.trail[k];
        // quirk: the frame is masked before the free test, so a free slot (FFFFh -> 1FFFh) is
        // processed too: its Y drops and its frame stays FFFFh (2000h >= 3Ah).
        u16 ax = t.frame & kFrameNumberMask;
        if (ax != kSlotFree) {
            ax = w16(ax + 1);
            t.y = w16(t.y - 1);
            if (ax >= 0x3A) ax = kSlotFree;
            if (ax == kSlotFree && !t.is_free()) bump_slot_generation(g, kSlotTrail0 + k);   // rule (b)
            t.frame = ax;
        }
        k = k == 0 ? kTrailSlots - 1 : k - 1;
    }
}

// IncrementPlayerLives (MODULE3 cs:65D6).
void increment_player_lives(Sim& g) {
    const u8 v = g.st.game.lives;
    if (v == 0x63) return;
    // 99 lives is the limit, and this is the only place that adds one. More than 99 can only come
    // from a trainer poking the counter, and the original punishes it: the next life makes it write
    // IRET over the first byte of its own DrawSpriteObjects, so the game crashes at the next
    // picture. Here it means that the state was broken.
    if (v > 0x63) unreachable_quirk("IncrementPlayerLives: more than 99 lives (the original's anti-trainer trap)");
    g.st.game.lives = b8(v + 1);
}

// UpdateHud head (MODULE3 cs:45AF..45DF): the 25000-point extra lives.
void award_extra_lives(Sim& g) {
    GameState& s = g.st;
    const u32 score = static_cast<u32>(s.game.score_high) << 16 | s.game.score_low;
    const u32 q = score / 25000u;
    if (q > 0xFFFFu) unreachable_quirk("UpdateHud: score / 25000 above FFFFh (DIV fault)");
    const u16 diff = w16(static_cast<int>(q) - s.game.extra_life_blocks);
    if (diff == 0) return;
    s.game.extra_life_blocks = w16(s.game.extra_life_blocks + diff);
    u8 al = lo8(diff);
    for (;;) {   // loc_45D3: dec al; jns (a low byte above 80h adds none)
        al = b8(al - 1);
        if ((al & 0x80) != 0) break;
        increment_player_lives(g);
    }
    spawn_debris_element(g, 0x00E3, kSlotPlayer);
}

// ApplyCollectionRewards (MODULE3 cs:67D7).
void apply_collection_rewards(Sim& g) {
    GameState& s = g.st;
    if (s.game.bonus_letter_mask == 0x1F) {
        s.scratch.effect_origin_x = s.slots.player.x;
        s.scratch.effect_origin_y = w16(s.slots.player.y - 0x70);
        s.scratch.effect_frame = 0x6E;
        (void)spawn_effect_burst(g, 0, 0, 1);
        s.game.bonus_letter_mask = 0;
        s.per_life.bonus_complete_flag = 1;
        s.per_life.bonus_flash_timer = 0x2C;
        return;
    }
    if ((s.game.special_item_mask & 0x38) == 0x38) {
        s.game.special_item_mask = b8(s.game.special_item_mask & 0xC7);
        s.per_life.enemy_transform_timer = 0x294;
    }
}

}  // namespace pre2
