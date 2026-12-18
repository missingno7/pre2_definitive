// Creatures: the per-frame update of creatures and spawners (UpdateObjects), animation scripts,
// the creature and rope-dot pools, culling and timers, the level-9 particle spawners and the
// energy drain (recon c/objects.c; entities.md 4..8, 10).
#include "game/objects.hpp"

#include <cstddef>
#include <optional>

#include "core/trap.hpp"
#include "game/boss.hpp"
#include "game/effects.hpp"
#include "game/objects_internal.hpp"
#include "game/player.hpp"
#include "game/present.hpp"
#include "game/tables/entities.hpp"
#include "game/tables/math.hpp"

namespace pre2 {
namespace objects_detail {

namespace {

// Animation scripts (kChildScripts, entities.md 5) are sequences of 16-bit words:
// - a negative word is a jump: a relative offset in bytes (two per word); the walk follows it;
// - any other word is a frame command: bits 0..12 the frame number minus kScriptFrameBase,
//   bits 13..15 event flags that the event-driven creatures (kinds 10 and 11) wait for.
// Each kind's scripts form a section headed by `0x7D01, kind`. An entry starts with its key (the
// spawner's sprite minus kScriptFrameBase, so also its first frame) and its live animation is
// separated from its death animation by 0x7D00.
constexpr u16 kScriptJumpMin = 0x8000;
constexpr u16 kScriptDeathMarker = 0x7D00;
constexpr u16 kScriptSectionMarker = 0x7D01;
constexpr u16 kScriptFrameBase = 0x138;     // the first creature frame
constexpr u16 kRemapFrameBase = 0x35;       // the transformed frames are numbered from here

bool is_script_jump(u16 word) { return word >= kScriptJumpMin; }

// Bits 0..3 of a slope property: the surface depth below the cell top in pixels. Bit 4: it
// descends to the right by (X within the tile) / 3; bit 5: it ascends. With neither bit the whole
// byte is a fixed signed depth (physics-and-collision.md 7, SlopeHeight).
constexpr u8 kSlopeDescends = 0x10;
constexpr u8 kSlopeAscends = 0x20;
constexpr u8 kSlopeDepthMask = 0x0F;

}  // namespace

u16 child_script_word(int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= tables::kChildScripts.size())
        unreachable_quirk("objects: child script walk left ChildScriptTable (entities.md 5)");
    return tables::kChildScripts[static_cast<std::size_t>(index)];
}

// The surface height of ground tile `tile` under creature c, in pixels below the cell top
// (negative: above it). Original: ComputeBobOffset, the creature twin of the player's
// SlopeHeightOffset.
int child_slope_offset(Sim& g, unsigned c, u8 tile) {
    const u8 slope = g.st.live.tile_solid_props[tile];
    if (!(slope & (kSlopeDescends | kSlopeAscends))) return static_cast<i8>(slope);
    const int along = (child_slot(g, c).x & 0x0F) / 3;   // 0..5 across the tile
    const int depth = slope & kSlopeDepthMask;
    return (slope & kSlopeDescends) ? depth + along : depth - along;
}

// The creature's script moves back to the nearest jump word before its position (the previous
// animation phase). Original: ScriptStepBack.
void script_step_back(Sim& g, unsigned c) {
    ChildSlot& creature = child_slot(g, c);
    int index = creature.script.index;
    do {
        --index;
    } while (!is_script_jump(child_script_word(index)));
    creature.script.index = static_cast<u16>(index);
}

// The creature's script moves just past the next jump word (the next animation phase).
// Original: ScriptStepForward.
void script_step_forward(Sim& g, unsigned c) {
    ChildSlot& creature = child_slot(g, c);
    int index = creature.script.index;
    while (!is_script_jump(child_script_word(index))) ++index;
    creature.script.index = static_cast<u16>(index + 1);
}

// The lowest free creature record, or nothing when all are in use (the original answers with the
// address of the record after the last, which every caller discards). The record's other fields,
// blink included, keep their stale values (STATE_MAP "Stale fields on allocation").
// Original: AllocChildRecord.
// Widescreen simulation (c/objects.c AllocChildRecord, PRE2_POOL_CHILD): the same lowest-free
// search over the current capacity; a full pool doubles once (up to 128) and the search goes on
// in the new records; at the maximum the allocation fails like the original's full pool.
std::optional<unsigned> alloc_child_record(Sim& g) {
    GameState& s = g.st;
    const unsigned count = pool_count(s, PoolKind::Child);
    unsigned from = 0;
    unsigned to = count;
    for (int pass = 0; pass < 2; ++pass) {
        for (unsigned c = from; c < to; ++c) {
            if (child_slot(g, c).is_free()) {
                if (s.view.variant) pool_note_use(s, PoolKind::Child, c);
                bump_slot_generation(g, child_render_slot(c));
                return c;
            }
        }
        if (pass != 0 || !pool_grow(s, PoolKind::Child)) break;
        from = count;
        to = pool_count(s, PoolKind::Child);
    }
    return std::nullopt;
}

// The first free rope dot, or nullptr when all 20 are taken. Original: AllocDebrisRecord.
// deviation (DEVIATIONS.md "Rope overflow", unresolved.md R1): the original scan has no bound.
// A 7th rope in one frame walks on in 6-byte steps to the first 0xFFFF word, which lies in the
// level's foreground-graphic table, and leaves its dot there: never plotted, never freed before
// ResetLevelState. Once that table's free positions are used up (39 to 83 of them) the scan
// reaches the cave triggers and the spawner list. Here a dot past the pool is dropped and the
// level data is left alone; nothing in the simulation reads the dropped dots or that table.
// Widescreen simulation (c/objects.c AllocDebrisRecord, PRE2_POOL_POINT): the first free point
// of the current capacity, one doubling (up to 256) when they are all taken, else nullptr (the
// bounded exhaustion; spawn_rope_dots leaves the rest of its line absent).
RopeDot* alloc_rope_dot(Sim& g) {
    GameState& s = g.st;
    if (s.view.variant) {
        const unsigned count = pool_count(s, PoolKind::Point);
        for (unsigned i = 0; i < count; ++i) {
            if (point_at(s, i).x == kRopeDotFree) {
                pool_note_use(s, PoolKind::Point, i);
                return &point_at(s, i);
            }
        }
        if (pool_grow(s, PoolKind::Point)) {
            for (unsigned i = count; i < pool_count(s, PoolKind::Point); ++i) {
                if (point_at(s, i).x == kRopeDotFree) {
                    pool_note_use(s, PoolKind::Point, i);
                    return &point_at(s, i);
                }
            }
        }
        return nullptr;
    }
    for (RopeDot& d : s.life.rope_dots)
        if (d.x == kRopeDotFree) return &d;
    return nullptr;
}

// Whether a world point lies in the tile window around the camera where spawners may place a
// creature: the 20 x 11 tile view and 2 tiles beyond each edge, measured from last frame's camera
// tile (fine scroll ignored). Original: IsInCameraWindow (carry set = outside).
// Widescreen simulation (c/objects.c IsInCameraWindow): the view's own columns and rows with
// the same margin, and the point must lie in the region's columns (pre2_view_candidate).
bool is_in_camera_window(Sim& g, i16 x, i16 y) {
    constexpr int kMargin = 2;
    const ViewState& v = g.st.view;
    const int last_col = (v.variant ? v.geo.cols : 20) + kMargin;
    const int last_row = (v.variant ? v.geo.rows : 11) + kMargin;
    // The tile offsets from the camera wrap at 16 bits, as the original's.
    const i16 col = static_cast<i16>(tile_of(x) - g.st.camera.camera_col);
    if (col < -kMargin || col > last_col) return false;
    const i16 row = static_cast<i16>(tile_of(y) - g.st.camera.camera_row);
    if (row < -kMargin || row > last_row) return false;
    if (v.variant && !view_candidate(g, x, y)) return false;
    return true;
}

// Advances the spawner's frame timer (saturating at 255) and tells whether its period, counted
// in units of 4 frames, has elapsed. A period above 63 therefore never elapses; period 0 elapses
// at once. Original: TickEntityTimer (carry set = not yet).
bool tick_entity_period(assets::Entity& spawner) {
    if (spawner.timer != 0xFF) ++spawner.timer;
    return (spawner.timer >> 2) >= spawner.period;
}

void free_creature_slot(Sim& g, unsigned c) {
    child_slot(g, c).frame = kSlotFree;
    bump_slot_generation(g, child_render_slot(c));
}

// The creature is gone for good: its spawner's timer restarts, and the spawner is retired for the
// rest of the attempt unless it keeps spawning (kEntKeep). Original: ChildDeath.
void retire_creature(Sim& g, unsigned c) {
    assets::Entity& spawner = owner_of(g, c);
    spawner.timer = 0;
    free_creature_slot(g, c);
    clear_flags(spawner.flags, assets::kEntBusy);
    if (!(spawner.flags & assets::kEntKeep)) spawner.sprite = assets::kEntityRetired;
}

// The shared dying state (kChildDying). Without the knockback flag the creature is removed at
// once (its burst appeared when it was hit). With it, it falls with its death animation, gaining
// 15/16 px per frame of downward speed while slower than 15 px per frame, and is removed once it
// is off screen below the player. Original: ChildFallOrDie.
void update_dying_creature(Sim& g, unsigned c) {
    constexpr int kFallAcceleration = 0x0F;
    constexpr int kFallSpeedLimit = 0xF0;
    ChildSlot& creature = child_slot(g, c);
    if (creature.state != kChildDying) return;
    if (!(owner_of(g, c).flags & assets::kEntFall)) {
        retire_creature(g, c);
        return;
    }
    const bool on_screen = creature.drawn();
    if (!on_screen && player_y(g) < creature.y) {
        retire_creature(g, c);
        return;
    }
    if (creature.vel_y < kFallSpeedLimit) creature.vel_y += kFallAcceleration;
}

// Removes a creature that is off screen and far from the player, judged at the point (x, y).
// Nothing happens while it is dying or when it was on screen last frame. Far is more than one
// view width away in X or more than 300 px in Y. A committed creature (state >= kChildCommitted)
// is retired; one still waiting is put back, so that its spawner can place it again.
// Original: CullChildAt.
void cull_far_creature(Sim& g, unsigned c, i16 x, i16 y) {
    constexpr u16 kFarY = 300;
    ChildSlot& creature = child_slot(g, c);
    if (creature.state == kChildDying) return;
    if (creature.drawn()) return;
    // c/objects.c CullChildAt: the widescreen simulation's horizontal distance is its view width.
    const u16 far_x = g.st.view.variant ? g.st.view.geo.width_px : kClassicViewWidth;
    if (pixel_distance(x, g.st.slots.player.x) <= far_x && pixel_distance(y, g.st.slots.player.y) <= kFarY) return;
    if (creature.state >= kChildCommitted) {
        retire_creature(g, c);
        return;
    }
    assets::Entity& spawner = owner_of(g, c);
    free_creature_slot(g, c);
    clear_flags(spawner.flags, assets::kEntBusy);
    spawner.timer = 0;
}

// The usual cull, at the creature's own position. Original: CullChildFarFromPlayer.
void cull_far_creature(Sim& g, unsigned c) {
    const ChildSlot& creature = child_slot(g, c);
    cull_far_creature(g, c, creature.x, creature.y);
}

// This frame's rope: three dots hanging from 24 px above the spawner point at `angle`, a
// quarter, a half and three quarters of `length` away (rope_dots; plotted and freed by
// UpdateEffectParticles). Original: SpawnDebrisLine.
// quirk: the quarter is taken of `length` as a signed byte, so a length of 128 or more gives a
// negative spacing; the shipped ropes stay below 128.
void spawn_rope_dots(Sim& g, const assets::Entity& spawner, u8 angle, u8 length) {
    constexpr int kRopeDots = 3;
    constexpr u16 kRopeTop = 24;
    const int spacing = static_cast<i8>(length) >> 2;
    for (int dot = 1; dot <= kRopeDots; ++dot) {
        RopeDot* d = alloc_rope_dot(g);
        if (d == nullptr) {
            // c/objects.c SpawnDebrisLine: the widescreen simulation's exhausted point pool
            // leaves the rest of the line absent.
            if (g.st.view.variant) return;
            continue;
        }
        d->x = spawner.x;
        d->y = wrap16(spawner.y - kRopeTop);
        d->angle = angle;
        d->distance = static_cast<i8>(spacing * dot);
    }
}

// The pendulum creature (kind 4) placed at its swing angle on a rope of its radius from the
// spawner point, with the rope drawn. Angles are 256 per turn, 0 straight down. Original:
// SetChildOrbitPosition.
// quirk: the radius is multiplied as a signed byte (a radius of 128 or more swings on the other
// side); the shipped radii are 0x14..0x68.
void swing_pendulum_to_angle(Sim& g, unsigned c) {
    ChildSlot& creature = child_slot(g, c);
    const assets::Entity& spawner = owner_of(g, c);
    const auto& p = std::get<assets::KindOrbit>(spawner.params);
    const int radius = static_cast<i8>(p.radius);
    // The tables hold 64 * sin and 64 * cos; a quarter of that times the radius, / 16, is the
    // offset in pixels (the product fits in 16 bits for every byte radius).
    const int sine = tables::kSineTable[p.angle] >> 2;
    const int cosine = tables::kCosineTable[p.angle] >> 2;
    creature.x = wrap16(spawner.x + ((sine * radius) >> 4));
    creature.y = wrap16(spawner.y + ((cosine * radius) >> 4));
    spawn_rope_dots(g, spawner, p.angle, p.radius);
}

// The creature turns to face the player without moving (left when it is right of the player).
// Original: SetChildDirToPlayer.
void face_player(Sim& g, unsigned c) {
    ChildSlot& creature = child_slot(g, c);
    const bool player_left = creature.x > player_x(g);
    creature.vel_x = player_left ? kFaceLeft : kFaceRight;
}

}  // namespace objects_detail

using namespace objects_detail;

// The creature's script jumps to its death animation. Original: SkipScriptToMarker.
void skip_script_to_marker(Sim& g, unsigned child) {
    ChildSlot& creature = child_slot(g, child);
    int index = creature.script.index;
    do {
        ++index;
    } while (child_script_word(index) != kScriptDeathMarker);
    creature.script.index = static_cast<u16>(index + 1);
}

// The player loses one energy piece; past the last piece of a heart a heart goes (the pieces
// refill), and with no heart left the player dies. Then one bone flies up from the player, to the
// left on odd piece counts. Original: DrainPlayerEnergy.
void drain_player_energy(Sim& g) {
    constexpr u8 kFullHeartPieces = 5;
    constexpr u16 kBurstAbovePlayer = 48;
    constexpr i16 kBurstSpeedX = 0x30;
    constexpr i16 kBurstSpeedY = -0x80;
    GameState& s = g.st;
    // Both counters are bytes read as signed: going below zero is the wrap to 255.
    --s.per_life.energy_pieces;
    if (static_cast<i8>(s.per_life.energy_pieces) < 0) {
        s.per_life.energy_pieces = kFullHeartPieces;
        --s.life.energy;
        if (static_cast<i8>(s.life.energy) < 0) trigger_player_respawn_core(g);
    }
    const Burst bone{s.slots.player.x, wrap16(s.slots.player.y - kBurstAbovePlayer), kBonesBurstFrame};
    spawn_effect_burst(g, bone, directed(kBurstSpeedX, (s.per_life.energy_pieces & 1) != 0), kBurstSpeedY, 1);
}

namespace {

// The first free burst-particle record, or nothing when the pool is full.
// Widescreen simulation (c/objects.c SpawnDriftParticle / SpawnFallingParticle): a full pool
// doubles once and hands out its first new record.
std::optional<unsigned> alloc_particle(Sim& g) {
    GameState& s = g.st;
    const unsigned count = pool_count(s, PoolKind::Particle);
    unsigned n = 0;
    for (; n < count; ++n)
        if (particle_at(s, n).is_free()) break;
    if (n == count && pool_grow(s, PoolKind::Particle)) n = count;
    if (n >= pool_count(s, PoolKind::Particle)) return std::nullopt;
    if (s.view.variant) pool_note_use(s, PoolKind::Particle, n);
    return n;
}

}  // namespace

// Level 9: the minotaur's rock (a particle of frame 0x1CA) appears at (200, 88) and drifts left at
// a random 0..15 half pixels per frame, for 132 frames. Pool full: nothing. Original:
// SpawnDriftParticle.
void spawn_drifting_rock(Sim& g) {
    const std::optional<unsigned> n = alloc_particle(g);
    if (!n) return;
    PoolSlot& p = particle_at(g.st, *n);
    p.frame = 0x1CA;
    bump_slot_generation(g, particle_slot_number(*n));
    p.x = 200;
    p.y = 88;
    p.blink = 0;
    p.life = 132;
    p.link = SourceRef{SourceRef::kNone};
    const int drift = next_wind_random(g) & 0x0F;
    p.vel_x = wrap16(-drift * 8);
    p.vel_y = 0;
}

// Level 9: a chandelier (a particle of frame 0x1CB) appears at the top at a random X from -16 to
// 111, at rest, for 66 frames. Pool full: nothing. Original: SpawnFallingParticle.
void spawn_falling_chandelier(Sim& g) {
    const std::optional<unsigned> n = alloc_particle(g);
    if (!n) return;
    PoolSlot& p = particle_at(g.st, *n);
    p.frame = 0x1CB;
    bump_slot_generation(g, particle_slot_number(*n));
    p.x = wrap16((next_wind_random(g) & 0x7F) - 16);
    p.y = 0;
    p.blink = 0;
    p.life = 66;
    p.link = SourceRef{SourceRef::kNone};
    p.vel_x = 0;
    p.vel_y = 0;
}

namespace {

// The frame a transformed creature shows instead of `frame` (the utensil reward; entities.md 5
// step 6), or none when the frame has no transformed form. The ranges ascend; the terminator's
// low word 0xFFFF lies above every frame, so running off the 16 ranges means "not remapped".
std::optional<u16> transformed_frame(u16 frame) {
    for (const tables::FrameRemapRange& r : tables::kChildFrameRemapTable) {
        if (frame < r.low) break;
        if (frame <= r.high) return static_cast<u16>(r.replacement + kRemapFrameBase);
    }
    return std::nullopt;
}

// One step of a creature's script: the frame number to show and this frame's events (the
// original's ScriptFrameFlags: nonzero on a frame command with event bits).
struct ScriptStep {
    u16 frame;
    u8 events;
};

// Plays one step of the creature's script. Jumps are followed to the next frame command, whose
// event flags become this frame's events. The script moves on to the next word, except while a
// transformed creature shows a remapped frame: then it holds (the jumps just followed are not
// kept either).
ScriptStep step_creature_script(Sim& g, ChildSlot& creature) {
    constexpr u16 kTransformShakeAt = 7;   // the transformation is about to end
    constexpr u8 kTransformShake = 9;
    int index = creature.script.index;
    u16 command = child_script_word(index);
    while (is_script_jump(command)) {
        index += static_cast<i16>(command) / 2;
        command = child_script_word(index);
    }
    const u16 transform = g.st.per_life.enemy_transform_timer;
    // quirk: the transform timer's low byte joins the event flags, so while creatures are
    // transformed nearly every frame carries an event for kinds 10 and 11 (entities.md 5 step 4).
    const u8 events = static_cast<u8>(((command >> 8) & 0xE0) | (transform & 0xFF));
    g.st.scratch.script_frame_flags = events;   // observed by the trace (ScriptFrameFlags)
    const u16 frame = frame_number(static_cast<u16>(command + kScriptFrameBase));
    if (transform != 0) {
        if (transform == kTransformShakeAt) g.st.per_life.shake_magnitude = kTransformShake;
        if (const std::optional<u16> remapped = transformed_frame(frame)) return {frame_number(*remapped), events};
    }
    creature.script.index = static_cast<u16>(index + 1);
    return {frame, events};
}

// One frame of a live creature: motion, terrain, the animation script and the shown frame, then
// the behaviour of its spawner's kind (the creature walk of UpdateObjects).
void update_creature(Sim& g, unsigned c) {
    ChildSlot& creature = child_slot(g, c);
    creature.y += pixel_step(creature.vel_y);
    if (creature.vel_x != kFaceLeft) creature.x += pixel_step(creature.vel_x);

    if (owner_of(g, c).flags & assets::kEntTerrain) update_object_terrain(g, c);

    const ScriptStep step = step_creature_script(g, creature);
    // The speed's sign bit is the mirror bit: the sprite faces the way it moves.
    creature.frame = with_pose(creature.frame, step.frame, creature.vel_x < 0);

    // The original indexes its handler table with the kind byte doubled in 8 bits, so kinds
    // 0x80..0xFF behave as kind & 0x7F.
    const unsigned kind = owner_of(g, c).kind & assets::kEntityKindMask;
    if (kind >= tables::kChildHandlerTable.size())
        unreachable_quirk("objects: child of an entity kind above 12 (ChildHandlerTable overrun, entities.md 5)");
    run_child_handler(g, tables::kChildHandlerTable[kind], c, step.events);
}

// The script of creature c, which spawner `e` just placed: the `0x7D01, kind` section is searched
// from kChildScriptSearchStart, then the first word equal to the spawner's sprite minus
// kScriptFrameBase (the entry's key and first frame).
// quirk: both searches are unbounded and the first match wins, even inside another entry
// (entities.md 5). Leaving the scripts is the original's scan through foreign data (the recon's
// runaway status): trapped by child_script_word.
void set_spawned_child_script(Sim& g, unsigned c, const assets::Entity& e) {
    const u16 key = static_cast<u16>(e.sprite - kScriptFrameBase);
    const u16 kind = e.kind & assets::kEntityKindMask;
    int index = tables::kChildScriptSearchStart.index;
    while (!(child_script_word(index) == kScriptSectionMarker && child_script_word(index + 1) == kind)) ++index;
    index += 2;
    while (child_script_word(index) != key) ++index;
    child_slot(g, c).script.index = static_cast<u16>(index);
}

}  // namespace

// The bosses, then every live creature in record order, then every spawner in list order. A
// creature placed this frame first moves next frame. Original: UpdateObjects.
void update_objects(Sim& g) {
    GameState& s = g.st;
    if (s.live.boss.boss_state != assets::kBossInactive) update_boss_fight(g);
    // The tree fight runs once the player has entered its arena (the cave trigger clears every
    // level flag but the dead zone) until the tree is beaten (phase 3).
    if (s.game.current_level == 5 && (s.live.header.level_flags & 0xFE) == 0 && s.level5.level5_phase != 3)
        update_level5_sequence(g);
    if (s.game.current_level == 9) run_level9_script(g);

    // c/objects.c UpdateObjects: the creature pool's current capacity (12 in the classic game);
    // a record grown during the walk is visited in the same pass, as the recon's loop does.
    for (unsigned c = 0; c < pool_count(s, PoolKind::Child); ++c) {
        if (child_slot(g, c).is_free()) continue;
        update_creature(g, c);
    }

    assets::EntityList& list = s.live.entities;
    for (u16 i = 0; i < list.count; ++i) {
        assets::Entity& spawner = list.records[i];
        const u8 stride = spawner.stride;
        if (stride >= assets::kEntityEndStride) break;   // the loader ends the list here already
        const bool active = spawner.sprite != assets::kEntityRetired && !(spawner.flags & assets::kEntBusy) &&
                            (s.game.expert_mode == 1 || !(spawner.kind & assets::kEntityExpertOnly));
        if (active) {
            const unsigned kind = spawner.kind & assets::kEntityKindMask;
            if (kind >= tables::kEntityHandlerTable.size())
                unreachable_quirk("objects: entity kind above 12 (EntityHandlerTable overrun, entities.md 5)");
            if (const std::optional<unsigned> placed = run_entity_handler(g, tables::kEntityHandlerTable[kind], EntityRef{i}))
                set_spawned_child_script(g, *placed, spawner);
        }
        // quirk: a stride of 0 makes the original process this record forever (entities.md 3).
        if (stride == 0) unreachable_quirk("objects: entity stride 0 (endless entity walk, entities.md 3)");
    }
}

}  // namespace pre2
