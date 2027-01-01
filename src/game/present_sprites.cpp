// Present: the sprite pass (recon c/sprites.c DrawSpriteObjects / draw_object) and
// the render-slot generations of the Scene identity rules (game/scene.hpp).
//
// The pass keeps every state effect of the original: the drawn bit (cleared, then set for a slot
// that passes the window tests), the flash request consumed at the same point, the blink
// countdown and SpritePassCounter. The pixel work (clipping, mirrored or straight blits) is the
// renderer's: a slot that passes the window tests is recorded as a SceneSprite.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>

#include "game/boss_internal.hpp"
#include "game/effects_internal.hpp"
#include "game/levels.hpp"
#include "game/objects.hpp"
#include "game/original_layout.hpp"
#include "game/pools.hpp"
#include "game/present.hpp"
#include "game/present_internal.hpp"
#include "game/sprite_animation.hpp"
#include "game/tables/boss.hpp"
#include "game/tables/entities.hpp"
#include "game/tables/sprites.hpp"

namespace pre2 {

using namespace present_detail;

namespace {

constexpr u16 kFrameGauge = 309;          // the boss gauge: placed in screen space
constexpr std::size_t kFrameTableSize = tables::kFrameMetrics.size();   // 460
// The pass looks the metrics up by the frame number with the drawn bit (bit 13): a frame word
// that still carries the drawn bit lies past the tables. (draw_object clears the bit first.)
constexpr u16 kFrameMetricsIndexMask = 0x3FFF;

// The authored record a render slot shows (SceneSprite::object): a creature's spawner, a draw
// list record's pickup (effect source), a terrain slot's platform (the widescreen simulation's
// extension records of those roles included).
u32 slot_object(const GameState& s, unsigned slot) {
    const auto [role, i] = role_of(slot);
    switch (role) {
    case SlotRole::Creature: return world_object(WorldObjectKind::Spawner, creature_at(s, i).owner.index);
    case SlotRole::DrawList: {
        const PickupRef link = draw_list_at(s, i).link;
        return link.index == PickupRef::kNone ? 0 : world_object(WorldObjectKind::Pickup, link.index);
    }
    case SlotRole::Terrain: return world_object(WorldObjectKind::Terrain, terrain_at(s, i).link.index);
    default: return 0;
    }
}

void describe_actor(const GameState& s, unsigned slot, SceneSprite& sp) {
    if (slot == kSlotPlayer) {
        const auto cursor = s.slots.player.anim_cursor.index;
        sp.script_site = cursor;
        for (const auto& clip : player_clips) {
            const auto start = static_cast<u8>(tables::kAnimSeqPtrTable[index_of(clip.action)].index);
            const auto frames = player_clip_frames(start);
            // AdvancePlayerAnim leaves its cursor one word beyond the displayed pose.
            if (cursor <= start || std::size_t(cursor - start) > frames.size()) continue;
            const auto step = cursor - start - 1;
            if (frame_number(frames[step]) != sp.frame) continue;
            sp.player_clip_start = start;
            sp.player_clip_frame = static_cast<u8>(step);
            break;
        }
    }
    const auto place = role_of(slot);
    if (place.role == SlotRole::Creature && s.present.frame.surface == Surface::World) {
        const auto& creature = creature_at(s, place.index);
        if (creature.owner.index < std::size(s.live.spawners.records)) {
            const unsigned kind = s.live.spawners.records[creature.owner.index].kind & assets::kSpawnerKindMask;
            if (kind < tables::kCreatureHandlers.size()) {
                sp.creature_handler = static_cast<u8>(tables::kCreatureHandlers[kind]);
                sp.script_site = creature.script.index;
                sp.actor_state = creature.state;
            }
        }
    }
    if (place.role == SlotRole::Particle) {
        const auto& particle = particle_at(s, place.index);
        sp.burst_pickup = particle.life <= effects_detail::kParticleTouchableLife &&
                          effects_detail::can_be_taken(sp.frame);
    }
    if (place.role == SlotRole::BossPart && s.level.loaded_level == kLevelTower)
        sp.actor_state = static_cast<u8>(index_of(s.level5.tree_phase));
    if (place.role == SlotRole::BossPart &&
        (s.level.loaded_level == kLevelGorilla || s.level.loaded_level == kLevelCastleGorilla)) {
        const auto op = s.boss.boss_op_byte & ~boss_detail::kLoweredPose;
        if (unsigned(op) < tables::kBossOpTable.size()) {
            sp.gorilla_part = tables::kBossOpTable[op].slot_part[place.index];
            sp.gorilla_pose = s.boss.boss_op_byte;
            sp.gorilla_mirrored = s.boss.boss_mirrored;
            sp.gorilla_script = s.boss.fight.anim_latch.index;
            sp.script_site = static_cast<u16>(s.boss.boss_anim_cursor.index - 1);
            sp.gorilla_root_x = s.boss.boss_pose[0].x;
            sp.gorilla_root_y = s.boss.boss_pose[0].y;
            sp.gorilla_generation = s.present.slot_generation[kSlotBossPart0];
        }
    }
}

// draw_object (sprites.c): one render slot of the pass. Clears the drawn bit and ticks the blink
// countdown; a sprite that lies in the window (the simulation's width x height) is marked drawn,
// its flash request is consumed, and it is recorded.
void draw_object(Sim& g, unsigned slot) {
    GameState& s = g.st;
    SlotHeader& h = s.slots.header(slot);
    h.clear_drawn();
    const u16 frame_word = h.frame;
    const bool mirror = frame_mirrored(frame_word);   // the older mirror bits are never read

    // A blinking sprite is drawn black except on every 4th pass.
    h.blink = sat_dec8(h.blink);
    SpritePass pass;
    if (h.blink == 0 || (s.per_life.clock.sprite_pass_counter & 3) == 0) {
        pass = frame_flashing(frame_word) ? SpritePass::Flash : SpritePass::Normal;
    } else {
        pass = SpritePass::Black;
    }
    const u16 frame = static_cast<u16>(frame_word & kFrameMetricsIndexMask);

    // The hot spot is a signed byte: X from the left edge (from the right one when mirrored), Y
    // from the bottom anchor.
    const FrameMetricsAsRead m = frame_metrics_as_read(g, frame);
    u8 hot_x = m.hot_x;
    if (mirror) {
        if (!m.size_known) unreachable_quirk("DrawSpriteObjects: mirrored frame with unknown width");
        hot_x = static_cast<u8>(m.width - hot_x);
    }
    const int hot_y = static_cast<i8>(m.hot_y);
    // The placement is 16-bit screen arithmetic: positions wrap and are compared signed.
    i16 left = wrap16(h.x - static_cast<i8>(hot_x));
    i16 bottom;
    if (frame == kFrameGauge) {
        // quirk: the gauge is placed without the camera, without the left and right tests and
        // without the bottom > 0 test (sprites.c draw_object).
        bottom = wrap16(h.y + hot_y);
    } else {
        // The camera's pixel X (CameraCol * 16; plus the modern camera's fine X).
        left = static_cast<i16>(left - camera_px_x(s));
        // c/sprites.c draw_object (variant): the view's width (320 classic) and, below, its
        // height (176) bound the window tests.
        if (left >= s.view.geo.width_px) return;
        if (!m.size_known) unreachable_quirk("DrawSpriteObjects: a level-5 pose-row frame inside the view");
        if (static_cast<i16>(left + m.width) < 0) return;
        bottom = wrap16(h.y + hot_y + s.per_life.shake.rows - camera_px_y(s));
        if (bottom <= 0) return;
    }
    const i16 top = static_cast<i16>(bottom - m.height);
    if (top >= s.view.geo.height_px) return;

    h.mark_drawn();

    GameplayScene& frame_scene = s.present.frame;
    Transition& iris = s.present.iris;
    SceneSprite sp;
    sp.slot = static_cast<u16>(slot);
    sp.gen = s.present.slot_generation[slot];
    sp.id = sprite_id(sp.gen, slot);
    sp.frame = frame_number(frame_word);
    sp.mirror = mirror;
    sp.pass = pass;
    sp.blink_remaining = h.blink;
    sp.effect_step = s.present.sim_step;
    sp.screen_space = frame == kFrameGauge;
    sp.attached = slot == kSlotOverlay;
    describe_actor(s, slot, sp);
    if (frame_scene.surface == Surface::World) sp.object = slot_object(s, slot);
    sp.world_x = h.x;
    sp.world_y = h.y;
    sp.screen_x = left;
    sp.screen_y = top;
    if (iris.kind == TransitionKind::Iris) {
        push_or_trap(iris.iris_sprites, sp, "DrawSpriteObjects: more iris sprites than Scene capacity");
    } else {
        push_or_trap(frame_scene.sprites, sp, "DrawSpriteObjects: more sprites than Scene capacity");
    }
}

// ---- widescreen margin sources (docs/WIDESCREEN.md) --------------------------------------------
//
// After the regular sprites, DrawSpriteObjects appends margin_only sprites: world content that
// the simulation's window (320x176, or the widescreen simulation's width_px x 176) does not show
// and a wider or taller picture does, drawn by the renderer behind the regular sprites and
// only outside that window. The capture reads the state (const) and writes only the scene
// image's sprite list; nothing in the simulation reads it back.
//
// Coverage: every sprite of the classes below whose rectangle (as the pass would place it, with
// ShakeRows) touches the window grown by kMarginReach to the left and right and kMarginReachY
// above and below (the coverage note in scene.hpp). The placement is computed in 32 bits from
// the signed world coordinates: inside the grown window it equals the pass's 16-bit arithmetic,
// and no far record can wrap into it (|world - camera| stays below 0x8000 + 0x1100).
//
// Classes, in the original's layering (slot 115 drawn first, slot 0 last; in the widescreen
// simulation the descending role order of render_slot, each role's extension records next to it):
//   live    a record of a render slot that the pass culled by any of its window tests (X or Y):
//           its own state, position, frame, mirror and blink, under its own sprite id (the
//           presenter's interpolation and the handoff to the regular sprite are the slot's own
//           motion). Such a sprite lies wholly outside the window (the pass's culls). A pending
//           flash request is shown as a normal draw: the original consumes it at the first draw
//           inside the window and flashes there.
//   source  a pickup (an effect source) BuildEffectDrawList did not take into a draw-list
//           record: frozen there (Y and sway are not stepped while a source is out of the list),
//           shown at its frame word and its current X/Y, which is exactly where the draw list
//           resumes it.
//   terrain a platform UpdateTerrainEntities did not project into a terrain slot: it moves
//           every tick regardless of the camera; shown at its current X and Y - 2 (the unridden
//           projection) with its frame.
//   spawner a creature spawner of kind 1..9 (the spawners that place their creature when the
//           point is in the camera window) that has no live creature (not busy), is not retired
//           (sprite 0xFFFF) and is enabled in this difficulty (kind bit 7 only with ExpertMode 1): shown at its point with frame =
//           its sprite word, the pose and place the spawn gives the creature on its first frame.
// A record of the last three classes is published only when some of it lies outside the window
// (the pass would not have drawn it inside either). The simulation's picture never shows any of
// them; SleepingTerrain is the reconstruction's allowlist (native/enh_margin.c): the terrain class
// restricted to directional records at rest, a partial capture (reach 0, 0).
//
// Not represented: spawner kinds 0 and 10 (spawn relative to the player), 11 (random spawn Y from
// NextWindRandom, hidden first state), 12 (spawned by the player's distance, not by the camera:
// the original shows nothing before the spawn, inside its window too).
constexpr u32 kMarginSourceOrdinal = 0;      // effect sources: ordinals 0..69
constexpr u32 kMarginTerrainOrdinal = 70;    // platforms: 70..85
constexpr u32 kMarginSpawnerOrdinal = 86;    // spawners: 86..242
static_assert(kMarginTerrainOrdinal == kMarginSourceOrdinal + assets::kPickupCount);
static_assert(kMarginSpawnerOrdinal == kMarginTerrainOrdinal + assets::kPlatformCount);
static_assert(kMarginSpawnerOrdinal + assets::kSpawnerCapacity < 0x1000);

struct MarginCapture {
    const GameState& s;
    GameplayScene& out;
    i32 camera_x = 0;
    i32 camera_y = 0;
    i32 view_w = kViewWidth;    // the pass's window (draw_object: geo.width_px x geo.height_px)
    i32 view_h = kViewHeight;
    bool rows_only = false;     // SleepingTerrain: the reconstruction's rows (the pass's vertical culls)
    bool full = false;

    // The sprite pass's placement of frame word `fw` at (x, y) (draw_object for the frames of
    // the tables, ShakeRows included), without its culls. False for frames outside the tables,
    // the gauge, and a rectangle that does not touch the window grown by the reaches.
    bool place(u16 fw, i16 x, i16 y, SceneSprite& sp, const tables::FrameMetrics*& fm) const {
        const u16 f = static_cast<u16>(fw & kFrameMetricsIndexMask);
        if (f >= kFrameTableSize || f == kFrameGauge) return false;
        fm = &tables::kFrameMetrics[f];
        sp.frame = frame_number(fw);
        sp.mirror = frame_mirrored(fw);
        const u8 hot_x = sp.mirror ? static_cast<u8>(fm->width - fm->hot_x) : fm->hot_x;
        // 32-bit placement from the signed world words (see the coverage note above).
        const i32 left = i32{x} - i32{static_cast<i8>(hot_x)} - camera_x;
        const i32 bottom = i32{y} + i32{static_cast<i8>(fm->hot_y)} + i32{s.per_life.shake.rows} - camera_y;
        const i32 top = bottom - fm->height;
        if (left >= view_w + kMarginReach || left + fm->width <= -kMarginReach) return false;
        if (rows_only ? (bottom <= 0 || top >= view_h) : (top >= view_h + kMarginReachY || bottom <= -kMarginReachY)) return false;
        sp.world_x = static_cast<i16>(x);
        sp.world_y = static_cast<i16>(y);
        sp.screen_x = static_cast<i16>(left);
        sp.screen_y = static_cast<i16>(top);
        return true;
    }

    void push(SceneSprite& sp, unsigned slot) {
        sp.margin_only = true;
        sp.attached = slot == kSlotOverlay;
        if (!full && !out.sprites.push_back(sp)) full = true;   // presentation extra: dropped when full
    }

    // A record that the pass did not draw: only when some of it lies outside the window.
    void push_record(u16 fw, i16 x, i16 y, u32 ordinal, u32 object, u8 creature_handler = 0xff) {
        SceneSprite sp;
        const tables::FrameMetrics* fm = nullptr;
        if (!place(fw, x, y, sp, fm)) return;
        if (sp.screen_x >= 0 && sp.screen_x + fm->width <= view_w && sp.screen_y >= 0 && sp.screen_y + fm->height <= view_h)
            return;
        sp.slot = static_cast<u16>(kMarginSlotBase + ordinal);
        sp.gen = s.present.level_epoch;
        sp.id = kMarginIdBit | ordinal;
        sp.pass = frame_flashing(fw) ? SpritePass::Flash : SpritePass::Normal;
        sp.effect_step = s.present.sim_step;
        sp.object = object;
        sp.creature_handler = creature_handler;
        push(sp, kSlotCount);
    }

    // An occupied render slot the pass did not draw: every occupied slot reaches draw_object,
    // so an undrawn one failed one of its window culls (X >= width, X + width < 0, bottom <= 0,
    // top >= height).
    void live_slot(unsigned slot) {
        const SlotHeader& h = s.slots.header(slot);
        if (h.is_free() || h.drawn()) return;
        SceneSprite sp;
        const tables::FrameMetrics* fm = nullptr;
        if (!place(h.frame, h.x, h.y, sp, fm)) return;
        sp.slot = static_cast<u16>(slot);
        sp.gen = s.present.slot_generation[slot];
        sp.id = sprite_id(sp.gen, slot);
        sp.pass = h.blink == 0 || (s.per_life.clock.sprite_pass_counter & 3) == 0 ? SpritePass::Normal : SpritePass::Black;
        sp.blink_remaining = h.blink;
        sp.effect_step = s.present.sim_step;
        sp.object = slot_object(s, slot);
        describe_actor(s, slot, sp);
        push(sp, slot);
    }

    void sources() {
        const unsigned listed_count = pool_count(s, PoolKind::DrawList);
        for (u16 k = 0; k < assets::kPickupCount; ++k) {
            const assets::Pickup& src = s.live.pickups[k];
            if (src.is_unused()) continue;
            bool listed = false;
            for (unsigned n = 0; n < listed_count && !listed; ++n) {
                const PoolSlot& d = draw_list_at(s, n);
                listed = !d.is_free() && d.link.index == k;
            }
            if (!listed) push_record(src.frame, src.x, src.y, kMarginSourceOrdinal + k, world_object(WorldObjectKind::Pickup, k));
        }
    }

    // In a terrain slot (any: a culled one is a live margin sprite), or drawn by one (the
    // reconstruction's test, for which a projected but culled record is still a candidate).
    bool projected(unsigned k, bool drawn_only) const {
        const unsigned count = pool_count(s, PoolKind::Terrain);
        for (unsigned n = 0; n < count; ++n) {
            const TerrainSlot& t = terrain_at(s, n);
            if (t.is_free() || t.link.index != k) continue;
            if (!drawn_only || t.drawn()) return true;
        }
        return false;
    }

    void terrain(bool sleeping_only) {
        for (u16 k = 0; k < assets::kPlatformCount; ++k) {
            const assets::Platform& t = s.live.platforms[k];
            if (t.is_free() || projected(k, sleeping_only)) continue;
            if (sleeping_only) {
                // native/enh_margin.c: the early return of the directional update.
                if (t.falling()) continue;
                const assets::MovingPlatform& m = std::get<assets::MovingPlatform>(t.motion);
                if (m.cur_speed != 0 || static_cast<i8>(m.target_speed()) < 0 || (t.flags & (assets::kPlatformRidden | assets::kPlatformAlways)) != 0) continue;
            }
            push_record(t.sprite, t.x, wrap16(t.y - 2), kMarginTerrainOrdinal + k, world_object(WorldObjectKind::Terrain, k));
        }
    }

    void spawners() {
        const assets::SpawnerList& list = s.live.spawners;
        for (u16 i = 0; i < list.count; ++i) {
            const assets::Spawner& e = list.records[i];
            if (!spawner_active(s, e) || !spawns_from_camera_window(e.kind & assets::kSpawnerKindMask)) continue;
            const auto kind = e.kind & assets::kSpawnerKindMask;
            push_record(e.sprite, e.x, e.y, kMarginSpawnerOrdinal + i, world_object(WorldObjectKind::Spawner, i),
                        static_cast<u8>(tables::kCreatureHandlers[kind]));
        }
    }
};

// The margin capture of a World image after its sprite pass (the grown window of scene.hpp's
// coverage note is covered only when the whole capture ran).
//
// Worst case of the sprite list: every render slot once (regular or margin: 116 classic, 627 in
// the widescreen simulation at every pool maximum), plus the records no slot holds (at most 70
// effect sources, 16 platforms and kSpawnerCapacity spawners): 116 + 70 + 16 + 157
// = 359 classic, 627 + 243 = 870 wide, below kMaxSceneSprites. The drop-when-full rule of push()
// is therefore never reached.
void record_margin_sources(const GameState& s, const GameConfig& cfg, GameplayScene& out) {
    if (cfg.margin_sources == GameConfig::MarginSources::None || out.surface != Surface::World) return;
    MarginCapture m{s, out};
    m.camera_x = camera_px_x(s);
    m.camera_y = camera_px_y(s);
    m.view_w = s.view.geo.width_px;
    m.view_h = s.view.geo.height_px;
    if (cfg.margin_sources == GameConfig::MarginSources::SleepingTerrain) {
        m.rows_only = true;
        m.terrain(true);
        return;
    }
    // The pass's order (render_slot: classic slot n at index n), each record class at the first
    // render slot of the role it stands for (the original slot is that role's first in both
    // simulations: kSlotCreature0, kSlotDrawList0, kSlotTerrain0).
    for (unsigned n = render_count(s); n-- > 0;) {
        const unsigned slot = render_slot(s, n);
        m.live_slot(slot);
        if (slot == kSlotTerrain0) m.terrain(false);
        if (slot == kSlotDrawList0) m.sources();
        if (slot == kSlotCreature0) m.spawners();
    }
}

}  // namespace

// Original: DrawSpriteObjects. The sprite pass, render slot 115 (drawn first, at the back) down to
// 0.
void draw_sprite_objects(Sim& g) {
    GameState& s = g.st;
    ++s.present.sim_step;
    GameplayScene& frame_scene = s.present.frame;
    Transition& iris = s.present.iris;
    if (iris.kind == TransitionKind::Iris) iris.iris_sprites.clear();
    else frame_scene.sprites.clear();
    s.per_life.clock.sprite_pass_counter = static_cast<u16>(s.per_life.clock.sprite_pass_counter + 1);
    check_slot_identities(s);
    // Identity of the player's overlay (scene.hpp rule (e)).
    const bool overlay = !s.slots.overlay.is_free();
    if (overlay && !s.present.overlay_seen) ++s.present.slot_generation[kSlotOverlay];
    s.present.overlay_seen = overlay;
    // Slot 115 down to 0; c/sprites.c DrawSpriteObjects (variant): descending role order, each
    // role's extension at its own position in the original painter order (render_slot is the
    // identity in the classic simulation).
    for (unsigned n = render_count(s); n-- > 0;) {
        const unsigned slot = render_slot(s, n);
        if (!s.slots.header(slot).is_free()) draw_object(g, slot);
    }
    // Presentation bookkeeping (scene.hpp): the margin capture of a World image that is not
    // frozen.
    if (iris.kind != TransitionKind::Iris) record_margin_sources(g.st, g.cfg, frame_scene);
}

void bump_slot_generation(Sim& g, unsigned slot) {
    if (slot >= kWideSlotCount) unreachable_quirk("bump_slot_generation: render slot out of range");
    // Slot 0 is freed and rewritten inside every update (UpdatePlayer's head, a hit of the
    // swung weapon): its identity follows the sprite passes alone (scene.hpp rule (e)).
    if (slot == kSlotOverlay) return;
    ++g.st.present.slot_generation[slot];
}

void set_slot_frame(Sim& g, unsigned slot, u16 frame) {
    SlotHeader& h = g.st.slots.header(slot);
    const bool was_free = h.is_free();
    h.frame = frame;
    if (was_free != (frame == kSlotFree)) bump_slot_generation(g, slot);
}

void hand_out_render_slot(Sim& g, unsigned slot, u16 frame) {
    g.st.slots.header(slot).frame = frame;
    bump_slot_generation(g, slot);
}

void show_in_render_slot(Sim& g, unsigned slot, u16 frame, bool new_owner) {
    SlotHeader& h = g.st.slots.header(slot);
    const bool fills = h.is_free() && frame != kSlotFree;
    h.frame = frame;
    if (fills || new_owner) bump_slot_generation(g, slot);
}

namespace {
// What check_slot_identities saw at a game's previous sprite pass. Kept outside GameState, so the
// state's layout is the same whether the check runs or not.
struct SlotIdentitySnapshot {
    u32 sim_step = 0;
    std::array<bool, kWideSlotCount> live{};
    std::array<u32, kWideSlotCount> generation{};
};
thread_local std::unordered_map<const GameState*, SlotIdentitySnapshot> t_slot_identities;

#ifdef NDEBUG
std::atomic<bool> g_slot_identity_check{false};
#else
std::atomic<bool> g_slot_identity_check{true};
#endif
}  // namespace

void set_slot_identity_check(bool on) { g_slot_identity_check.store(on, std::memory_order_relaxed); }

void check_slot_identities(GameState& s) {
    if (!g_slot_identity_check.load(std::memory_order_relaxed)) return;
    SlotIdentitySnapshot& last = t_slot_identities[&s];
    // Only consecutive passes of one game are compared (a new game at the same address starts over).
    const bool compare = last.sim_step != 0 && last.sim_step + 1 == s.present.sim_step;
    for (unsigned n = 0; n < render_count(s); ++n) {
        const unsigned slot = render_slot(s, n);
        if (slot == kSlotOverlay) continue;   // rule (e): the sprite pass itself decides
        const bool live = !s.slots.header(slot).is_free();
        const u32 generation = s.present.slot_generation[slot];
        if (compare && last.live[slot] != live && last.generation[slot] == generation) {
            std::fprintf(stderr, "render slot %u %s without a new generation\n", slot, live ? "filled" : "freed");
            std::abort();
        }
        last.live[slot] = live;
        last.generation[slot] = generation;
    }
    last.sim_step = s.present.sim_step;
}

void bump_all_slot_generations(Sim& g) {
    for (u32& gen : g.st.present.slot_generation) ++gen;
}

}  // namespace pre2
