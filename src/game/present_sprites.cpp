// Present: the sprite pass (recon c/sprites.c DrawSpriteObjects / draw_object, StepRandomSeed) and
// the render-slot generations of the Scene identity rules (game/scene.hpp).
//
// The pass keeps every state effect of the original: the drawn bit 2000h (cleared, then set for a
// slot that reaches the blitter), the flash request 4000h consumed at the same point, the blink
// countdown and SpritePassCounter. The pixel work (clipping, mirrored/straight blits, plane passes)
// is the renderer's: a slot that reaches loc_28B6 is recorded as a SceneSprite.
#include "game/present.hpp"
#include "game/present_internal.hpp"
#include "game/tables/sprites.hpp"

namespace pre2 {

using namespace present_detail;

namespace {

constexpr u16 kFrameGauge = 309;          // FRAME_309_BX / 2: the boss gauge, screen space
constexpr u16 kFrameNoPlayerAnim = 0x1651;
constexpr u16 kFramePoseRowFF = 0x0D2D;   // 2D2Dh with the drawn bit cleared
constexpr std::size_t kFrameTableSize = tables::kFrameMetrics.size();   // 460

struct Metrics {
    u8 width = 0;
    u8 height = 0;
    u8 hot_x = 0;
    u8 hot_y = 0;
    bool size_known = true;   // false: only hot_x is known (see kFramePoseRowFF)
};

// The four metric bytes at FrameWidths/FrameHeights (7190h + 2f) and FrameHotX/FrameHotY
// (752Ah + 2f). Frames past the tables read whatever DATA holds there; the two frame numbers the
// game can produce are resolved to the fields at those addresses:
//   1651h (PlayerAnimPtr 0000h, STATE_MAP open question 1): 9E32h..9E33h and A1CCh..A1CDh lie in
//     the level template (9203h): cell_changes[51] +1/+2 and terrain_entities[2].y (raw hot_y,
//     LoadSpriteSheet's transform covers only the 460 table frames).
//   0D2Dh (level 5, PartAPose FFh -> frame 2D2Dh, bosses.md 3.3; the pass clears its 2000h bit
//     first): FrameHotX at 8F84h = high byte of live effect_sources[14].frame. Its width and
//     height (8BEAh, inside the entity list) only matter for a slot that is not culled by the
//     X test; the pose row places the slot at X 2D2Dh or 452Dh, always culled, so a draw that
//     would need them traps instead of guessing.
//   1938h (level 5, PartAPose FEh -> frame 3938h at X 3534h): FrameHotX at A79Ah, a constant of
//     BossJointTable; culled by the X test like 0D2Dh.
//   1FFFh (level 5: a hit while the target's second part is hidden flips bit 4000h of its free
//     frame word FFFFh for one pass, UpdateLevel5Sequence loc_7001): width and height at B18Eh
//     (the " EXPERT " text), hot_x and hot_y at B528h, bytes 368h/369h of the decoded font file.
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

// draw_object (sprites.c): one slot of SpriteObjectLoop.
void draw_object(Sim& g, unsigned slot) {
    GameState& s = g.st;
    SlotHeader& h = s.slots.header(slot);
    h.set_flags(static_cast<u8>(h.flags() & 0xDF));     // clear the drawn flag
    const u16 fw = h.frame;
    const bool mirror = (fw & kFrameMirror) != 0;       // MirrorBits bit 0 (the older bits are never read)

    const u8 cnt = sat_dec8(h.blink);
    h.blink = cnt;
    SpritePass pass;
    if (cnt == 0 || (lo8(s.per_life.sprite_pass_counter) & 3) == 0) {
        pass = (fw & kFrameFlash) ? SpritePass::Flash : SpritePass::Normal;
    } else {
        pass = SpritePass::Black;
    }
    // bx = (fw << 1) & 7FFFh: the frame number with bit 13 (just cleared) included.
    const u16 f = static_cast<u16>(fw & 0x3FFF);

    const Metrics m = frame_metrics(g, f);
    u8 hx = m.hot_x;
    if (mirror) {
        if (!m.size_known) unreachable_quirk("DrawSpriteObjects: mirrored frame with unknown width");
        hx = b8(m.width - hx);
    }
    u16 ax = w16(s.slots.header(slot).x - sx8(hx));

    u16 rel;
    u16 screen_x;
    if (f == kFrameGauge) {
        // quirk: frame 309 is placed without the camera, without the left test and without the
        // rel > 0 test (sprites.c draw_object).
        screen_x = ax;
        rel = w16(sx8(m.hot_y) + h.y);
    } else {
        ax = w16(ax - w16(s.camera.camera_col << 4));
        screen_x = ax;
        if (s16(ax) >= 0x140) return;
        if (!m.size_known) unreachable_quirk("DrawSpriteObjects: a level-5 pose-row frame inside the view");
        const u16 cx = w16(ax + m.width);
        if (cx & 0x8000) return;
        ax = w16(sx8(m.hot_y) + h.y + s.per_life.shake_rows);
        const u16 cam = w16(w16(s.camera.camera_row << 4) + s.per_life.fine_scroll);
        ax = w16(ax - cam);
        if (s16(ax) <= 0) return;
        rel = ax;
    }
    const u16 top = w16(rel - m.height);
    if (s16(top) >= 0xB0) return;

    // loc_28B6: marked drawn, the flash request consumed.
    h.set_flags(static_cast<u8>((h.flags() | kFlagsDrawn) & 0xBF));

    SceneSprite sp;
    sp.slot = static_cast<u16>(slot);
    sp.gen = s.present.slot_generation[slot];
    sp.id = sprite_id(sp.gen, slot);
    sp.frame = static_cast<u16>(fw & kFrameNumberMask);
    sp.mirror = mirror;
    sp.pass = pass;
    sp.screen_space = f == kFrameGauge;
    sp.world_x = s16(h.x);
    sp.world_y = s16(h.y);
    sp.screen_x = s16(screen_x);
    sp.screen_y = s16(top);
    PresentImage& img = composing(g);
    if (img.transition.kind == TransitionKind::Iris) {
        push_or_trap(img.transition.iris_sprites, sp, "DrawSpriteObjects: more iris sprites than Scene capacity");
    } else {
        push_or_trap(img.game.sprites, sp, "DrawSpriteObjects: more sprites than Scene capacity");
    }
}

// Widescreen margin sources (pre2_recon 314aa21 native/enh_margin.c, enh_margin_capture):
// terrain entities the sprite pass did not draw but whose rest position is known for certain,
// recorded after the regular sprites as margin_only so a wider presentation can show them
// outside the original 320x176 window. Only a SLEEPING directional entity qualifies: current
// speed 0, target speed not negative, neither the ridden nor the always flag, i.e. the early
// return of UpdateTerrainEntities, which leaves the record where the level file put it. Reads
// only; the 320-wide picture never shows these sprites.
constexpr u32 kMarginIdBit = 0x80000000u;
constexpr unsigned kMarginTerrainOrdinal = 70;     // ordinals 0..69 are reserved for the effect sources
constexpr u16 kMarginSlotBase = 0xF000;

void record_margin_sources(Sim& g) {
    const GameState& s = g.st;
    PresentImage& img = composing(g);
    if (img.game.surface != Surface::World) return;
    const i32 camera_x = s.camera.camera_col << 4;
    const i32 camera_y = (s.camera.camera_row << 4) + s.per_life.fine_scroll;
    for (unsigned i = 0; i < assets::kTerrainEntityCount; ++i) {
        const assets::TerrainEntity& t = s.live.terrain_entities[i];
        if (t.sprite == assets::kTerrainFree || t.falling()) continue;
        const assets::TerrainDirectional& m = std::get<assets::TerrainDirectional>(t.motion);
        if (m.cur_speed != 0 || static_cast<i8>(m.target_speed()) < 0 || (t.flags & 0xC0) != 0) continue;
        // Already drawn through a terrain slot of this pass?
        bool published = false;
        for (const SceneSprite& sp : img.game.sprites) {
            if (sp.slot < kSlotTerrain0 || sp.slot >= kSlotTerrain0 + kTerrainDrawSlots) continue;
            if (s.slots.terrain[sp.slot - kSlotTerrain0].link.index == i) published = true;
        }
        if (published) continue;
        const u16 f = static_cast<u16>(t.sprite & kFrameNumberMask);
        if (f >= kFrameTableSize || f == kFrameGauge) continue;
        const tables::FrameMetrics& fm = tables::kFrameMetrics[f];
        const bool mirror = (t.sprite & kFrameMirror) != 0;
        const u8 hx = mirror ? b8(fm.width - fm.hot_x) : fm.hot_x;
        const i32 x = s16(t.x);
        const i32 y = s16(w16(t.y - 2));
        const i32 sx = x - static_cast<i8>(hx) - camera_x;
        const i32 sy = y + static_cast<i8>(fm.hot_y) + s16(s.per_life.shake_rows) - camera_y - fm.height;
        // Entirely inside the original window: the pass would have drawn it if the game meant to.
        if (sx >= 0 && sx + fm.width <= kViewWidth && sy >= 0 && sy + fm.height <= kViewHeight) continue;
        SceneSprite sp;
        sp.slot = static_cast<u16>(kMarginSlotBase + kMarginTerrainOrdinal + i);
        sp.gen = s.present.level_epoch;
        sp.id = kMarginIdBit | (kMarginTerrainOrdinal + i);
        sp.frame = f;
        sp.mirror = mirror;
        sp.pass = (t.sprite & kFrameFlash) ? SpritePass::Flash : SpritePass::Normal;
        sp.margin_only = true;
        sp.world_x = static_cast<i16>(x);
        sp.world_y = static_cast<i16>(y);
        sp.screen_x = static_cast<i16>(sx);
        sp.screen_y = static_cast<i16>(sy);
        if (!img.game.sprites.push_back(sp)) return;   // presentation extra: dropped when the list is full
    }
}

}  // namespace

// StepRandomSeed (cs:26CF).
u16 step_random_seed(Sim& g) {
    u16 ax = w16(g.st.rng.random_seed + 0x9248);
    ax = static_cast<u16>((ax >> 3) | (ax << 13));
    g.st.rng.random_seed = ax;
    return ax;
}

// DrawSpriteObjects (cs:26FA).
void draw_sprite_objects(Sim& g) {
    GameState& s = g.st;
    ++s.present.sim_step;
    PresentImage& img = composing(g);
    if (img.transition.kind == TransitionKind::Iris) img.transition.iris_sprites.clear();
    else img.game.sprites.clear();
    s.per_life.sprite_pass_counter = w16(s.per_life.sprite_pass_counter + 1);
    // Identity of the player's overlay (scene.hpp rule (e)).
    const bool overlay = s.slots.attack.frame != kSlotFree;
    if (overlay && !s.present.overlay_seen) ++s.present.slot_generation[kSlotAttack];
    s.present.overlay_seen = overlay;
    for (unsigned slot = kSlotCount; slot-- > 0;) {
        if (s.slots.header(slot).frame != kSlotFree) draw_object(g, slot);
    }
    if (img.transition.kind != TransitionKind::Iris) record_margin_sources(g);
}

void bump_slot_generation(Sim& g, unsigned slot) {
    if (slot >= kSlotCount) unreachable_quirk("bump_slot_generation: render slot out of range");
    // Slot 0 is freed and rewritten inside every update (UpdatePlayer's head, a hit of the
    // swung weapon): its identity follows the sprite passes alone (scene.hpp rule (e)).
    if (slot == kSlotAttack) return;
    ++g.st.present.slot_generation[slot];
}

void bump_all_slot_generations(Sim& g) {
    for (u32& gen : g.st.present.slot_generation) ++gen;
}

}  // namespace pre2
