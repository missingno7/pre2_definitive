// Present: pages, palette and the Scene bookkeeping (recon c/render.c FlipDisplayPage,
// SetLevelVideoMode, ClearDisplayPage; c/level.c ClearDrawPage; c/system.c SetLevelPalette,
// SetDacBlock0To15IfFlag; c/player.c StepPaletteFade), the publication of the shown image record
// and the transition records of the runtime's wipe loops (game/scene.hpp).
#include <algorithm>

#include "game/present.hpp"
#include "game/present_internal.hpp"
#include "game/tables/level.hpp"
#include "game/tables/palettes.hpp"
#include "game/tables/sprites.hpp"

namespace pre2 {

using namespace present_detail;

namespace {

assets::Rgb6 to_dac(const tables::Rgb6& c) { return assets::Rgb6{c.r, c.g, c.b}; }

const std::array<tables::Rgb6, 16>& level_palette(const GameState& s) {
    return tables::kLevelPaletteBank[tables::kLevelPaletteIndex[s.game.current_level]];
}

// The 16-colour 200-line modes' BIOS default DAC entry (the CGA-compatible set: bit 4 is the
// intensity of all three guns, colour 6 brown); recon c/vga_bios.c dac_cga.
assets::Rgb6 bios_cga_dac(unsigned i) {
    const unsigned hi = (i >> 4) & 1;
    assets::Rgb6 c;
    c.r = static_cast<u8>(((i >> 2) & 1) * 0x2A + hi * 0x15);
    c.g = static_cast<u8>(((i >> 1) & 1) * 0x2A + hi * 0x15);
    c.b = static_cast<u8>((i & 1) * 0x2A + hi * 0x15);
    if ((i & 0x17) == 0x06) c.g = 0x15;
    return c;
}

}  // namespace

namespace present_detail {

void start_cleared_image(PresentImage& img) {
    img.game = GameplayScene{};      // Cleared, every list empty, hud.reset()
    img.transition = Transition{};
}

void reframe_composing_image(Sim& g, int dx) {
    GameplayScene& gs = composing(g).game;
    gs.view_width = kViewWidth;
    // The reframed picture's lists were captured around the wide window: no coverage beyond the
    // new 320 window is claimed.
    gs.reach_x = 0;
    gs.reach_y = 0;
    if (!gs.world_valid()) return;
    gs.camera_x += dx;
    for (SceneSprite& sp : gs.sprites)
        if (!sp.screen_space) sp.screen_x = static_cast<i16>(sp.screen_x - dx);
    for (SceneDot& d : gs.dots)
        if (d.kind != DotKind::Flake) d.x = static_cast<i16>(d.x - dx);
    if (dx != 0)
        for (TilePaint& p : gs.paints) p = TilePaint{};
    // The frozen picture is now the 320 window: the sprites of the wide picture that lie wholly
    // outside it cannot be seen and leave the record (own rule: the Scene of a 320 picture holds
    // no sprite outside it, as the original's sprite pass guarantees). The dots keep their place
    // in the draw order (before_sprite counts the kept sprites).
    std::array<u16, kMaxSceneSprites + 1> kept_before{};
    std::size_t kept = 0;
    for (std::size_t i = 0; i < gs.sprites.size(); ++i) {
        kept_before[i] = static_cast<u16>(kept);
        const SceneSprite& sp = gs.sprites[i];
        // Margin sprites leave too: the frozen picture claims no reach (reach_x, reach_y = 0).
        bool visible = !sp.margin_only;
        if (visible && !sp.screen_space && sp.frame < tables::kFrameMetrics.size()) {
            const tables::FrameMetrics& m = tables::kFrameMetrics[sp.frame];
            visible = sp.screen_x < static_cast<int>(kViewWidth) && sp.screen_x + m.width > 0;
        }
        if (visible) gs.sprites[kept++] = sp;
    }
    kept_before[gs.sprites.size()] = static_cast<u16>(kept);
    std::size_t kept_dots = 0;
    for (std::size_t i = 0; i < gs.dots.size(); ++i) {
        SceneDot d = gs.dots[i];
        if (d.margin_only) continue;
        d.before_sprite = kept_before[std::min<std::size_t>(d.before_sprite, gs.sprites.size())];
        gs.dots[kept_dots++] = d;
    }
    gs.dots.count = kept_dots;
    gs.sprites.count = kept;
}

}  // namespace present_detail

void publish_gameplay_scene(Sim& g) {
    const GameState& s = g.st;
    Scene& sc = g.out.scene;
    ++g.out.scene_serial;
    sc.kind = SceneKind::Gameplay;
    sc.sim_frame = s.present.sim_frame;
    sc.sim_step = s.present.sim_step;
    // The level whose assets the images were drawn with: CurrentLevel moves ahead of it before
    // the exit, warp and warp-return sequences still show the old level (UpdateLevelState sets
    // it before the wipe / exit frames).
    sc.level = s.level.loaded_level < kLevelCount ? s.level.loaded_level : s.game.current_level;
    sc.level_epoch = s.present.level_epoch;
    sc.blank = s.frontend.video_disabled;
    sc.palette = s.video.dac;
    const PresentImage& img = shown(g);
    sc.transition = img.transition;
    sc.game = img.game;
}

// FlipDisplayPage (cs:4509): DisplayPage and DrawPage swap; the shown record is published.
void flip_display_page(Sim& g) {
    g.st.present.composing = static_cast<u8>(g.st.present.composing ^ 1u);
    publish_gameplay_scene(g);
}

// ClearDrawPage (cs:520C).
void clear_draw_page(Sim& g) { start_cleared_image(composing(g)); }

// ClearDisplayPage (cs:314A).
void clear_display_page(Sim& g) { start_cleared_image(shown(g)); }

// SetLevelPalette (cs:0BA0).
void set_level_palette(Sim& g) {
    const auto& block = level_palette(g.st);
    for (std::size_t i = 0; i < 16; ++i) g.st.video.dac[i] = to_dac(block[i]);
    g.out.palette_cut = true;
}

// SetDacBlock0To15IfFlag (cs:0BDC).
void set_dac_block_0_to_15_if_flag(Sim& g, const std::array<tables::Rgb6, 16>& block) {
    // OptionVByte is 5 after CheckVgaAdapter found the VGA of the reference configuration.
    for (std::size_t i = 0; i < 16; ++i) g.st.video.dac[i] = to_dac(block[i]);
    g.out.palette_cut = true;
}

// SetLevelVideoMode (cs:447D).
void set_level_video_mode(Sim& g) {
    GameState& s = g.st;
    PresentState& ps = s.present;
    // bios_set_mode(0Dh): default DAC, display memory cleared, attribute PAS set (video on),
    // attribute registers reset (pel pan 0).
    for (unsigned i = 0; i < s.video.dac.size(); ++i) s.video.dac[i] = i < 64 ? bios_cga_dac(i) : assets::Rgb6{};
    g.out.palette_cut = true;
    for (PresentImage& img : ps.images) start_cleared_image(img);
    s.frontend.video_disabled = false;
    s.frontend.pel_pan = 0;
    // DisplayPage = 0, DrawPage = 2000h.
    ps.composing = 1;
    // bios_set_palette(OVERSCAN_TABLE): identity attribute registers, overscan 0 (machine).
    set_level_palette(g);
}

// StepPaletteFade (cs:6772, player.c).
void step_palette_fade(Sim& g) {
    GameState& s = g.st;
    PerLifeBlock& pl = s.per_life;
    if ((pl.fade_out_active | pl.fade_in_active) == 0) return;
    pl.palette_fade_step = b8(pl.palette_fade_step + 1);
    const auto& level = level_palette(s);
    const auto& dark = tables::kDarkPalette;
    const bool in = pl.fade_in_active != 0;
    auto component = [](const std::array<tables::Rgb6, 16>& p, unsigned k) {
        const tables::Rgb6& c = p[k / 3];
        return k % 3 == 0 ? c.r : k % 3 == 1 ? c.g : c.b;
    };
    const u8 step = pl.palette_fade_step;
    // Component k after `st` steps of this fade (st = 0: the fade's source palette).
    auto value = [&](unsigned k, u8 st, bool& moving) {
        const u8 src = component(in ? dark : level, k);
        const u8 tgt = component(in ? level : dark, k);
        const u8 dl = st;
        u8 dh = st;
        u8 al = b8(src - tgt);
        if (al & 0x80) {
            al = neg8(al);
            dh = neg8(dh);
        }
        if (al > dl) {
            moving = true;
            return b8(src - dh);
        }
        return tgt;
    };
    // Presentation: this step continues the fade when the DAC held the previous step's state
    // (the state before the first step is the fade's source palette). A fade requested while the
    // DAC holds something else (the level palette under a fade-in's dark source) starts with a
    // jump, which is a cut.
    for (unsigned k = 0; k < 0x30; ++k) {
        bool unused = false;
        const assets::Rgb6& d = s.video.dac[k / 3];
        if ((k % 3 == 0 ? d.r : k % 3 == 1 ? d.g : d.b) != value(k, b8(step - 1), unused)) {
            g.out.palette_cut = true;
            break;
        }
    }
    unsigned bp = 0;
    for (unsigned k = 0; k < 0x30; ++k) {
        bool moving = false;
        const u8 out = value(k, step, moving);
        if (moving) ++bp;
        assets::Rgb6& d = s.video.dac[k / 3];
        if (k % 3 == 0) d.r = out;
        else if (k % 3 == 1) d.g = out;
        else d.b = out;
    }
    if (bp == 0) {
        pl.fade_out_active = 0;
        pl.fade_in_active = 0;
    }
}

// ---- Scene bookkeeping ------------------------------------------------------------------------

void note_camera_cut(Sim& g, CameraCut cut) {
    for (CameraCut& c : g.st.present.pending_cut)
        if (static_cast<u8>(cut) > static_cast<u8>(c)) c = cut;
}

void note_level_loaded(Sim& g) {
    PresentState& ps = g.st.present;
    ++ps.level_epoch;
    ps.map_snapshot.reset();
    ps.map_row_marked.fill(false);
    ps.ring.fill(TilePaint{});
    note_camera_cut(g, CameraCut::Level);
}

void note_main_frame(Sim& g) { ++g.st.present.sim_frame; }

void record_iris_start(Sim& g, i16 centre_x, i16 centre_y, u16 bottom_row) {
    // The frozen picture of the iris: its lists stay those of the last pass, but the later passes
    // (iris_sprites) do not renew them, so it claims no coverage beyond the window.
    composing(g).game.reach_x = 0;
    composing(g).game.reach_y = 0;
    shown(g) = composing(g);
    Transition t;
    t.kind = TransitionKind::Iris;
    t.phase = TransitionPhase::Closing;
    t.step = 0;
    t.steps = 48;
    t.centre_x = centre_x;
    t.centre_y = centre_y;
    t.radius = 0xE6;
    t.iris_bottom_row = bottom_row;
    for (PresentImage& img : g.st.present.images) img.transition = t;
    publish_gameplay_scene(g);
}

void record_iris_frame(Sim& g, u16 radius, u16 stale_row, u16 step) {
    Transition& t = composing(g).transition;
    if (t.kind != TransitionKind::Iris) unreachable_quirk("record_iris_frame without record_iris_start");
    IrisPass p;
    p.radius = radius;
    p.stale_row = stale_row;
    push_or_trap(t.iris_passes, p, "RunIrisClose: more iris passes than Scene capacity");
    t.radius = s16(radius);
    t.step = step;
}

void record_staggered_blocks_step(Sim& g, u16 step) {
    Transition& t = shown(g).transition;
    if (t.kind == TransitionKind::StaggeredBlocks) {
        t.step = std::max(t.step, step);
    } else {
        t = Transition{};
        t.kind = TransitionKind::StaggeredBlocks;
        t.step = step;
    }
    t.phase = TransitionPhase::Closing;
    t.steps = 9;
    publish_gameplay_scene(g);
}

void record_column_reveal_step(Sim& g, u16 step) {
    PresentImage& dst = shown(g);
    const PresentImage& src = composing(g);
    HudStrip hud = dst.game.hud;
    dst.game = src.game;
    dst.game.hud = hud;
    dst.transition = Transition{};
    dst.transition.kind = TransitionKind::ColumnReveal;
    dst.transition.phase = TransitionPhase::Opening;
    dst.transition.step = step;
    dst.transition.steps = 10;
    publish_gameplay_scene(g);
}

}  // namespace pre2
