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
Metrics frame_metrics(const GameState& s, u16 f) {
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

    const Metrics m = frame_metrics(s, f);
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
        if (!m.size_known) unreachable_quirk("DrawSpriteObjects: frame 0D2Dh inside the view");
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
    for (unsigned slot = kSlotCount; slot-- > 0;) {
        if (s.slots.header(slot).frame != kSlotFree) draw_object(g, slot);
    }
}

void bump_slot_generation(Sim& g, unsigned slot) {
    if (slot >= kSlotCount) unreachable_quirk("bump_slot_generation: render slot out of range");
    ++g.st.present.slot_generation[slot];
}

void bump_all_slot_generations(Sim& g) {
    for (u32& gen : g.st.present.slot_generation) ++gen;
}

}  // namespace pre2
