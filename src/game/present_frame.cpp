// Scene publication, level colours and the closing and opening effects.
#include <algorithm>

#include "game/present.hpp"
#include "game/present_internal.hpp"
#include "game/tables/level.hpp"
#include "game/tables/palettes.hpp"
#include "game/tables/sprites.hpp"

namespace pre2 {

using namespace present_detail;

namespace {

constexpr i16 kIrisStartRadius = 230;   // RunIrisClose's first radius (IrisRadius)

assets::Rgb6 to_dac(const tables::Rgb6& c) { return assets::Rgb6{c.r, c.g, c.b}; }

const std::array<tables::Rgb6, 16>& level_palette(const GameState& s) {
    return tables::kLevelPaletteBank[tables::kLevelPaletteIndex[s.game.current_level]];
}

// The DAC the BIOS sets for the 16-colour 200-line modes: entries 0..63 are the CGA-compatible
// set (bits 2, 1, 0 = red, green, blue at 2/3 level, bit 4 = the 1/3 intensity of all three guns;
// colour 6 is brown: its green at the 1/3 level); recon c/vga_bios.c dac_cga.
constexpr u8 kCgaGunLevel = 42;
constexpr u8 kCgaIntensityLevel = 21;
constexpr unsigned kCgaDacEntries = 64;

assets::Rgb6 bios_cga_dac(unsigned i) {
    const unsigned intensity = ((i >> 4) & 1) * kCgaIntensityLevel;
    assets::Rgb6 c;
    c.r = static_cast<u8>(((i >> 2) & 1) * kCgaGunLevel + intensity);
    c.g = static_cast<u8>(((i >> 1) & 1) * kCgaGunLevel + intensity);
    c.b = static_cast<u8>((i & 1) * kCgaGunLevel + intensity);
    if ((i & 0x17) == 0x06) c.g = kCgaIntensityLevel;   // brown
    return c;
}

}  // namespace

namespace present_detail {

void reframe_scene(Sim& g, int offset_x) {
    GameplayScene& gs = g.st.present.frame;
    gs.view_width = kViewWidth;
    if (!gs.world_valid()) return;
    gs.camera_x += offset_x;
    for (SceneSprite& sp : gs.sprites)
        if (!sp.screen_space) sp.screen_x = static_cast<i16>(sp.screen_x - offset_x);
    for (SceneDot& d : gs.dots)
        if (d.kind != DotKind::Flake) d.x = static_cast<i16>(d.x - offset_x);
    if (offset_x != 0)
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
        // Margin sprites leave too: the frozen picture covers only the 320 window.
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

static void describe_frame(Sim& g) {
    g.out.scene.game = g.st.present.frame;
    g.out.scene.transition = g.st.present.iris;
}

static void describe_gameplay(Sim& g) {
    const GameState& s = g.st;
    Scene& scene = g.out.scene;
    scene.sim_frame = s.present.sim_frame;
    scene.sim_step = s.present.sim_step;
    scene.level = s.level.loaded_level < kLevelCount ? s.level.loaded_level : s.game.current_level;
    scene.level_epoch = s.present.level_epoch;
}

void publish_gameplay_scene(Sim& g) {
    g.st.active_surface = SceneKind::Gameplay;
    describe_gameplay(g);
    Scene& scene = g.out.scene;
    ++g.out.scene_serial;
    scene.kind = g.st.active_surface;
    scene.blank = g.st.video.display_blanked;
    scene.palette = g.st.video.dac;
}

void publish_frame(Sim& g) {
    describe_frame(g);
    publish_gameplay_scene(g);
    PresentState& present = g.st.present;
    present.view_cut = present.following_view_cut;
    present.following_view_cut = CameraCut::None;
}

void reset_frame(Sim& g) {
    g.st.present.frame = GameplayScene{};
    g.st.present.iris = Transition{};
    g.st.present.iris_history.clear();
}

void clear_gameplay_picture(Sim& g) {
    g.out.scene.game = GameplayScene{};
    g.out.scene.transition = Transition{};
}

void describe_sprite_screen(Sim& g) {
    describe_frame(g);
    describe_gameplay(g);
}

// Original: SetLevelPalette. Colours 0..15 from the level's palette.
void set_level_palette(Sim& g) { set_dac_block_0_15(g, level_palette(g.st)); }

void set_dac_block_0_15(Sim& g, const std::array<tables::Rgb6, 16>& block) {
    for (std::size_t i = 0; i < block.size(); ++i) g.st.video.dac[i] = to_dac(block[i]);
    g.out.palette_cut = true;
}

// Reset the scene and restore the level colours.
void reset_level_picture(Sim& g) {
    GameState& s = g.st;
    for (unsigned i = 0; i < s.video.dac.size(); ++i) s.video.dac[i] = i < kCgaDacEntries ? bios_cga_dac(i) : assets::Rgb6{};
    g.out.palette_cut = true;
    reset_frame(g);
    clear_gameplay_picture(g);
    s.video.display_blanked = false;
    set_level_palette(g);
}

// ---- Scene bookkeeping ------------------------------------------------------------------------

void note_camera_cut(Sim& g, CameraCut cut) {
    PresentState& present = g.st.present;
    present.view_cut = std::max(present.view_cut, cut);
    present.following_view_cut = std::max(present.following_view_cut, cut);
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
    PresentState& present = g.st.present;
    present.iris_history.clear();
    Transition& iris = present.iris;
    iris = Transition{};
    iris.kind = TransitionKind::Iris;
    iris.phase = TransitionPhase::Closing;
    iris.steps = 48;
    iris.centre_x = centre_x;
    iris.centre_y = centre_y;
    iris.radius = kIrisStartRadius;
    iris.iris_bottom_row = bottom_row;
    describe_frame(g);
    publish_gameplay_scene(g);
}

void record_iris_frame(Sim& g, u16 radius, u16 stale_row, u16 step) {
    PresentState& present = g.st.present;
    Transition& iris = present.iris;
    if (iris.kind != TransitionKind::Iris) unreachable_quirk("iris cut outside the closing sequence");
    push_or_trap(present.iris_history, IrisPass{radius, stale_row}, "iris: too many passes");
    iris.iris_passes.clear();
    // The mask keeps the cuts from every second picture. The sprites are drawn afresh.
    const std::size_t parity = (present.iris_history.size() - 1) % 2;
    for (std::size_t i = parity; i < present.iris_history.size(); i += 2)
        iris.iris_passes.push_back(present.iris_history[i]);
    iris.radius = static_cast<i16>(radius);
    iris.step = step;
}

void record_staggered_blocks_step(Sim& g, u16 step) {
    Transition& t = g.out.scene.transition;
    if (t.kind == TransitionKind::StaggeredBlocks) {
        t.step = std::max(t.step, step);
    } else {
        t = Transition{};
        t.kind = TransitionKind::StaggeredBlocks;
        t.step = step;
    }
    t.phase = TransitionPhase::Closing;
    t.steps = kClosingBandSteps;
    publish_gameplay_scene(g);
}

void record_column_reveal_step(Sim& g, u16 step) {
    Scene& scene = g.out.scene;
    const HudStrip hud = scene.game.hud;
    scene.game = g.st.present.frame;
    scene.game.hud = hud;
    scene.transition = Transition{};
    scene.transition.kind = TransitionKind::ColumnReveal;
    scene.transition.phase = TransitionPhase::Opening;
    scene.transition.step = step;
    scene.transition.steps = kColumnRevealSteps;
    publish_gameplay_scene(g);
}

}  // namespace pre2
