// The trail, extra lives and collection rewards: UpdatePopupRing and the UpdateHud head of
// c/level.c; IncrementPlayerLives and ApplyCollectionRewards of c/player.c.
// items-and-scoring.md, entities.md 4.
#include "core/trap.hpp"
#include "game/effects.hpp"
#include "game/level.hpp"
#include "game/present.hpp"
#include "game/sim.hpp"

namespace pre2 {

namespace {

inline constexpr u16 kTrailEndFrame = 0x3A;        // trail sprites 35h..39h, then gone
inline constexpr u8 kMaxLives = 99;
inline constexpr u32 kPointsPerExtraLife = 25000;
inline constexpr u16 kExtraLifePopupFrame = 0xE3;
inline constexpr u8 kAllBonusLetters = 0x1F;       // B, O, N, U, S: bits 0..4
inline constexpr u16 kFridgeFrame = 0x6E;          // the bonus the five letters give
inline constexpr int kFridgeDropHeight = 112;      // pixels above the player's feet
inline constexpr u8 kBonusFlashFrames = 44;
inline constexpr u8 kUtensilBits = 0x38;           // fork, knife, spoon: special items 3..5
inline constexpr u16 kTransformFrames = 660;       // creatures stay transformed this long

}  // namespace

// UpdatePopupRing: the five trail sprites, backwards from the newest (PopupRingHead): each rises
// one pixel and steps its frame; past frame 39h it is gone.
void update_popup_ring(Sim& g) {
    GameState& s = g.st;
    unsigned k = s.life.popup_ring_head;
    for (unsigned n = 0; n < kTrailSlots; ++n) {
        TrailSlot& t = s.slots.trail[k];
        // quirk: the original masks the frame before its free test, so the test never holds and
        // a free slot is processed too: its Y drops and its frame (0xFFFF -> 0x2000) stays 0xFFFF.
        const u16 next = (t.frame & kFrameNumberMask) + 1;
        --t.y;
        const u16 frame = next >= kTrailEndFrame ? kSlotFree : next;
        if (frame == kSlotFree && !t.is_free()) bump_slot_generation(g, kSlotTrail0 + k);   // rule (b)
        t.frame = frame;
        k = k == 0 ? kTrailSlots - 1 : k - 1;
    }
}

// IncrementPlayerLives.
void increment_player_lives(Sim& g) {
    const u8 lives = g.st.game.lives;
    if (lives == kMaxLives) return;
    // 99 lives is the limit, and this is the only place that adds one. More than 99 can only come
    // from a trainer poking the counter, and the original punishes it: the next life makes it write
    // IRET over the first byte of its own DrawSpriteObjects, so the game crashes at the next
    // picture. Here it means that the state was broken.
    if (lives > kMaxLives) unreachable_quirk("IncrementPlayerLives: more than 99 lives (the original's anti-trainer trap)");
    g.st.game.lives = lives + 1;
}

// UpdateHud head: one life for every 25000 points; one extra-life popup at the player per update
// that found new ones.
void award_extra_lives(Sim& g) {
    GameState& s = g.st;
    const u32 score = static_cast<u32>(s.game.score_high) << 16 | s.game.score_low;
    const u32 blocks = score / kPointsPerExtraLife;
    if (blocks > 0xFFFFu) unreachable_quirk("UpdateHud: score / 25000 above 0xFFFF (DIV fault)");
    const u16 new_blocks = static_cast<u16>(blocks) - s.game.extra_life_blocks;
    if (new_blocks == 0) return;
    s.game.extra_life_blocks += new_blocks;
    // The lives are counted down in a byte until it turns negative: 1..128 new blocks (the low
    // byte) give as many lives, a low byte above 80h gives none.
    const unsigned low = new_blocks & 0xFF;
    const unsigned lives = low <= 128 ? low : 0;
    for (unsigned i = 0; i < lives; ++i) increment_player_lives(g);
    spawn_score_popup(g, kExtraLifePopupFrame, kSlotPlayer);
}

// ApplyCollectionRewards: all five BONUS letters drop the fridge above the player and flash; else
// the three utensils transform the creatures for a while.
void apply_collection_rewards(Sim& g) {
    GameState& s = g.st;
    if (s.game.bonus_letter_mask == kAllBonusLetters) {
        s.scratch.effect_origin_x = s.slots.player.x;
        s.scratch.effect_origin_y = s.slots.player.y - kFridgeDropHeight;
        s.scratch.effect_frame = kFridgeFrame;
        (void)spawn_effect_burst(g, 0, 0, 1);
        s.game.bonus_letter_mask = 0;
        s.per_life.bonus_complete_flag = 1;
        s.per_life.bonus_flash_timer = kBonusFlashFrames;
        return;
    }
    if ((s.game.special_item_mask & kUtensilBits) == kUtensilBits) {
        s.game.special_item_mask &= ~kUtensilBits;
        s.per_life.enemy_transform_timer = kTransformFrames;
    }
}

}  // namespace pre2
