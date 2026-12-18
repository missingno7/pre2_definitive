// Effects: bursts, score popups and the pickups on screen (recon c/effects.c SpawnDebrisElement,
// SpawnEffectBurst, RandomDebrisFrame, SpawnFourDebrisParticles, SpawnPlayerBurst,
// BuildEffectDrawList; c/player.c UpdateBurstParticles, BurstPhysics, TickDebrisSlots).
// entities.md 10, effects.md 4, items-and-scoring.md 2.
//
// Three pools of render slots: burst particles (slots 23..54: bones, rubble, pickups thrown out
// of secrets and creatures), the pickups on screen (the effect draw list, slots 55..74, rebuilt
// every frame from the level's pickups inside the camera window) and score popups (slots 75..90).
#include "game/effects.hpp"

#include <optional>

#include "core/trap.hpp"
#include "game/effects_internal.hpp"
#include "game/present.hpp"
#include "game/tables/items.hpp"

namespace pre2 {

using namespace effects_detail;

namespace {

inline constexpr u16 kScorePopupLife = 44;      // frames a score popup rises
inline constexpr u16 kRubbleMaxLife = 50;       // rubble falls for at most this many frames
inline constexpr u8 kParticleFreezeBlink = 15;  // frames a spent particle blinks before it goes
inline constexpr u16 kMapWidthPx = 256 * 16;
inline constexpr i16 kGravity = 9;              // 1/16 pixel per frame, every frame
inline constexpr i16 kMaxFallSpeed = 256;       // gravity stops adding at this speed
inline constexpr i16 kGroundFriction = 8;       // speed lost at each bounce on the ground
inline constexpr int kBonesHeight = 48; // the bones of lost energy start this far above the feet
// Pickups on screen (classic): tile columns 0..22 and rows 0..43 from the camera's top-left tile.
inline constexpr int kPickupWindowCols = 22;
inline constexpr int kPickupWindowRows = 43;
inline constexpr int kWidePickupMarginCols = 2;   // widescreen simulation: two tiles on each side

// The score is a 32-bit count kept in two words; it wraps at 2^32 like the original's add/adc.
void add_score(GameState& s, u16 points) {
    const u32 score = (u32{s.game.score_high} << 16 | s.game.score_low) + points;
    s.game.score_low = static_cast<u16>(score);
    s.game.score_high = static_cast<u16>(score >> 16);
}

// The first free score-popup record. The widescreen simulation (c/effects.c SpawnDebrisElement,
// PRE2_POOL_DEBRIS) doubles a full pool once (up to 128) and goes on searching in the new
// records. Nothing when the pool is full.
std::optional<unsigned> find_free_popup(GameState& s) {
    unsigned n = 0;
    const auto search = [&] {
        while (n < pool_count(s, PoolKind::Popup) && !popup_at(s, n).is_free()) ++n;
    };
    search();
    if (n == pool_count(s, PoolKind::Popup) && pool_grow(s, PoolKind::Popup)) search();
    if (n == pool_count(s, PoolKind::Popup)) return std::nullopt;
    return n;
}

}  // namespace

// SpawnDebrisElement.
std::optional<unsigned> spawn_score_popup(Sim& g, u16 frame, unsigned source_slot) {
    GameState& s = g.st;
    // A score popup adds its value before the pool search: also when no popup can be shown.
    if (frame >= kFirstScoreFrame && frame <= kLastScoreFrame) add_score(s, tables::kBonusPointTable[frame - kFirstScoreFrame]);
    const std::optional<unsigned> found = find_free_popup(s);
    if (!found) {
        // quirk: pool full: no popup, and LastDebrisSlot keeps the previous one (entities.md 10),
        // which kill_creature then shortens. The widescreen simulation reports the failure there
        // too (LastDebrisSlot FFh), so it shortens no stale popup.
        if (s.view.variant) s.scratch.last_popup_slot = Scratch::kLastPopupUnset;
        return std::nullopt;
    }
    const unsigned n = *found;
    if (s.view.variant) pool_note_use(s, PoolKind::Popup, n);

    PopupSlot& popup = popup_at(s, n);
    const SlotHeader& source = s.slots.header(source_slot);
    popup.frame = frame;
    bump_slot_generation(g, popup_slot_number(n));
    popup.x = source.x;
    popup.y = source.y;
    popup.life = kScorePopupLife;   // the blink is not reset: stale from the previous occupant
    s.scratch.last_popup_slot = static_cast<u8>(n);   // LastDebrisSlot (see effects.hpp)

    // A popup over a pickup on screen (a draw-list record) collects that pickup.
    if (s.view.variant) {
        // c/effects.c SpawnDebrisElement (variant): only a draw-list record retires its pickup; the
        // slot roles are no longer ordered by slot number.
        if (is_draw_list_slot(source_slot)) retire_pickup(s, pool_record(s, source_slot)->link);
    } else if (source_slot >= kSlotPool0) {
        // The original tests "at or after the first particle": a particle's link is kNone, so only
        // a draw-list record retires a pickup. No caller passes a later slot.
        if (source_slot >= kSlotPopup0)
            unreachable_quirk("effects: SpawnDebrisElement source past the pool records (no caller)");
        retire_pickup(s, s.slots.pool[source_slot - kSlotPool0].link);
    }
    return n;
}

// SpawnEffectBurst.
unsigned spawn_effect_burst(Sim& g, const Burst& burst, i16 vel_x, i16 vel_y, u16 count) {
    GameState& s = g.st;
    // The original's parameter words, observed by the trace.
    s.scratch.effect_origin_x = burst.x;
    s.scratch.effect_origin_y = burst.y;
    s.scratch.effect_frame = burst.frame;
    // Speeds in 1/16 pixel per frame; the fan is computed in 16 bits like the original's.
    i16 speed_x = vel_x;
    i16 speed_y = vel_y;
    u16 remaining = count;   // 0: the first decrement wraps, so every free record is used
    unsigned spawned = 0;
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
        if (!p.is_free()) continue;
        if (s.view.variant) pool_note_use(s, PoolKind::Particle, n);
        p.frame = burst.frame;
        bump_slot_generation(g, particle_slot_number(n));
        p.blink = 0;
        p.life = kParticleLife;
        p.x = burst.x;
        p.y = burst.y;
        p.vel_x = speed_x;
        p.vel_y = speed_y;
        p.link = SourceRef{SourceRef::kNone};
        // The fan: every particle flies to the other side; after each pair both speeds lose one
        // pixel per frame, and from the 14th particle on the horizontal speed restarts from 0.
        speed_x = -speed_x;
        ++spawned;
        if (spawned % 2 == 0) {
            if (spawned > 12) speed_x = 0;
            speed_x -= 16;
            speed_y -= 16;
        }
        if (--remaining == 0) break;
    }
    return spawned;
}

namespace effects_detail {

// RandomDebrisFrame: draws until the 7-bit value is below 5Fh (a rejection draw: uniform).
u16 random_pickup_frame(Sim& g) {
    for (;;) {
        const u16 r = next_wind_random(g) & 0x7F;
        if (r < kRandomPickupFrames) return kFrameDrawn | (kFirstPickupFrame + r);
    }
}

// SpawnPlayerBurst.
void scatter_player_energy(Sim& g) {
    GameState& s = g.st;
    const Burst bones{s.slots.player.x, wrap16(s.slots.player.y - kBonesHeight), kBonesBurstFrame};
    // The origin is set before the energy is looked at (observed by the trace also when there is
    // none to scatter).
    s.scratch.effect_origin_x = bones.x;
    s.scratch.effect_origin_y = bones.y;
    // Six bones per heart plus one per loose piece. The pieces are added to the low byte only (no
    // carry); with at most three hearts and five pieces that is simply the sum.
    const u16 heart_bones = 6 * s.life.energy;
    const u8 count_low = static_cast<u8>(heart_bones + s.per_life.energy_pieces);
    if (count_low == 0) return;
    s.life.energy = 0;
    s.per_life.energy_pieces = 0;
    spawn_effect_burst(g, bones, 48, -128, (heart_bones & 0xFF00) | count_low);
}

}  // namespace effects_detail

namespace {

// The fan of four: the horizontal speed flips after each particle, and after each pair both
// speeds lose one pixel per frame (SpawnFourDebrisParticles' loop; the minotaur's table).
// `frame_of` gives each particle's frame word, asked just before the particle is placed.
template <class FrameOf>
void spawn_fan_of_four(Sim& g, i16 x, i16 y, FrameOf frame_of) {
    i16 speed_x = 32;
    i16 speed_y = -160;
    for (int n = 0; n < 4; ++n) {
        spawn_effect_burst(g, Burst{x, y, frame_of()}, speed_x, speed_y, 1);
        speed_x = -speed_x;
        if (speed_x >= 0) {
            speed_x -= 16;
            speed_y -= 16;
        }
    }
}

}  // namespace

// SpawnFourDebrisParticles.
void spawn_four_pickups(Sim& g, i16 x, i16 y) {
    spawn_fan_of_four(g, x, y, [&g] { return random_pickup_frame(g); });
}

// EmitLevel9Sparkles' fan.
void spawn_four_particles(Sim& g, i16 x, i16 y, u16 frame) {
    spawn_fan_of_four(g, x, y, [frame] { return frame; });
}

namespace {

// The cell above `cell`; from row 0 it wraps to row 255.
u16 cell_above(u16 cell) { return static_cast<u16>(cell - 256); }

// BurstPhysics (part of UpdateBurstParticles): a live particle moves, falls, bounces on the ground
// and turns at walls. Rubble and wall pieces fall through the scenery.
void move_burst_particle(Sim& g, PoolSlot& p) {
    GameState& s = g.st;
    p.x += pixel_step(p.vel_x);
    if (p.x < 0) {
        p.x = 0;
        p.vel_x = -p.vel_x;
    }
    // The particle turns back at the map's right edge like at the left edge, but its position is
    // not set to the edge. The floppy release's program lacks this line: its pieces leave the map
    // (DEVIATIONS.md "The floppy release's program").
    // The edge test compares the position unsigned (a negative one was set to 0 above).
    if (as_unsigned(p.x) >= kMapWidthPx) p.vel_x = -p.vel_x;
    const i16 speed_y = p.vel_y;
    const i16 step_y = pixel_step(speed_y);
    p.y += step_y;
    const i16 faster = speed_y + kGravity;
    if (faster < kMaxFallSpeed) p.vel_y = faster;

    const u16 frame_number = p.frame_number();
    if (is_rubble_frame(frame_number)) {
        // The original compares the life unsigned (it is positive here).
        if (as_unsigned(p.life) > kRubbleMaxLife) p.life = kRubbleMaxLife;
        return;
    }
    if (frame_number == kWallPieceFrame) return;

    const u16 cell = cell_at(p.x, p.y);
    if (step_y > 0) {
        // Moving down onto ground: bounce at half the speed and lose some horizontal speed.
        if (s.level.tables.ground_type_table[s.level.map[cell]] != 0) {
            const i16 rebound = -p.vel_y;
            p.vel_y = rebound >> 1;
            const i16 speed_x = p.vel_x;
            const i16 slowed = speed_x < 0 ? speed_x + kGroundFriction : speed_x - kGroundFriction;
            // quirk: the speed becomes 0 whenever its high byte changes (entities.md 10), also when
            // its size crosses a multiple of 100h.
            p.vel_x = (slowed >> 8) == (speed_x >> 8) ? slowed : 0;
        }
    } else if (s.level.tables.side_tile_class_table[s.level.map[cell_above(cell)]] != 0) {
        // Not falling, a wall in the cell above: turn back.
        p.vel_x = -p.vel_x;
        p.x += pixel_step(p.vel_x);
    }

    // On even frames a sliding particle animates: frames below 49h step on (the bones 46h..49h
    // spin), 49h goes back to 46h (without the frame word's flag bits).
    if (s.per_life.sprite_pass_counter & 1) return;
    if (p.vel_x == 0) return;
    const u16 frame = p.frame;
    const u16 number = p.frame_number();
    if (number < kBonesLastFrame) p.frame = frame + 1;
    else if (number == kBonesLastFrame) p.frame = kBonesFrame;
}

// The sway of a pickup on screen, stepped on even frames: its phase (a signed byte) goes up by one
// and from +4 turns to -3; the new phase is added to the pickup's Y, so it bobs up and down.
i16 step_sway(assets::EffectSource& pickup) {
    i16 phase = pickup.sway + 1;
    if (static_cast<i8>(phase) >= 4) phase = 1 - phase;   // tested as the byte it is stored as
    pickup.sway = static_cast<i8>(phase);
    return phase;
}

// Copies `pickup` (number k) into draw-list record `record` (render slot `slot`) with its sway.
void show_pickup(Sim& g, assets::EffectSource& pickup, u16 k, PoolSlot& record, unsigned slot) {
    // Identity (scene.hpp (a), (c)): a new record when the slot was empty or the pickup changed.
    const bool new_record = record.is_free() || record.link.index != k;
    record.x = pickup.x;
    const i16 sway = (g.st.per_life.sprite_pass_counter & 1) == 0 ? step_sway(pickup) : 0;
    pickup.y += sway;
    record.y = pickup.y;
    record.frame = pickup.frame;
    record.link = SourceRef{k};
    if (new_record) bump_slot_generation(g, slot);
}

}  // namespace

// UpdateBurstParticles: each live particle loses a frame of life; with life left it moves, at 0
// it stops and blinks for 15 frames (the sprite pass counts the blink down), then it is freed.
void update_burst_particles(Sim& g) {
    // c/player.c UpdateBurstParticles: the pool's current capacity (32 in the classic game).
    for (unsigned n = 0; n < pool_count(g.st, PoolKind::Particle); ++n) {
        PoolSlot& p = particle_at(g.st, n);
        if (p.is_free()) continue;
        --p.life;
        const i16 life = p.life;
        if (life > 0) {
            move_burst_particle(g, p);
        } else if (life == 0) {
            p.blink = kParticleFreezeBlink;
        } else if (p.blink == 0) {
            free_render_slot(g, particle_slot_number(n));
        }
    }
}

// TickDebrisSlots: score popups rise one pixel per frame and are freed when their life is exactly 0
// (quirk: a life written at or below 0 lasts about 65536 frames; entities.md 10).
// c/player.c TickDebrisSlots: the pool's current capacity (16 in the classic game).
void tick_score_popups(Sim& g) {
    for (unsigned n = 0; n < pool_count(g.st, PoolKind::Popup); ++n) {
        PopupSlot& p = popup_at(g.st, n);
        if (p.is_free()) continue;
        --p.y;
        --p.life;
        if (p.life == 0) free_render_slot(g, popup_slot_number(n));
    }
}

// BuildEffectDrawList: the level's 70 pickups in table order; each one whose tile lies in the
// camera window fills the next draw-list record, at most 20.
void build_effect_draw_list(Sim& g) {
    GameState& s = g.st;
    if (s.view.variant) {
        // c/effects.c BuildEffectDrawList (variant): columns -2..cols + 2 around the camera (the
        // original drops a pickup as its anchor tile leaves the left edge while part of the
        // sprite is still on screen; the variant gives the left the right's two-tile slack), rows
        // 0..43, the region's columns only, every pickup (the 70-record draw list holds all 70,
        // so the original's 20-record freeze and missing terminator do not arise).
        unsigned out = 0;
        for (u16 k = 0; k < assets::kEffectSourceCount; ++k) {
            assets::EffectSource& pickup = s.live.effect_sources[k];
            if (pickup.frame == assets::kEffectSourceUnused) continue;
            const u16 col = tile_of(pickup.x);
            const u16 row = tile_of(pickup.y);
            const i16 cols_right = col - s.camera.camera_col;   // 16-bit differences, read as signed
            const i16 rows_down = row - s.camera.camera_row;
            if (cols_right < -kWidePickupMarginCols || cols_right > s.view.geo.cols + kWidePickupMarginCols) continue;
            if (row < s.camera.camera_row || rows_down > kPickupWindowRows) continue;
            if (!view_candidate(g, pickup.x, pickup.y)) continue;
            if (out >= pool_count(s, PoolKind::DrawList))
                unreachable_quirk("effects: more visible pickups than draw-list records");
            pool_note_use(s, PoolKind::DrawList, out);
            show_pickup(g, pickup, k, draw_list_at(s, out), draw_list_slot_number(out));
            ++out;
        }
        for (; out < pool_count(s, PoolKind::DrawList); ++out) free_render_slot(g, draw_list_slot_number(out));
        return;
    }
    // Classic: the window tests compare unsigned below (a tile left of or above the camera is
    // out) and the 16-bit difference signed above. quirk: a pickup left of the map (a negative
    // tile, a word above 0x8000) passes both column tests.
    unsigned out = 0;
    for (u16 k = 0; k < assets::kEffectSourceCount; ++k) {
        assets::EffectSource& pickup = s.live.effect_sources[k];
        if (pickup.frame == assets::kEffectSourceUnused) continue;
        const u16 col = tile_of(pickup.x);
        if (col < s.camera.camera_col) continue;
        const i16 cols_right = col - s.camera.camera_col;
        if (cols_right > kPickupWindowCols) continue;
        const u16 row = tile_of(pickup.y);
        if (row < s.camera.camera_row) continue;
        const i16 rows_down = row - s.camera.camera_row;
        if (rows_down > kPickupWindowRows) continue;
        show_pickup(g, pickup, k, s.slots.draw_list(out), kSlotDrawList0 + out);
        // quirk: with all 20 records used there is no terminator; the list ends at the pool's end.
        if (++out == kDrawListSlots) return;
    }
    for (; out < kDrawListSlots; ++out) free_render_slot(g, kSlotDrawList0 + out);
}

}  // namespace pre2
