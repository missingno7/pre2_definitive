// Effects: what the player touches each frame (recon c/effects.c ProcessPlayerContacts with its
// handler blocks). entities.md 9 (the player's body against the creatures), items-and-scoring.md
// 2-5 (pickups, hazards, exits, checkpoints, scoring), level-progression.md (exits and warps).
#include "game/effects.hpp"

#include "core/trap.hpp"
#include "game/effects_internal.hpp"
#include "game/level.hpp"
#include "game/objects.hpp"
#include "game/player.hpp"
#include "game/present.hpp"
#include "game/sound.hpp"
#include "game/tables/items.hpp"

namespace pre2 {

using namespace effects_detail;

namespace {

inline constexpr u8 kHurtBlink = 44;   // PlayerHurtTimer: frames of blinking invulnerability
inline constexpr u8 kHurtAnim = 8;     // CurrentAnimId of the hurt pose
inline constexpr u8 kShakeSmall = 7;   // ShakeMagnitude of a bump, a scatter or a bouncing bonus
inline constexpr u8 kShakeBomb = 9;

// ---- the player's body against the creatures ---------------------------------------------------

inline constexpr u8 kMaxBounces = 11;          // bounces on one creature that still count
inline constexpr u8 kStompsToKill = 2;         // the third stomp kills
inline constexpr u16 kFirstStompPopupFrame = 0x52;   // stomp popups 52h, 54h, 56h
inline constexpr i16 kBounceSpeed = -64;       // up, 1/16 pixel per frame
inline constexpr i16 kHighBounceSpeed = -224;  // with Up held
inline constexpr i16 kStompReboundSpeed = -96;
inline constexpr i16 kGentleLandingSpeed = 32; // a flying player falling at most this fast only rebounds
inline constexpr i16 kHurtRecoilSpeed = -128;
inline constexpr i16 kStompedFlightSpeed = -200;   // a stomped creature flies up and away

// The player rebounds off a creature: the end of the contact pass.
void rebound(Sim& g, i16 speed_y) {
    GameState& s = g.st;
    s.slots.player.vel_y = speed_y;
    s.per_life.fall_counter = 0;
    s.slots.player.y -= s.scratch.landing_depth;
}

// The player is hurt by creature c: recoil, and the vehicle or one heart is lost; below no
// hearts the player dies.
void hurt_by_creature(Sim& g, unsigned c) {
    GameState& s = g.st;
    start_sound_effect(g, sfx::kCreatureHurts, slot_sound_source(child_at(s, c), child_render_slot(c)));
    spawner_of(g, c).flags &= ~assets::kEntFall;   // this creature will now die by bursting
    PlayerSlot& player = s.slots.player;
    player.blink = kHurtBlink;
    s.per_life.attack_anim_lock = 0;
    player.vel_y = speed_word(kHurtRecoilSpeed);
    player.vel_x = -4 * player.vel_x;   // thrown back, faster
    s.per_life.player_air_flags = 0;
    const u8 had_vehicle = s.per_life.player_alt_mode_flag;
    s.per_life.player_alt_mode_flag = 0;
    if (had_vehicle != 0) return;
    --s.life.energy;
    if (static_cast<i8>(s.life.energy) < 0) trigger_player_respawn_core(g);
}

// The player touches creature c (alive, drawn, can be hit). Returns true when the pass ends (a
// bounce, a stomp or a hurt), false to go on with the next creature (the utensils' power: the
// touch kills the creature).
bool creature_contact(Sim& g, unsigned c) {
    GameState& s = g.st;
    ChildSlot& creature = child_at(s, c);
    PlayerSlot& player = s.slots.player;
    if (s.per_life.enemy_transform_timer != 0) {
        kill_creature(g, c, kSlotPlayer);
        return false;
    }
    // Not landing on it, or moving up: hurt.
    if (s.scratch.landing_flag == 0 || static_cast<i16>(player.vel_y) < 0) {
        hurt_by_creature(g, c);
        return true;
    }
    if (s.per_life.player_air_flags == 0) {
        // Not flying: a bounce. Every second bounce up to the 11th shows a growing popup.
        start_sound_effect(g, sfx::kBounce, slot_sound_source(creature, child_render_slot(c)));
        const u8 bounces = creature.hit_counter >> 2;
        if (bounces != kMaxBounces) {
            creature.hit_counter += 4;
            const unsigned counted = bounces + 1u;
            if (counted % 2 == 0) spawn_debris_element(g, tables::kStompPopupFrames[counted / 2], kSlotPlayer);
        }
        rebound(g, s.input.input_up != 0 ? kHighBounceSpeed : kBounceSpeed);
        return true;
    }
    // Flying (a vehicle in flight, or a glide): a gentle landing only rebounds, a fast one stomps.
    const i16 fall_speed = player.vel_y;
    if (fall_speed <= kGentleLandingSpeed) {
        rebound(g, kStompReboundSpeed);
        return true;
    }
    const u8 stomps = creature.hit_counter & 3;
    spawn_debris_element(g, kFirstStompPopupFrame + 2 * stomps, kSlotPlayer);
    creature.set_flags(creature.flags() | kFlagsFlash);
    if (stomps != kStompsToKill) {
        ++creature.hit_counter;
        rebound(g, kStompReboundSpeed);
        return true;
    }
    // The third stomp: the creature flies up and away from the player, three times as fast
    // sideways as the player fell.
    creature.state = kChildDying;
    skip_script_to_marker(g, c);
    spawner_of(g, c).flags &= ~assets::kEntTerrain;
    creature.vel_y = speed_word(kStompedFlightSpeed);
    const bool right_of_player = static_cast<i16>(creature.x) > static_cast<i16>(player.x);
    creature.vel_x = 3 * (right_of_player ? fall_speed : -fall_speed);
    return true;
}

// ---- pickups and particles -------------------------------------------------------------------

enum class Pass { Next, End };

// Pickup types: frame number - 35h (the level load rebases the frames so that the type does not
// depend on the level), in the order the contact tests them (items-and-scoring.md 3).
namespace pickup {
inline constexpr u16 kTypeBase = 0x35;
inline constexpr u16 kFireflyScatter = 0x91;   // scatters the fireflies, then counts as a tally item
inline constexpr u16 kOpenExit = 0xE2;
inline constexpr u16 kWarp = 0x102;
inline constexpr u16 kCheckpoint = 0xE4;
inline constexpr u16 kExtraLife = 0xAE;
inline constexpr u16 kWeapon0 = 0x0D, kWeapon1 = 0xB6, kWeapon2 = 0x2C, kWeapon3 = 0xE0;
inline constexpr u16 kLastFood = 0x14;           // 00h..14h: food, a piece of energy each
inline constexpr u16 kFirstBonusLetter = 0x27;   // 27h..2Bh: B, O, N, U, S (15h..26h: nothing)
inline constexpr u16 kLastBonusLetterRange = 0x2C;
inline constexpr u16 kFirstSpecialItem = 0x2D;   // 2Dh..32h: SpecialItemMask bits 0..5
inline constexpr u16 kLastSpecialItem = 0x32;
inline constexpr unsigned kKeyBit = 1;           // 2Eh: the key, opens the exits
inline constexpr u16 kLastBigBonus = 0x40;       // 33h..40h
inline constexpr u16 kLastVehicle = 0x4A;        // 41h..4Ah
inline constexpr u16 kLastTallyItem = 0xA6;      // 4Bh..A6h
inline constexpr u16 kEnergyScatter = 0xA7, kEnergyScatter2 = 0xA8;
inline constexpr u16 kSmartBomb = 0xA9;
inline constexpr u16 kTransmute = 0xAA;
inline constexpr u16 kEnergy = 0xAD;
inline constexpr u16 kLightsOn = 0xB4;
inline constexpr u16 kLightsOff = 0xB5;
inline constexpr u16 kFirstTallyIndexType = 0x39;   // ItemTallyCounts index = type - 39h
}  // namespace pickup

// Frame numbers (not types) the contact pass knows.
inline constexpr u16 kHazardFrame = 0x1CA, kHazardFrame2 = 0x1CB;   // touching hurts (no pickup)
inline constexpr u16 kDormantExitFrame = 0x116, kOpenExitFrame = 0x117;
inline constexpr u16 kUsedCheckpointFrame = 0x118, kCheckpointFrame = 0x119;
inline constexpr u16 kFoodPopupFrame = 0xE2, kScatterPopupFrame = 0xE4, kSmartBombPopupFrame = 0xE6,
                     kTransmutePopupFrame = 0xE7;
inline constexpr i16 kExitMinPlayerY = 32;   // an exit in the top two tile rows does not work
inline constexpr i16 kFallingBonusSpeed = 128;   // a big bonus falling this fast bounces off the player
inline constexpr i16 kBonusBounceSpeedX = 32;
inline constexpr u8 kFullEnergy = 3;
inline constexpr u8 kLevelEndExit = 1;      // LevelEndMode
inline constexpr u8 kLevelEndWarp = 0xFF;
inline constexpr u8 kFireflyFlee = 7;       // Firefly::flee: the fireflies scatter
inline constexpr u8 kAnimRestart = 0xFF;    // CurrentAnimId matching no state: forces an animation reload
inline constexpr u8 kPiecesPerHeart = 6;
inline constexpr u8 kAllBonusLetters = 5;

// The player has taken the record in render slot `slot`; it acts by its type.
struct PickupContact {
    Sim& g;
    PoolSlot& p;
    unsigned slot;

    void sound(u16 id) { start_sound_effect(g, id, slot_sound_source(p, slot)); }

    // The level's pickup behind a draw-list record is gone for the level (a particle has none).
    void retire_pickup() {
        if (p.link.index != SourceRef::kNone)
            g.st.live.effect_sources[p.link.index].frame = assets::kEffectSourceUnused;
    }

    Pass retire_and_next() {
        retire_pickup();
        return Pass::Next;
    }

    // A popup over the record (which also retires its pickup: spawn_debris_element).
    Pass popup_and_next(u16 frame) {
        spawn_debris_element(g, frame, slot);
        return Pass::Next;
    }

    // Every live creature that was drawn and can be hit (the smart bomb and transmute targets).
    template <class F>
    void each_target_creature(F&& f) {
        // c/effects.c (A9h / AAh): the creature pool's current capacity.
        for (unsigned c = 0; c < pool_count(g.st, PoolKind::Child); ++c) {
            ChildSlot& creature = child_at(g.st, c);
            if (creature.frame == kSlotFree) continue;
            if (spawner_of(g, c).flags & assets::kEntNoHit) continue;
            if (!(creature.flags() & kFlagsDrawn)) continue;
            f(c, creature);
        }
    }

    // A tally item: counted for the end-of-level tally (and for the level's percentage when it was
    // placed in the level), with its score popup.
    Pass tally_item(u16 type) {
        GameState& s = g.st;
        const int index = type - pickup::kFirstTallyIndexType;
        // quirk: types 33h..38h would index ItemTallyCounts at -6..-1 (ExtraLifeBlocks and the
        // score) and BonusItemClass inside BonusPointTable; no data produces them (F11 / R10,
        // STATE_MAP "Aliasing").
        if (index < 0) unreachable_quirk("effects: ItemTallyCounts negative index (item types 33h..38h, R10)");
        ++s.game.item_tally_counts[index];
        ++s.game.item_total;
        const u16 popup = kFirstScoreFrame + tables::kBonusItemClass[index];
        if (p.link.index != SourceRef::kNone) ++s.level.level_items_collected;
        return popup_and_next(popup);
    }

    // A hazard: hurts like a creature; the lost heart and the loose pieces scatter as bones.
    Pass hazard() {
        GameState& s = g.st;
        if (s.life.energy < 1) {
            trigger_player_respawn_core(g);
            return Pass::Next;
        }
        sound(sfx::kHurt);
        s.slots.player.blink = kHurtBlink;
        s.slots.player.sub_anim_key = 0;
        s.slots.player.current_anim_id = kHurtAnim;
        --s.life.energy;
        const u8 left = s.life.energy;
        s.life.energy = 1;   // scatter one heart's worth
        scatter_player_energy(g);
        s.life.energy = left;
        return Pass::Next;
    }

    // The open exit ends the level. A level in two parts leaves its first part through a level
    // number one below the second part (the level advances by one afterwards), and its second
    // part returns to the first part's number for the tally (level-progression.md 3).
    Pass open_exit() {
        GameState& s = g.st;
        const u8 level = s.game.current_level;
        if (level == 2) s.game.current_level = 0x0C;          // on to 0Dh, part 2 of stage 3
        else if (level == 0x0D) s.game.current_level = 2;     // back to stage 3 for the tally
        if (level == 6) s.game.current_level = 0x0E;          // on to 0Fh, part 2 of stage 7
        if (level == 0x0F) s.game.current_level = 6;          // back to stage 7 for the tally
        s.per_life.level_end_mode = kLevelEndExit;
        return Pass::End;
    }

    // A checkpoint: the player restarts here. This one becomes used; every used one is active again.
    Pass checkpoint() {
        GameState& s = g.st;
        s.level.checkpoint_x = s.slots.player.x;
        s.level.checkpoint_y = s.slots.player.y;
        for (assets::EffectSource& src : s.live.effect_sources)
            if (src.frame == kUsedCheckpointFrame) src.frame = kCheckpointFrame;
        if (p.link.index != SourceRef::kNone) --s.live.effect_sources[p.link.index].frame;
        return Pass::End;
    }

    // Food: six pieces make a heart, unless the energy is full.
    Pass food() {
        GameState& s = g.st;
        sound(sfx::kPickup);
        retire_pickup();
        ++s.per_life.energy_pieces;
        if (s.per_life.energy_pieces < kPiecesPerHeart) return Pass::Next;
        if (s.life.energy == kFullEnergy) return Pass::Next;
        ++s.life.energy;
        s.per_life.energy_pieces = 0;
        return popup_and_next(kFoodPopupFrame);
    }

    // A big bonus: taken into the tally, but one still falling fast bounces off the player and
    // stays (the record gets its frame back).
    Pass big_bonus(u16 type) {
        GameState& s = g.st;
        sound(sfx::kBonus);
        if (static_cast<i16>(p.vel_y) < kFallingBonusSpeed) return tally_item(type);
        p.vel_y = -p.vel_y;
        const u8 r = next_wind_random(g);
        i16 speed_x = kBonusBounceSpeedX;
        if (r & 1) {
            speed_x = -kBonusBounceSpeedX;
            s.per_life.shake_magnitude = kShakeSmall;
        }
        p.vel_x = speed_x;
        p.frame = s.scratch.effect_frame;
        return Pass::Next;
    }

    // The energy-scatter pickup: hurts and throws all the energy away as bones.
    Pass energy_scatter() {
        GameState& s = g.st;
        sound(sfx::kHurt);
        s.slots.player.blink = kHurtBlink;
        s.slots.player.sub_anim_key = 0;
        s.slots.player.current_anim_id = kHurtAnim;
        scatter_player_energy(g);
        s.per_life.shake_magnitude = kShakeSmall;
        retire_pickup();
        return popup_and_next(kScatterPopupFrame);
    }

    Pass act(u16 frame_number) {
        GameState& s = g.st;
        if (frame_number == kHazardFrame || frame_number == kHazardFrame2) return hazard();
        const u16 type = frame_number - pickup::kTypeBase;
        if (type == pickup::kFireflyScatter) {
            for (Firefly& f : s.life.fireflies) f.flee = kFireflyFlee;
            sound(sfx::kPickup);
            return tally_item(type);
        }
        // The floppy release's program lacks the height test (DEVIATIONS.md "The floppy
        // release's program"); no exit of either release lies that high.
        if (static_cast<i16>(s.slots.player.y) > kExitMinPlayerY && type == pickup::kOpenExit) return open_exit();
        if (type == pickup::kWarp) {
            s.per_life.level_end_mode = kLevelEndWarp;
            return Pass::End;
        }
        if (type == pickup::kCheckpoint) return checkpoint();
        if (type == pickup::kExtraLife) {
            sound(sfx::kBonus);
            increment_player_lives(g);
            spawn_debris_element(g, kExtraLifePopupFrame, kSlotPlayer);
            return retire_and_next();
        }
        if (type == pickup::kWeapon0 || type == pickup::kWeapon1 || type == pickup::kWeapon2 || type == pickup::kWeapon3) {
            sound(sfx::kPickup);
            s.game.player_weapon_type = type == pickup::kWeapon0 ? 0 : type == pickup::kWeapon1 ? 1 : type == pickup::kWeapon2 ? 2 : 3;
            return retire_and_next();
        }
        if (type <= pickup::kLastFood) return food();
        if (type <= pickup::kLastBonusLetterRange) {
            sound(sfx::kPickup);
            if (type < pickup::kFirstBonusLetter) return Pass::Next;
            const unsigned letter = type - pickup::kFirstBonusLetter;
            if (letter >= kAllBonusLetters) return Pass::Next;
            s.game.bonus_letter_mask |= 1u << letter;
            return retire_and_next();
        }
        if (type <= pickup::kLastSpecialItem) {
            sound(sfx::kPickup);
            const unsigned bit = type - pickup::kFirstSpecialItem;
            s.game.special_item_mask |= 1u << bit;
            if (bit == pickup::kKeyBit) {
                for (assets::EffectSource& src : s.live.effect_sources)
                    if (src.frame == kDormantExitFrame) src.frame = kOpenExitFrame;
            }
            return retire_and_next();
        }
        if (type <= pickup::kLastBigBonus) return big_bonus(type);
        if (type <= pickup::kLastVehicle) {
            sound(sfx::kPickup);
            if (s.per_life.player_alt_mode_flag != 0) return Pass::Next;   // kept while in a vehicle
            s.per_life.player_alt_mode_flag = 1;
            s.slots.player.current_anim_id = kAnimRestart;
            return retire_and_next();
        }
        if (type <= pickup::kLastTallyItem) {
            sound(sfx::kPickup);
            return tally_item(type);
        }
        if (type == pickup::kEnergy) {
            // At full energy it stays, and the pass ends.
            if (s.life.energy >= kFullEnergy) return Pass::End;
            ++s.life.energy;
            sound(sfx::kBonus);
            return retire_and_next();
        }
        if (type == pickup::kEnergyScatter || type == pickup::kEnergyScatter2) return energy_scatter();
        if (type == pickup::kSmartBomb) {
            // Every target creature dies; the killer is this record (frame FFFFh: it "faces left").
            sound(sfx::kBomb);
            each_target_creature([&](unsigned c, ChildSlot&) { kill_creature(g, c, slot); });
            s.per_life.shake_magnitude = kShakeBomb;
            retire_pickup();
            return popup_and_next(kSmartBombPopupFrame);
        }
        if (type == pickup::kTransmute) {
            // Every target creature vanishes into four random pickups.
            sound(sfx::kBomb);
            each_target_creature([&](unsigned c, ChildSlot& creature) {
                s.scratch.effect_origin_x = creature.x;
                s.scratch.effect_origin_y = creature.y;
                creature.state = kChildDying;
                free_render_slot(g, child_render_slot(c));
                spawn_four_debris_particles(g);
            });
            retire_pickup();
            return popup_and_next(kTransmutePopupFrame);
        }
        if (type == pickup::kLightsOff) {
            if (s.per_life.lights_off_flag != 1) {
                sound(sfx::kHurt);
                s.per_life.fade_in_active = 0;
                s.per_life.fade_out_active = 1;
                s.per_life.palette_fade_step = 0;
                s.per_life.lights_off_flag = 1;
            }
            return retire_and_next();
        }
        if (type == pickup::kLightsOn) {
            if (s.per_life.lights_off_flag != 0) {
                s.per_life.fade_out_active = 0;
                s.per_life.fade_in_active = 1;
                s.per_life.palette_fade_step = 0;
                s.per_life.lights_off_flag = 0;
            }
            return retire_and_next();
        }
        return Pass::Next;   // scenery: dormant exit, used checkpoint, level-code digits...
    }
};

// One particle or draw-list record (render slot `slot`) against the player. Pass::End ends the
// contact pass.
Pass pickup_contact(Sim& g, PoolSlot& p, unsigned slot) {
    if (p.frame == kSlotFree) return Pass::Next;
    if (static_cast<i16>(p.life) > kParticleTouchableLife) return Pass::Next;
    if (!(p.flags() & kFlagsDrawn)) return Pass::Next;
    if (!test_hitbox_overlap(g, slot, kSlotPlayer)) return Pass::Next;
    const u16 frame_number = p.frame & kFrameNumberMask;
    if (frame_number == kWallPieceFrame || is_rubble_frame(frame_number)) return Pass::Next;
    // The record is taken; EffectFrame keeps its frame word (a bouncing big bonus puts it back).
    g.st.scratch.effect_frame = p.frame;
    p.frame = kSlotFree;
    const Pass r = PickupContact{g, p, slot}.act(frame_number);
    // Identity (scene.hpp (b)): the record is gone unless the handler restored it.
    if (p.frame == kSlotFree) bump_slot_generation(g, slot);
    return r;
}

}  // namespace

// ProcessPlayerContacts: unless the player is blinking after a hurt, the creatures (in pool order:
// the first touch that ends the pass wins); then the particles and the pickups on screen.
void process_player_contacts(Sim& g) {
    GameState& s = g.st;
    if (s.slots.player.blink == 0) {   // PlayerHurtTimer
        // c/effects.c ProcessPlayerContacts: the creature pool's current capacity (12 classic).
        for (unsigned c = 0; c < pool_count(s, PoolKind::Child); ++c) {
            ChildSlot& creature = child_at(s, c);
            if (creature.frame == kSlotFree) continue;
            if (!(creature.flags() & kFlagsDrawn)) continue;
            if (spawner_of(g, c).flags & assets::kEntNoHit) continue;
            if (creature.state == kChildDying) continue;
            if (!test_hitbox_overlap(g, kSlotPlayer, child_render_slot(c))) continue;
            if (creature_contact(g, c)) return;
        }
    }
    // The 32 particles, then the 20 draw-list records. The widescreen simulation (c/effects.c,
    // contact_count = bursts + projections) walks the union of both pools at their current
    // capacities in the same order.
    if (!s.view.variant) {
        for (unsigned n = 0; n < kPoolSlots; ++n)
            if (pickup_contact(g, s.slots.pool[n], kSlotPool0 + n) == Pass::End) return;
        return;
    }
    const unsigned bursts = pool_count(s, PoolKind::Particle);
    const unsigned contacts = bursts + pool_count(s, PoolKind::DrawList);
    for (unsigned n = 0; n < contacts; ++n) {
        const bool burst = n < bursts;
        PoolSlot& p = burst ? particle_at(s, n) : draw_list_at(s, n - bursts);
        const unsigned slot = burst ? particle_slot_number(n) : draw_list_slot_number(n - bursts);
        if (pickup_contact(g, p, slot) == Pass::End) return;
    }
}

}  // namespace pre2
