// Effects: the per-frame contact pass (recon c/effects.c ProcessPlayerContacts with its handler
// blocks). entities.md 9 (player body against the children), items-and-scoring.md 2-5 (the pool
// walk: pickups, hazards, exits, checkpoints, scoring), level-progression.md (exits and warps).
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

// ---- the player body against the children (cs:8295..83D6) ----------------------------------

// loc_837A: the stomp bounce. Returns from the contact pass.
void stomp_bounce(Sim& g, u16 vel_y) {
    GameState& s = g.st;
    s.slots.player.vel_y = vel_y;
    s.per_life.fall_counter = 0;
    s.slots.player.y = static_cast<u16>(s.slots.player.y - s.scratch.landing_depth);
}

// loc_838A: the player is hurt by child `c`.
void hurt_by_child(Sim& g, unsigned c) {
    GameState& s = g.st;
    start_sound_effect(g, 9, record_source(child_at(s, c), child_render_slot(c)));
    assets::Entity& owner = owner_of(g, c);
    owner.flags = static_cast<u8>(owner.flags & 0xFE);
    s.slots.player.blink = 0x2C;   // PlayerHurtTimer
    s.per_life.attack_anim_lock = 0;
    s.slots.player.vel_y = 0xFF80;
    s.slots.player.vel_x = neg16(static_cast<u16>(s.slots.player.vel_x << 2));
    s.per_life.player_air_flags = 0;
    const u8 alt = s.per_life.player_alt_mode_flag;
    s.per_life.player_alt_mode_flag = 0;
    if (alt != 0) return;
    const u8 en = static_cast<u8>(s.life.energy - 1);
    s.life.energy = en;
    if (!(en & 0x80)) return;
    trigger_player_respawn_core(g);
}

// The contact with child `c` once it qualified. Returns true when the pass ends (a stomp, a
// bounce or a hurt), false to go on with the next child (transformed player).
bool child_contact(Sim& g, unsigned c) {
    GameState& s = g.st;
    ChildSlot& ch = child_at(s, c);
    if (s.per_life.enemy_transform_timer != 0) {
        destroy_object_with_debris(g, c, kSlotPlayer);
        return false;
    }
    if (s.scratch.landing_flag == 0 || s8(s.slots.player.vel_y_high()) < 0) {
        hurt_by_child(g, c);
        return true;
    }
    if (s.per_life.player_air_flags == 0) {
        // loc_8348: the pogo bounce
        start_sound_effect(g, 3, record_source(ch, child_render_slot(c)));
        const u8 al = static_cast<u8>(ch.hit_counter >> 2);
        if (al != 0x0B) {
            ch.hit_counter = static_cast<u8>(ch.hit_counter + 4);
            const u16 n = static_cast<u16>(al + 1);
            if (!(n & 1)) spawn_debris_element(g, tables::kStompPopupFrames[n >> 1], kSlotPlayer);
        }
        stomp_bounce(g, s.input.input_up != 0 ? 0xFF20 : 0xFFC0);
        return true;
    }
    if (s16(s.slots.player.vel_y) <= 0x20) {
        stomp_bounce(g, 0xFFA0);   // loc_8343
        return true;
    }
    // the stomp: debris by the low bits of the hit counter
    const u8 dl = ch.hit_counter & 3;
    spawn_debris_element(g, static_cast<u16>(dl * 2 + 0x52), kSlotPlayer);
    ch.set_flags(static_cast<u8>(ch.flags() | kFlagsFlash));
    if (dl != 2) {
        ch.hit_counter = static_cast<u8>(ch.hit_counter + 1);   // loc_8340
        stomp_bounce(g, 0xFFA0);
        return true;
    }
    ch.state = kChildDying;
    skip_script_to_marker(g, c);
    assets::Entity& owner = owner_of(g, c);
    owner.flags = static_cast<u8>(owner.flags & 0xF7);
    ch.vel_y = 0xFF38;
    u16 ax = abs16(s.slots.player.vel_y);
    if (!(s16(ch.x) > s16(s.slots.player.x))) ax = neg16(ax);
    ch.vel_x = static_cast<u16>(ax + static_cast<u16>(ax << 1));
    return true;
}

// ---- the pool records (cs:83D7..885F) ------------------------------------------------------

enum class Pass { Next, End };

struct PoolContact {
    Sim& g;
    PoolSlot& p;
    unsigned slot;

    void sound(u16 id) { start_sound_effect(g, id, record_source(p, slot)); }

    // The source behind a draw-list record is gone for the level (+9 link, FFFFh = none).
    void retire_source() {
        if (p.link.index != SourceRef::kNone)
            g.st.live.effect_sources[p.link.index].frame = assets::kEffectSourceUnused;
    }

    // loc_853F
    Pass retire_and_next() {
        retire_source();
        return Pass::Next;
    }

    // loc_860B
    Pass popup_and_next(u16 frame) {
        spawn_debris_element(g, frame, slot);
        return Pass::Next;
    }

    // Every live child that is drawn and contactable (A9h / AAh).
    template <class F>
    void each_target_child(F&& f) {
        // c/effects.c (A9h / AAh): the child pool's current capacity.
        for (unsigned c = 0; c < pool_count(g.st, PoolKind::Child); ++c) {
            ChildSlot& ch = child_at(g.st, c);
            if (ch.frame == kSlotFree) continue;
            if (owner_of(g, c).flags & assets::kEntNoHit) continue;
            if (!(ch.flags() & kFlagsDrawn)) continue;
            f(c, ch);
        }
    }

    // loc_85B6: a tally item (type = code + 35h): tally index type - 39h, score pop-up
    // 4Ah + BonusItemClass[index].
    Pass tally_item(u16 ax) {
        GameState& s = g.st;
        const u16 bx = static_cast<u16>(ax - 0x39);
        // quirk: types 33h..38h would index ItemTallyCounts at -6..-1 (ExtraLifeBlocks and the
        // score) and BonusItemClass inside BonusPointTable; no data produces them (F11 / R10,
        // STATE_MAP "Aliasing").
        if (s16(bx) < 0) unreachable_quirk("effects: ItemTallyCounts negative index (item types 33h..38h, R10)");
        s.game.item_tally_counts[bx] = static_cast<u8>(s.game.item_tally_counts[bx] + 1);
        s.game.item_total = static_cast<u16>(s.game.item_total + 1);
        const u16 popup = static_cast<u16>(tables::kBonusItemClass[bx] + 0x4A);
        if (p.link.index != SourceRef::kNone)
            s.level.level_items_collected = static_cast<u16>(s.level.level_items_collected + 1);
        return popup_and_next(popup);
    }

    // The record was consumed (frame FFFFh, EffectFrame = its frame word); `code` = frame & 1FFFh.
    Pass act(u16 code) {
        GameState& s = g.st;
        if (code == 0x1CA || code == 0x1CB) {
            // loc_8618: hazard
            if (s.life.energy < 1) {
                trigger_player_respawn_core(g);
                return Pass::Next;
            }
            sound(1);
            s.slots.player.blink = 0x2C;
            s.slots.player.sub_anim_key = 0;
            s.slots.player.current_anim_id = 8;
            s.life.energy = static_cast<u8>(s.life.energy - 1);
            const u8 saved = s.life.energy;
            s.life.energy = 1;
            spawn_player_burst(g);
            s.life.energy = saved;
            return Pass::Next;
        }
        const u16 ax = static_cast<u16>(code - 0x35);
        if (ax == 0x91) {
            // loc_885F: the fireflies flee, then the tally item
            for (Firefly& f : s.life.fireflies) f.flee = 7;
            sound(8);
            return tally_item(ax);
        }
        // Not in the top two tile rows of the map or above it. The floppy release's program lacks
        // this test (DEVIATIONS.md "The floppy release's program"); no exit of either release lies
        // that high.
        if (s16(s.slots.player.y) > 0x20 && ax == 0xE2) {
            // loc_882A: the open exit (level-progression.md)
            const u8 al = s.game.current_level;
            if (al == 2) s.game.current_level = 0x0C;
            else if (al == 0x0D) s.game.current_level = 2;
            if (al == 6) s.game.current_level = 0x0E;
            if (al == 0x0F) s.game.current_level = 6;
            s.per_life.level_end_mode = 1;
            return Pass::End;
        }
        if (ax == 0x102) {   // loc_8859: warp
            s.per_life.level_end_mode = 0xFF;
            return Pass::End;
        }
        if (ax == 0xE4) {
            // loc_87FD: checkpoint; every 118h source becomes 119h, this source steps back one
            s.level.checkpoint_x = s.slots.player.x;
            s.level.checkpoint_y = s.slots.player.y;
            for (assets::EffectSource& src : s.live.effect_sources)
                if (src.frame == 0x118) src.frame = 0x119;
            if (p.link.index != SourceRef::kNone) {
                assets::EffectSource& src = s.live.effect_sources[p.link.index];
                src.frame = static_cast<u16>(src.frame - 1);
            }
            return Pass::End;
        }
        if (ax == 0xAE) {   // loc_87E6: extra life
            sound(4);
            increment_player_lives(g);
            spawn_debris_element(g, 0xE3, kSlotPlayer);
            return retire_and_next();
        }
        if (ax == 0x0D || ax == 0xB6 || ax == 0x2C || ax == 0xE0) {   // loc_87AE..loc_87D8: weapons
            sound(8);
            s.game.player_weapon_type = static_cast<u8>(ax == 0x0D ? 0 : ax == 0xB6 ? 1 : ax == 0x2C ? 2 : 3);
            return retire_and_next();
        }
        if (ax <= 0x14) {
            // loc_85DA: small food
            sound(8);
            retire_source();
            s.per_life.energy_pieces = static_cast<u8>(s.per_life.energy_pieces + 1);
            if (s.per_life.energy_pieces < 6) return Pass::Next;
            if (s.life.energy == 3) return Pass::Next;
            s.life.energy = static_cast<u8>(s.life.energy + 1);
            s.per_life.energy_pieces = 0;
            return popup_and_next(0xE2);
        }
        if (ax <= 0x2C) {
            // loc_8524: BONUS letters
            sound(8);
            if (ax < 0x27) return Pass::Next;
            const u16 bit = static_cast<u16>(ax - 0x27);
            if (lo8(bit) > 4) return Pass::Next;
            s.game.bonus_letter_mask = static_cast<u8>(s.game.bonus_letter_mask | (1u << lo8(bit)));
            return retire_and_next();
        }
        if (ax <= 0x32) {
            // loc_854F: key items; 2Eh opens the exits (116h sources become 117h)
            sound(8);
            const u16 bit = static_cast<u16>(ax - 0x2D);
            s.game.special_item_mask = static_cast<u8>(s.game.special_item_mask | (1u << lo8(bit)));
            if (lo8(bit) == 1) {
                for (assets::EffectSource& src : s.live.effect_sources)
                    if (src.frame == 0x116) src.frame = 0x117;
            }
            return retire_and_next();
        }
        if (ax <= 0x40) {
            // loc_8582: big bonus; a falling record (+0Eh >= 80h) bounces instead
            sound(4);
            if (s16(p.vel_y) < 0x80) return tally_item(ax);
            p.vel_y = neg16(p.vel_y);
            const u8 r = next_wind_random(g);
            u16 dir = 0x20;
            if (r & 1) {
                dir = neg16(0x20);
                s.per_life.shake_magnitude = 7;
            }
            p.vel_x = dir;
            p.frame = s.scratch.effect_frame;   // the record is restored
            return Pass::Next;
        }
        if (ax <= 0x4A) {
            // loc_850A: flying mode
            sound(8);
            if (s.per_life.player_alt_mode_flag != 0) return Pass::Next;
            s.per_life.player_alt_mode_flag = 1;
            s.slots.player.current_anim_id = 0xFF;
            return retire_and_next();
        }
        if (ax <= 0xA6) {   // loc_85B0: tally item
            sound(8);
            return tally_item(ax);
        }
        if (ax == 0xAD) {
            // loc_84F6: energy; at full energy the pass ends
            if (s.life.energy >= 3) return Pass::End;
            s.life.energy = static_cast<u8>(s.life.energy + 1);
            sound(4);
            return retire_and_next();
        }
        if (ax == 0xA7 || ax == 0xA8) {
            // loc_864F: energy scatter
            sound(1);
            s.slots.player.blink = 0x2C;
            s.slots.player.sub_anim_key = 0;
            s.slots.player.current_anim_id = 8;
            spawn_player_burst(g);
            s.per_life.shake_magnitude = 7;
            retire_source();
            return popup_and_next(0xE4);
        }
        if (ax == 0xA9) {
            // loc_86B7: smart bomb (the hitter is this record, frame FFFFh: bit 80h set)
            sound(0);
            each_target_child([&](unsigned c, ChildSlot&) { destroy_object_with_debris(g, c, slot); });
            s.per_life.shake_magnitude = 9;
            retire_source();
            return popup_and_next(0xE6);
        }
        if (ax == 0xAA) {
            // loc_870A: transmute: every target child becomes four item particles
            sound(0);
            each_target_child([&](unsigned c, ChildSlot& ch) {
                s.scratch.effect_origin_x = ch.x;
                s.scratch.effect_origin_y = ch.y;
                ch.state = kChildDying;
                free_render_slot(g, child_render_slot(c));
                spawn_four_debris_particles(g);
            });
            retire_source();
            return popup_and_next(0xE7);
        }
        if (ax == 0xB5) {
            // loc_876C: lights off
            if (s.per_life.lights_off_flag != 1) {
                sound(1);
                s.per_life.fade_in_active = 0;
                s.per_life.fade_out_active = 1;
                s.per_life.palette_fade_step = 0;
                s.per_life.lights_off_flag = 1;
            }
            return retire_and_next();
        }
        if (ax == 0xB4) {
            // loc_8790: lights on
            if (s.per_life.lights_off_flag != 0) {
                s.per_life.fade_out_active = 0;
                s.per_life.fade_in_active = 1;
                s.per_life.palette_fade_step = 0;
                s.per_life.lights_off_flag = 0;
            }
            return retire_and_next();
        }
        return Pass::Next;
    }
};

// One pool record (render slot `slot`) against the player. Returns Pass::End when the routine
// returns.
Pass pool_contact(Sim& g, PoolSlot& p, unsigned slot) {
    if (p.frame == kSlotFree) return Pass::Next;
    if (s16(p.life) > 0xBC) return Pass::Next;
    if (!(p.flags() & kFlagsDrawn)) return Pass::Next;
    if (!test_hitbox_overlap(g, slot, kSlotPlayer)) return Pass::Next;
    const u16 code = p.frame & kFrameNumberMask;
    if (code == 0xE5) return Pass::Next;
    if (code == 0x12C || code == 0x132 || code == 0x134 || code == 0x136) return Pass::Next;
    // xchg with FFFFh: the record is consumed
    g.st.scratch.effect_frame = p.frame;
    p.frame = kSlotFree;
    const Pass r = PoolContact{g, p, slot}.act(code);
    // Identity (scene.hpp (b)): the record is gone unless the handler restored it (big-bonus bounce).
    if (p.frame == kSlotFree) bump_slot_generation(g, slot);
    return r;
}

}  // namespace

// ProcessPlayerContacts (cs:8295).
void process_player_contacts(Sim& g) {
    GameState& s = g.st;
    if (s.slots.player.blink == 0) {   // PlayerHurtTimer
        // c/effects.c ProcessPlayerContacts: the child pool's current capacity (12 classic).
        for (unsigned c = 0; c < pool_count(s, PoolKind::Child); ++c) {
            ChildSlot& ch = child_at(s, c);
            if (ch.frame == kSlotFree) continue;
            if (!(ch.flags() & kFlagsDrawn)) continue;
            if (owner_of(g, c).flags & assets::kEntNoHit) continue;
            if (ch.state == kChildDying) continue;
            if (!test_hitbox_overlap(g, kSlotPlayer, child_render_slot(c))) continue;
            if (child_contact(g, c)) return;
        }
    }
    // loc_83D7: the 32 particles, then the 20 draw-list records. The widescreen simulation
    // (c/effects.c, contact_count = bursts + projections) walks the union of both pools at their
    // current capacities in the same order.
    if (!s.view.variant) {
        for (unsigned n = 0; n < kPoolSlots; ++n)
            if (pool_contact(g, s.slots.pool[n], kSlotPool0 + n) == Pass::End) return;
        return;
    }
    const unsigned bursts = pool_count(s, PoolKind::Particle);
    const unsigned contacts = bursts + pool_count(s, PoolKind::DrawList);
    for (unsigned n = 0; n < contacts; ++n) {
        const bool burst = n < bursts;
        PoolSlot& p = burst ? particle_at(s, n) : draw_list_at(s, n - bursts);
        const unsigned slot = burst ? particle_slot_number(n) : draw_list_slot_number(n - bursts);
        if (pool_contact(g, p, slot) == Pass::End) return;
    }
}

}  // namespace pre2
