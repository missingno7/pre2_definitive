// Effects: the particle, pop-up and draw-list pools (recon c/effects.c SpawnDebrisElement,
// SpawnEffectBurst, RandomDebrisFrame, SpawnFourDebrisParticles, SpawnPlayerBurst,
// BuildEffectDrawList; c/player.c UpdateBurstParticles, BurstPhysics, TickDebrisSlots).
// entities.md 10, effects.md 4, items-and-scoring.md 2.
#include "game/effects.hpp"

#include "core/trap.hpp"
#include "game/effects_internal.hpp"
#include "game/present.hpp"
#include "game/tables/items.hpp"

namespace pre2 {

using namespace effects_detail;

// SpawnDebrisElement (cs:8875): codes 4Ah..5Ah add BonusPointTable[code - 4Ah] before the pool
// search; the first free pop-up gets the frame at the source's position, life 2Ch. A source in
// the pool (si >= 50A8h) retires its effect source.
void spawn_debris_element(Sim& g, u16 frame, unsigned source_slot) {
    GameState& s = g.st;
    if (frame >= 0x4A && static_cast<u16>(frame - 0x4A) <= 0x10) {
        const u16 pts = tables::kBonusPointTable[static_cast<u16>(frame - 0x4A)];
        const u32 sum = static_cast<u32>(s.game.score_low) + pts;
        s.game.score_low = static_cast<u16>(sum);
        s.game.score_high = static_cast<u16>(s.game.score_high + static_cast<u16>(sum >> 16));
    }
    unsigned n = 0;
    unsigned count = pool_count(s, PoolKind::Popup);
    while (n < count && popup_at(s, n).frame != kSlotFree) ++n;
    // Widescreen simulation (c/effects.c SpawnDebrisElement, PRE2_POOL_DEBRIS): a full pool
    // doubles once (up to 128) and the search goes on in the new records.
    if (n == count && pool_grow(s, PoolKind::Popup)) {
        count = pool_count(s, PoolKind::Popup);
        while (n < count && popup_at(s, n).frame != kSlotFree) ++n;
    }
    if (n == count) {
        // quirk: pool full: no pop-up and LastDebrisSlot keeps the previous one (entities.md 10).
        // The widescreen simulation reports the failure instead (LastDebrisSlot FFFFh), so
        // DestroyObjectWithDebris does not shorten a stale pop-up.
        if (s.view.variant) s.scratch.last_debris_slot = Scratch::kLastDebrisUnset;
        return;
    }
    if (s.view.variant) pool_note_use(s, PoolKind::Popup, n);

    PopupSlot& p = popup_at(s, n);
    const SlotHeader& src = s.slots.header(source_slot);
    p.frame = frame;
    bump_slot_generation(g, popup_slot_number(n));
    p.x = src.x;
    p.y = src.y;
    p.life = 0x2C;   // blink is not reset: stale from the previous occupant
    s.scratch.last_debris_slot = static_cast<u8>(n);
    if (s.view.variant) {
        // c/effects.c SpawnDebrisElement (variant): only a source projection (draw-list record)
        // retires its effect source; the slot roles are no longer ordered by address.
        if (is_draw_list_slot(source_slot)) {
            const SourceRef link = pool_record(s, source_slot)->link;
            if (link.index != SourceRef::kNone) s.live.effect_sources[link.index].frame = assets::kEffectSourceUnused;
        }
    } else if (source_slot >= kSlotPool0) {
        // The +9 link word exists on the particle / draw-list records; no caller passes a later slot.
        if (source_slot >= kSlotPopup0)
            unreachable_quirk("effects: SpawnDebrisElement source past the pool records (no caller)");
        const SourceRef link = s.slots.pool[source_slot - kSlotPool0].link;
        if (link.index != SourceRef::kNone) s.live.effect_sources[link.index].frame = assets::kEffectSourceUnused;
    }
}

// SpawnEffectBurst (cs:8D1B): `count` particles in the free records of slots 23..54 (count 0
// wraps to FFFFh: every free record). X seed negated per particle; after every even particle
// both seeds drop by 10h, and past the 12th the X seed restarts from 0 before that.
u16 spawn_effect_burst(Sim& g, u16 vel_x, u16 vel_y, u16 count) {
    GameState& s = g.st;
    u16 ax = vel_x;
    u16 dx = vel_y;
    u16 cx = count;
    u16 di = 0;
    // Widescreen simulation (c/effects.c SpawnEffectBurst, PRE2_POOL_BURST): at the end of the
    // current capacity the pool doubles (up to 256) and the walk goes on; at the maximum it stops
    // as the original stops at slot 54.
    unsigned capacity = pool_count(s, PoolKind::Particle);
    for (unsigned n = 0;; ++n) {
        if (n >= capacity) {
            if (!pool_grow(s, PoolKind::Particle)) break;
            capacity = pool_count(s, PoolKind::Particle);
        }
        PoolSlot& p = particle_at(s, n);
        if (p.frame != kSlotFree) continue;
        if (s.view.variant) pool_note_use(s, PoolKind::Particle, n);
        p.frame = s.scratch.effect_frame;
        bump_slot_generation(g, particle_slot_number(n));
        p.blink = 0;
        p.life = 0xC6;
        p.x = s.scratch.effect_origin_x;
        p.y = s.scratch.effect_origin_y;
        p.vel_x = ax;
        p.vel_y = dx;
        p.link = SourceRef{SourceRef::kNone};
        ax = neg16(ax);
        ++di;
        if ((di & 1) == 0) {
            if (di > 0x0C) ax = 0;
            ax = static_cast<u16>(ax - 0x10);
            dx = static_cast<u16>(dx - 0x10);
        }
        cx = static_cast<u16>(cx - 1);
        if (cx == 0) break;
    }
    return dx;
}

namespace effects_detail {

// RandomDebrisFrame (cs:8C13).
u16 random_debris_frame(Sim& g) {
    for (;;) {
        const u16 r = static_cast<u16>(next_wind_random(g) & 0x7F);
        if (r >= 0x5F) continue;
        return static_cast<u16>(r + 0x2080);
    }
}

// SpawnPlayerBurst (cs:867E).
void spawn_player_burst(Sim& g) {
    GameState& s = g.st;
    s.scratch.effect_origin_x = s.slots.player.x;
    s.scratch.effect_origin_y = static_cast<u16>(s.slots.player.y - 0x30);
    u16 cx = static_cast<u16>(6u * s.life.energy);                       // mul byte: AX = 6 * Energy
    const u8 cl = static_cast<u8>(lo8(cx) + s.per_life.energy_pieces);   // add cl: no carry into CH
    cx = with_lo8(cx, cl);
    if (cl == 0) return;
    s.life.energy = 0;
    s.per_life.energy_pieces = 0;
    s.scratch.effect_frame = 0x2046;
    spawn_effect_burst(g, 0x30, 0xFF80, cx);
}

}  // namespace effects_detail

// SpawnFourDebrisParticles (cs:94F3).
void spawn_four_debris_particles(Sim& g) {
    u16 ax = 0x20;
    u16 dx = 0xFF60;
    for (int n = 0; n < 4; ++n) {
        g.st.scratch.effect_frame = random_debris_frame(g);
        dx = spawn_effect_burst(g, ax, dx, 1);
        ax = neg16(ax);
        if (s16(ax) >= 0) {
            ax = static_cast<u16>(ax - 0x10);
            dx = static_cast<u16>(dx - 0x10);
        }
    }
}

namespace {

// BurstPhysics (UpdateBurstParticles loc_6139..61E3): a particle with a positive lifetime.
// The tile probes read the level map (ES = LevelSegment).
void burst_physics(Sim& g, PoolSlot& p) {
    GameState& s = g.st;
    p.x = static_cast<u16>(p.x + sar16(p.vel_x, 4));
    if (s16(p.x) < 0) {
        p.x = 0;
        p.vel_x = neg16(p.vel_x);
    }
    // 1000h = the map's right edge (256 columns of 16 pixels). The particle turns back there like
    // at the left edge, but its position is not set to the edge. The floppy release's program lacks
    // this line: its pieces leave the map (DEVIATIONS.md "The floppy release's program").
    if (p.x >= 0x1000) p.vel_x = neg16(p.vel_x);
    const u16 vy = p.vel_y;
    const u16 vy4 = sar16(vy, 4);
    p.y = static_cast<u16>(p.y + vy4);
    const u16 dxv = static_cast<u16>(vy + 9);
    if (s16(dxv) < 0x100) p.vel_y = dxv;
    const u16 key = p.frame & kFrameNumberMask;
    if (key == 0x136 || key == 0x134 || key == 0x12C || key == 0x132) {
        if (p.life > 0x32) p.life = 0x32;
        return;
    }
    if (key == 0x0E5) return;
    const u16 cell = static_cast<u16>(((sar16(p.y, 4) & 0xFF) << 8) | (sar16(p.x, 4) & 0xFF));
    if (s16(vy4) > 0) {
        if (s.level.tables.ground_type_table[s.level.map[cell]] != 0) {
            p.vel_y = sar16(neg16(p.vel_y), 1);
            const u16 vx = p.vel_x;
            const u16 step = s16(vx) < 0 ? static_cast<u16>(0xFFF8) : static_cast<u16>(8);
            u16 nv = static_cast<u16>(vx - step);
            // quirk: VX becomes 0 whenever its high byte changes (entities.md 10).
            if (hi8(nv) != hi8(vx)) nv = 0;
            p.vel_x = nv;
        }
    } else {
        if (s.level.tables.side_tile_class_table[s.level.map[static_cast<u16>(cell - 0x100)]] != 0) {
            p.vel_x = neg16(p.vel_x);
            p.x = static_cast<u16>(p.x + sar16(p.vel_x, 4));
        }
    }
    if (lo8(s.per_life.sprite_pass_counter) & 1) return;
    if (p.vel_x == 0) return;
    const u16 f = p.frame;
    const u16 masked = f & kFrameNumberMask;
    if (masked < 0x49) p.frame = static_cast<u16>(f + 1);
    else if (masked == 0x49) p.frame = 0x46;
}

}  // namespace

// UpdateBurstParticles (cs:60FE): life - 1; > 0 physics, = 0 blink 0Fh, < 0 freed once the
// blink (counted down by the sprite pass) is 0.
void update_burst_particles(Sim& g) {
    // c/player.c UpdateBurstParticles: the pool's current capacity (32 in the classic game).
    for (unsigned n = 0; n < pool_count(g.st, PoolKind::Particle); ++n) {
        PoolSlot& p = particle_at(g.st, n);
        if (p.frame == kSlotFree) continue;
        const u16 t = static_cast<u16>(p.life - 1);
        p.life = t;
        if (s16(t) > 0) {
            burst_physics(g, p);
        } else if (t == 0) {
            p.blink = 0x0F;
        } else if (p.blink == 0) {
            free_render_slot(g, particle_slot_number(n));
        }
    }
}

// TickDebrisSlots (cs:60DF): pop-ups Y - 1, life - 1, freed when the life is exactly 0.
// c/player.c TickDebrisSlots: the pool's current capacity (16 in the classic game).
void tick_debris_slots(Sim& g) {
    for (unsigned n = 0; n < pool_count(g.st, PoolKind::Popup); ++n) {
        PopupSlot& p = popup_at(g.st, n);
        if (p.frame == kSlotFree) continue;
        p.y = static_cast<u16>(p.y - 1);
        const u16 t = static_cast<u16>(p.life - 1);
        p.life = t;
        if (t == 0) free_render_slot(g, popup_slot_number(n));
    }
}

// BuildEffectDrawList (cs:8922): the 70 effect sources in table order; a source whose tile is in
// columns CameraCol..+16h and rows CameraRow..+2Bh (unsigned lower, signed upper bound) fills the
// next draw-list slot, at most 20. The sway steps on even SpritePassCounter and moves the
// source's Y in place. FFFFh terminators fill the rest unless all 20 were used.
void build_effect_draw_list(Sim& g) {
    GameState& s = g.st;
    if (s.view.variant) {
        // c/effects.c BuildEffectDrawList (variant): columns -2..cols + 2 around the camera (the
        // original drops a source as its anchor tile leaves the left edge while part of the
        // sprite is still on screen; the variant gives the left the right's two-tile slack), rows
        // 0..2Bh, the region's columns only, every source (the 70-record draw list holds all 70
        // sources, so the original's 20-record freeze and missing terminator do not arise).
        unsigned out = 0;
        for (u16 k = 0; k < assets::kEffectSourceCount; ++k) {
            assets::EffectSource& src = s.live.effect_sources[k];
            if (src.frame == assets::kEffectSourceUnused) continue;
            const u16 u = sar16(src.x, 4);
            const u16 v = sar16(src.y, 4);
            const u16 cam_col = s.camera.camera_col;
            const u16 cam_row = s.camera.camera_row;
            const i16 du = s16(static_cast<u16>(u - cam_col));
            if (du < -2 || du > static_cast<int>(s.view.geo.cols) + 2) continue;
            if (v < cam_row || s16(static_cast<u16>(v - cam_row)) > 0x2B) continue;
            if (!view_candidate(g, src.x, src.y)) continue;
            if (out >= pool_count(s, PoolKind::DrawList))
                unreachable_quirk("effects: more visible effect sources than draw-list records");
            PoolSlot& d = draw_list_at(s, out);
            const unsigned slot = draw_list_slot_number(out);
            pool_note_use(s, PoolKind::DrawList, out);
            const bool new_record = d.frame == kSlotFree || d.link.index != k;
            d.x = src.x;
            u16 sway = 0;
            if (!(lo8(s.per_life.sprite_pass_counter) & 1)) {
                u16 a = static_cast<u16>(sx8(src.sway) + 1);
                src.sway = lo8(a);
                sway = a;
                if (s8(lo8(a)) >= 4) {
                    sway = static_cast<u16>(neg16(a) + 1);
                    src.sway = lo8(sway);
                }
            }
            const u16 y = static_cast<u16>(sway + src.y);
            src.y = y;
            d.y = y;
            d.frame = src.frame;
            d.link = SourceRef{k};
            if (new_record) bump_slot_generation(g, slot);
            ++out;
        }
        for (; out < pool_count(s, PoolKind::DrawList); ++out) free_render_slot(g, draw_list_slot_number(out));
        return;
    }
    unsigned out = 0;
    u16 bx = kDrawListSlots;
    for (u16 k = 0; k < assets::kEffectSourceCount; ++k) {
        assets::EffectSource& src = s.live.effect_sources[k];
        if (src.frame == assets::kEffectSourceUnused) continue;
        const u16 cam_col = s.camera.camera_col;
        const u16 u = sar16(src.x, 4);
        if (u < cam_col) continue;
        if (s16(static_cast<u16>(u - cam_col)) > 0x16) continue;
        const u16 v = sar16(src.y, 4);
        const u16 cam_row = s.camera.camera_row;
        if (v < cam_row) continue;
        if (s16(static_cast<u16>(v - cam_row)) > 0x2B) continue;

        PoolSlot& d = s.slots.draw_list(out);
        const unsigned slot = kSlotDrawList0 + out;
        // Identity (scene.hpp (a), (c)): a new record when the slot was empty or the source changed.
        const bool new_record = d.frame == kSlotFree || d.link.index != k;
        d.x = src.x;
        u16 sway = 0;
        if (!(lo8(s.per_life.sprite_pass_counter) & 1)) {
            u16 a = static_cast<u16>(sx8(src.sway) + 1);
            src.sway = lo8(a);
            sway = a;
            if (s8(lo8(a)) >= 4) {
                sway = static_cast<u16>(neg16(a) + 1);
                src.sway = lo8(sway);
            }
        }
        const u16 y = static_cast<u16>(sway + src.y);
        src.y = y;
        d.y = y;
        d.frame = src.frame;
        d.link = SourceRef{k};
        if (new_record) bump_slot_generation(g, slot);
        ++out;
        bx = static_cast<u16>(bx - 1);
        if (bx == 0) return;
    }
    do {
        free_render_slot(g, kSlotDrawList0 + out);
        ++out;
        bx = static_cast<u16>(bx - 1);
    } while (bx != 0);
}

}  // namespace pre2
