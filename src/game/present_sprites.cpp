// Present: the sprite pass (recon c/sprites.c DrawSpriteObjects / draw_object, StepRandomSeed) and
// the render-slot generations of the Scene identity rules (game/scene.hpp).
//
// The pass keeps every state effect of the original: the drawn bit (cleared, then set for a slot
// that passes the window tests), the flash request consumed at the same point, the blink
// countdown and SpritePassCounter. The pixel work (clipping, mirrored or straight blits) is the
// renderer's: a slot that passes the window tests is recorded as a SceneSprite.
#include <bit>

#include "game/pools.hpp"
#include "game/present.hpp"
#include "game/present_internal.hpp"
#include "game/tables/sprites.hpp"

namespace pre2 {

using namespace present_detail;

namespace {

constexpr u16 kFrameGauge = 309;          // the boss gauge: placed in screen space
constexpr u16 kFrameNoPlayerAnim = 0x1651;
constexpr u16 kFramePoseRowFF = 0x0D2D;   // frame word 0x2D2D with the drawn bit cleared
constexpr std::size_t kFrameTableSize = tables::kFrameMetrics.size();   // 460
// The pass looks the metrics up by the frame number with the drawn bit (bit 13): a frame word
// that still carries the drawn bit lies past the tables. (draw_object clears the bit first.)
constexpr u16 kFrameMetricsIndexMask = 0x3FFF;

struct Metrics {
    u8 width = 0;
    u8 height = 0;
    u8 hot_x = 0;
    u8 hot_y = 0;
    bool size_known = true;   // false: only hot_x is known (see kFramePoseRowFF)
};

// A frame's size and hot spot (FrameWidths, FrameHeights, FrameHotX, FrameHotY). A frame number
// past the 460 table frames reads whatever data follows the tables in the original; the four
// such frame numbers the game can produce resolve to:
//   0x1651 (the player with no animation, PlayerAnimPtr 0, STATE_MAP open question 1): the level
//     template's cell_changes[51] bytes 1 and 2 (width, height) and terrain_entities[2].y (hot x,
//     hot y; raw: LoadSpriteSheet's transform covers only the table frames).
//   0x0D2D (the level 5 tree's pose row 0xFF: frame word 0x2D2D, bosses.md 3.3, its drawn bit
//     cleared by the pass): hot x = the high byte of live effect_sources[14].frame. Its width and
//     height (inside the spawner list) only matter for a slot that passes the X test; the pose
//     row places the slot at X 0x2D2D or 0x452D, always culled, so a draw that would need them
//     traps instead of guessing.
//   0x1938 (the tree's pose row 0xFE: frame word 0x3938 at X 0x3534): hot x is a constant of
//     BossJointTable; culled by the X test like 0x0D2D.
//   0x1FFF (level 5: a hit while the target's second part is hidden flips the flash bit of its
//     free frame word 0xFFFF for one pass, UpdateLevel5Sequence): width and height from the
//     " EXPERT " text, hot x and hot y = bytes 0x368 and 0x369 of the decoded font file.
Metrics frame_metrics(const Sim& g, u16 f) {
    const GameState& s = g.st;
    Metrics m;
    if (f < kFrameTableSize) {
        const tables::FrameMetrics& t = tables::kFrameMetrics[f];
        m.width = t.width;
        m.height = t.height;
        m.hot_x = t.hot_x;
        m.hot_y = t.hot_y;
        return m;
    }
    if (f == kFrameNoPlayerAnim) {
        const assets::LevelBlock& tpl = s.level.block_template;
        m.width = tpl.cell_changes[51].saved_tile;
        m.height = tpl.cell_changes[51].timer_flags;
        m.hot_x = lo8(tpl.terrain_entities[2].y);
        m.hot_y = hi8(tpl.terrain_entities[2].y);
        return m;
    }
    if (f == kFramePoseRowFF) {
        m.hot_x = hi8(s.live.effect_sources[14].frame);
        m.size_known = false;
        return m;
    }
    if (f == tables::kFramePoseRowFESlot107) {
        m.hot_x = tables::kFrameHotXAtIndex1938;
        m.size_known = false;
        return m;
    }
    if (f == kFrameNumberMask) {
        const auto& raw = g.game_assets().font.raw;
        if (raw.size() <= tables::kFrameHotYAtIndex1FFFFontSheetOffset)
            unreachable_quirk("DrawSpriteObjects: ALLFONTS.SQZ shorter than the frame-1FFFh hot spot read");
        m.width = tables::kFrameWidthAtIndex1FFF;
        m.height = tables::kFrameHeightAtIndex1FFF;
        m.hot_x = raw[tables::kFrameHotXAtIndex1FFFFontSheetOffset];
        m.hot_y = raw[tables::kFrameHotYAtIndex1FFFFontSheetOffset];
        return m;
    }
    unreachable_quirk("DrawSpriteObjects: frame number past the sprite tables");
}

// The authored record a render slot shows (SceneSprite::object): a creature's spawner, a draw
// list record's pickup (effect source), a terrain slot's platform (terrain entity) (the widescreen simulation's
// extension records of those roles included).
u32 slot_object(const GameState& s, unsigned slot) {
    const ChildSlot* child = nullptr;
    if (slot >= kSlotChild0 && slot < kSlotChild0 + kChildSlots) child = &s.slots.children[slot - kSlotChild0];
    else if (slot >= kSlotWideChild0 && slot < kSlotWideParticle0) child = &s.slots.wide.children[slot - kSlotWideChild0];
    if (child) return world_object(WorldObjectKind::Entity, child->owner.index);
    const PoolSlot* listed = nullptr;
    if (slot >= kSlotDrawList0 && slot < kSlotDrawList0 + kDrawListSlots) listed = &s.slots.pool[slot - kSlotPool0];
    else if (slot >= kSlotWideDrawList0 && slot < kSlotWidePopup0) listed = &s.slots.wide.draw_list[slot - kSlotWideDrawList0];
    if (listed) return listed->link.index == SourceRef::kNone ? 0 : world_object(WorldObjectKind::EffectSource, listed->link.index);
    if (slot >= kSlotTerrain0 && slot < kSlotTerrain0 + kTerrainDrawSlots)
        return world_object(WorldObjectKind::Terrain, s.slots.terrain[slot - kSlotTerrain0].link.index);
    if (slot >= kSlotWideTerrain0 && slot < kWideSlotCount)
        return world_object(WorldObjectKind::Terrain, s.slots.wide.terrain[slot - kSlotWideTerrain0].link.index);
    return 0;
}

// draw_object (sprites.c): one render slot of the pass. Clears the drawn bit and ticks the blink
// countdown; a sprite that lies in the window (the simulation's width x height) is marked drawn,
// its flash request is consumed, and it is recorded.
void draw_object(Sim& g, unsigned slot) {
    GameState& s = g.st;
    SlotHeader& h = s.slots.header(slot);
    h.frame = static_cast<u16>(h.frame & ~kFrameDrawn);
    const u16 frame_word = h.frame;
    const bool mirror = (frame_word & kFrameMirror) != 0;   // the older mirror bits are never read

    // A blinking sprite is drawn black except on every 4th pass.
    h.blink = sat_dec8(h.blink);
    SpritePass pass;
    if (h.blink == 0 || (s.per_life.sprite_pass_counter & 3) == 0) {
        pass = (frame_word & kFrameFlash) ? SpritePass::Flash : SpritePass::Normal;
    } else {
        pass = SpritePass::Black;
    }
    const u16 frame = static_cast<u16>(frame_word & kFrameMetricsIndexMask);

    // The hot spot is a signed byte: X from the left edge (from the right one when mirrored), Y
    // from the bottom anchor.
    const Metrics m = frame_metrics(g, frame);
    u8 hot_x = m.hot_x;
    if (mirror) {
        if (!m.size_known) unreachable_quirk("DrawSpriteObjects: mirrored frame with unknown width");
        hot_x = static_cast<u8>(m.width - hot_x);
    }
    const int hot_y = static_cast<i8>(m.hot_y);
    // The placement is 16-bit screen arithmetic: positions wrap and are compared signed.
    i16 left = static_cast<i16>(h.x - static_cast<i8>(hot_x));
    i16 bottom;
    if (frame == kFrameGauge) {
        // quirk: the gauge is placed without the camera, without the left and right tests and
        // without the bottom > 0 test (sprites.c draw_object).
        bottom = static_cast<i16>(h.y + hot_y);
    } else {
        // The camera's pixel X (CameraCol * 16; plus the modern camera's fine X).
        left = static_cast<i16>(left - camera_px_x(s));
        // c/sprites.c draw_object (variant): the view's width (320 classic) and, below, its
        // height (176) bound the window tests.
        if (left >= s.view.geo.width_px) return;
        if (!m.size_known) unreachable_quirk("DrawSpriteObjects: a level-5 pose-row frame inside the view");
        if (static_cast<i16>(left + m.width) < 0) return;
        bottom = static_cast<i16>(h.y + hot_y + s.per_life.shake_rows - camera_px_y(s));
        if (bottom <= 0) return;
    }
    const i16 top = static_cast<i16>(bottom - m.height);
    if (top >= s.view.geo.height_px) return;

    h.frame = static_cast<u16>((h.frame | kFrameDrawn) & ~kFrameFlash);

    PresentImage& img = composing(g);
    SceneSprite sp;
    sp.slot = static_cast<u16>(slot);
    sp.gen = s.present.slot_generation[slot];
    sp.id = sprite_id(sp.gen, slot);
    sp.frame = static_cast<u16>(frame_word & kFrameNumberMask);
    sp.mirror = mirror;
    sp.pass = pass;
    sp.screen_space = frame == kFrameGauge;
    sp.attached = slot == kSlotAttack;
    if (img.game.surface == Surface::World) sp.object = slot_object(s, slot);
    sp.world_x = static_cast<i16>(h.x);
    sp.world_y = static_cast<i16>(h.y);
    sp.screen_x = left;
    sp.screen_y = top;
    if (img.transition.kind == TransitionKind::Iris) {
        push_or_trap(img.transition.iris_sprites, sp, "DrawSpriteObjects: more iris sprites than Scene capacity");
    } else {
        push_or_trap(img.game.sprites, sp, "DrawSpriteObjects: more sprites than Scene capacity");
    }
}

// ---- widescreen margin sources (docs/WIDESCREEN.md) --------------------------------------------
//
// After the regular sprites, DrawSpriteObjects appends margin_only sprites: world content that
// the simulation's window (320x176, or the widescreen simulation's width_px x 176) does not show
// and a wider or taller picture does, drawn by the renderer behind the regular sprites and
// only outside that window. The capture reads the state (const) and writes only the composing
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
//   terrain a platform (terrain entity) UpdateTerrainEntities did not project into a terrain slot: it moves
//           every tick regardless of the camera; shown at its current X and Y - 2 (the unridden
//           projection) with its frame.
//   entity  a creature spawner (entity record) of kind 1..9 (EntityHandlerTable
//           SpawnChildWhenVisible family) that has no live creature (not busy), is not retired (sprite 0xFFFF) and is enabled in this
//           difficulty (kind bit 7 only with ExpertMode 1): shown at its point with frame =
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
constexpr u32 kMarginTerrainOrdinal = 70;    // terrain entities: 70..85
constexpr u32 kMarginEntityOrdinal = 86;     // entity records: 86..242
static_assert(kMarginTerrainOrdinal == kMarginSourceOrdinal + assets::kEffectSourceCount);
static_assert(kMarginEntityOrdinal == kMarginTerrainOrdinal + assets::kTerrainEntityCount);
static_assert(kMarginEntityOrdinal + assets::kEntityCapacity < 0x1000);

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
    bool place(u16 fw, u16 x, u16 y, SceneSprite& sp, const tables::FrameMetrics*& fm) const {
        const u16 f = static_cast<u16>(fw & kFrameMetricsIndexMask);
        if (f >= kFrameTableSize || f == kFrameGauge) return false;
        fm = &tables::kFrameMetrics[f];
        sp.frame = static_cast<u16>(fw & kFrameNumberMask);
        sp.mirror = (fw & kFrameMirror) != 0;
        const u8 hot_x = sp.mirror ? static_cast<u8>(fm->width - fm->hot_x) : fm->hot_x;
        // 32-bit placement from the signed world words (see the coverage note above).
        const i32 left = i32{static_cast<i16>(x)} - i32{static_cast<i8>(hot_x)} - camera_x;
        const i32 bottom = i32{static_cast<i16>(y)} + i32{static_cast<i8>(fm->hot_y)} +
                           i32{static_cast<i16>(s.per_life.shake_rows)} - camera_y;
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
        sp.attached = slot == kSlotAttack;
        if (!full && !out.sprites.push_back(sp)) full = true;   // presentation extra: dropped when full
    }

    // A record that the pass did not draw: only when some of it lies outside the window.
    void push_record(u16 fw, u16 x, u16 y, u32 ordinal, u32 object) {
        SceneSprite sp;
        const tables::FrameMetrics* fm = nullptr;
        if (!place(fw, x, y, sp, fm)) return;
        if (sp.screen_x >= 0 && sp.screen_x + fm->width <= view_w && sp.screen_y >= 0 && sp.screen_y + fm->height <= view_h)
            return;
        sp.slot = static_cast<u16>(kMarginSlotBase + ordinal);
        sp.gen = s.present.level_epoch;
        sp.id = kMarginIdBit | ordinal;
        sp.pass = (fw & kFrameFlash) ? SpritePass::Flash : SpritePass::Normal;
        sp.object = object;
        push(sp, kSlotCount);
    }

    // An occupied render slot the pass did not draw: every occupied slot reaches draw_object,
    // so an undrawn one failed one of its window culls (X >= width, X + width < 0, bottom <= 0,
    // top >= height).
    void live_slot(unsigned slot) {
        const SlotHeader& h = s.slots.header(slot);
        if (h.is_free() || (h.flags() & kFlagsDrawn)) return;
        SceneSprite sp;
        const tables::FrameMetrics* fm = nullptr;
        if (!place(h.frame, h.x, h.y, sp, fm)) return;
        sp.slot = static_cast<u16>(slot);
        sp.gen = s.present.slot_generation[slot];
        sp.id = sprite_id(sp.gen, slot);
        sp.pass = h.blink == 0 || (s.per_life.sprite_pass_counter & 3) == 0 ? SpritePass::Normal : SpritePass::Black;
        sp.object = slot_object(s, slot);
        push(sp, slot);
    }

    void sources() {
        const unsigned listed_count = pool_count(s, PoolKind::DrawList);
        for (u16 k = 0; k < assets::kEffectSourceCount; ++k) {
            const assets::EffectSource& src = s.live.effect_sources[k];
            if (src.frame == assets::kEffectSourceUnused) continue;
            bool listed = false;
            for (unsigned n = 0; n < listed_count && !listed; ++n) {
                const PoolSlot& d = draw_list_at(s, n);
                listed = !d.is_free() && d.link.index == k;
            }
            if (!listed) push_record(src.frame, src.x, src.y, kMarginSourceOrdinal + k, world_object(WorldObjectKind::EffectSource, k));
        }
    }

    // In a terrain slot (any: a culled one is a live margin sprite), or drawn by one (the
    // reconstruction's test, for which a projected but culled record is still a candidate).
    bool projected(unsigned k, bool drawn_only) const {
        const unsigned count = pool_count(s, PoolKind::Terrain);
        for (unsigned n = 0; n < count; ++n) {
            const TerrainSlot& t = terrain_at(s, n);
            if (t.is_free() || t.link.index != k) continue;
            if (!drawn_only || (t.flags() & kFlagsDrawn)) return true;
        }
        return false;
    }

    void terrain(bool sleeping_only) {
        for (u16 k = 0; k < assets::kTerrainEntityCount; ++k) {
            const assets::TerrainEntity& t = s.live.terrain_entities[k];
            if (t.sprite == assets::kTerrainFree || projected(k, sleeping_only)) continue;
            if (sleeping_only) {
                // native/enh_margin.c: the early return of the directional update.
                if (t.falling()) continue;
                const assets::TerrainDirectional& m = std::get<assets::TerrainDirectional>(t.motion);
                if (m.cur_speed != 0 || static_cast<i8>(m.target_speed()) < 0 || (t.flags & 0xC0) != 0) continue;
            }
            push_record(t.sprite, t.x, static_cast<u16>(t.y - 2), kMarginTerrainOrdinal + k, world_object(WorldObjectKind::Terrain, k));
        }
    }

    void entities() {
        const assets::EntityList& list = s.live.entities;
        for (u16 i = 0; i < list.count; ++i) {
            const assets::Entity& e = list.records[i];
            if (e.sprite == assets::kEntityRetired || (e.flags & assets::kEntBusy)) continue;
            if (s.game.expert_mode != 1 && (e.kind & assets::kEntityExpertOnly)) continue;
            const unsigned kind = e.kind & assets::kEntityKindMask;
            if (kind < 1 || kind > 9) continue;
            push_record(e.sprite, e.x, e.y, kMarginEntityOrdinal + i, world_object(WorldObjectKind::Entity, i));
        }
    }
};

// The margin capture of a World image after its sprite pass (the grown window of scene.hpp's
// coverage note is covered only when the whole capture ran).
//
// Worst case of the sprite list: every render slot once (regular or margin: 116 classic, 627 in
// the widescreen simulation at every pool maximum), plus the records no slot holds (at most 70
// effect sources, 16 terrain entities and kEntityCapacity entity records): 116 + 70 + 16 + 157
// = 359 classic, 627 + 243 = 870 wide, below kMaxSceneSprites. The drop-when-full rule of push()
// is therefore never reached.
void record_margin_sources(const GameState& s, const GameConfig& cfg, GameplayScene& out) {
    if (cfg.margin_sources == GameConfig::MarginSources::None || out.surface != Surface::World) return;
    MarginCapture m{s, out};
    m.camera_x = camera_px_x(s);
    m.camera_y = (s.camera.camera_row << 4) + s.per_life.fine_scroll;
    m.view_w = s.view.geo.width_px;
    m.view_h = s.view.geo.height_px;
    if (cfg.margin_sources == GameConfig::MarginSources::SleepingTerrain) {
        m.rows_only = true;
        m.terrain(true);
        return;
    }
    // The pass's order (render_slot: classic slot n at index n), each record class at the first
    // render slot of the role it stands for (the original slot is that role's first in both
    // simulations: kSlotChild0, kSlotDrawList0, kSlotTerrain0).
    for (unsigned n = render_count(s); n-- > 0;) {
        const unsigned slot = render_slot(s, n);
        m.live_slot(slot);
        if (slot == kSlotTerrain0) m.terrain(false);
        if (slot == kSlotDrawList0) m.sources();
        if (slot == kSlotChild0) m.entities();
    }
}

}  // namespace

// StepRandomSeed: the game's main random generator.
u16 step_random_seed(Sim& g) {
    g.st.rng.random_seed = std::rotr(static_cast<u16>(g.st.rng.random_seed + 0x9248), 3);
    return g.st.rng.random_seed;
}

// DrawSpriteObjects: the sprite pass, render slot 115 (drawn first, at the back) down to 0.
void draw_sprite_objects(Sim& g) {
    GameState& s = g.st;
    ++s.present.sim_step;
    PresentImage& img = composing(g);
    if (img.transition.kind == TransitionKind::Iris) img.transition.iris_sprites.clear();
    else img.game.sprites.clear();
    s.per_life.sprite_pass_counter = static_cast<u16>(s.per_life.sprite_pass_counter + 1);
    // Identity of the player's overlay (scene.hpp rule (e)).
    const bool overlay = s.slots.attack.frame != kSlotFree;
    if (overlay && !s.present.overlay_seen) ++s.present.slot_generation[kSlotAttack];
    s.present.overlay_seen = overlay;
    // Slot 115 down to 0; c/sprites.c DrawSpriteObjects (variant): descending role order, each
    // role's extension at its own position in the original painter order (render_slot is the
    // identity in the classic simulation).
    for (unsigned n = render_count(s); n-- > 0;) {
        const unsigned slot = render_slot(s, n);
        if (s.slots.header(slot).frame != kSlotFree) draw_object(g, slot);
    }
    // Presentation bookkeeping (scene.hpp): the margin capture of a World image that is not
    // frozen.
    if (img.transition.kind != TransitionKind::Iris) record_margin_sources(g.st, g.cfg, img.game);
}

void bump_slot_generation(Sim& g, unsigned slot) {
    if (slot >= kWideSlotCount) unreachable_quirk("bump_slot_generation: render slot out of range");
    // Slot 0 is freed and rewritten inside every update (UpdatePlayer's head, a hit of the
    // swung weapon): its identity follows the sprite passes alone (scene.hpp rule (e)).
    if (slot == kSlotAttack) return;
    ++g.st.present.slot_generation[slot];
}

void bump_all_slot_generations(Sim& g) {
    for (u32& gen : g.st.present.slot_generation) ++gen;
}

}  // namespace pre2
