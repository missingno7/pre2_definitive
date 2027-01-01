// The enhanced presenter (render/presenter.hpp) against the faithful renderer, on scenes
// published by a real Game: the start-up screens, and scripted play on levels 0 and 6 (into the
// level, running right with jumps, F1 for the death wipe and the respawn reveal).
//
//   (a) every enhancement off, width 320: every push renders exactly to_xrgb(render_faithful);
//   (b) interpolation on: at the first display time of an ordinary world view (alpha 0) the
//       picture is that view's complete faithful picture; interpolate() at alpha 0 / 1 returns
//       the complete endpoint views (no position overrides, endpoint camera);
//   (c) width 640, anchored HUD: each HUD field equals its 320 pixels moved as one piece, and
//       the gap columns show the plain frame pattern;
//   (d) every enhancement on (468 wide): rendering the same time twice gives the same picture,
//       and a presenter fed the same pushes that renders only every seventh time gives the same
//       picture too (the picture depends on the history, not on the renders).
// Plus synthetic checks of the region windows (fixed rooms are centred with black sides).
//
// Usage: pre2-presenter-test [game-data-folder]   (default: $PRE2_GAME_DATA). Exit 0 = pass,
// 1 = failure, 2 = no data.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "assets/source.hpp"
#include "assets/store.hpp"
#include "core/keys.hpp"
#include "core/logical_time.hpp"
#include "render/faithful.hpp"
#include "render/motion.hpp"
#include "render/presenter.hpp"
#include "render/regions.hpp"
#include "runtime/game.hpp"

namespace {

using namespace pre2;

int failures = 0;
void fail(const char* what, double t) {
    if (++failures <= 20) std::printf("FAIL %s at t=%.4f s\n", what, t);
}

LogicalTime ms(std::int64_t v) { return LogicalDuration::from_ns(v * 1'000'000LL); }

struct Counts {
    long pushes = 0, faithful = 0, endpoints = 0, hud = 0, purity = 0, alpha = 0;
};

struct Pending {
    LogicalTime at;
    std::vector<u32> expect;
};

// One run: pushes every scene (at the next timer tick or retrace) into four presenters.
void run(const assets::AssetStore& store, const render::PresenterAssets& pa, std::optional<Game::DirectStart> start, LogicalTime end,
         Counts& c) {
    Game::Options options;
    options.direct_start = start;
    Game game(store, GameConfig{}, options);
    render::Presenter faithful_p(pa), interp_p(pa), hud_p(pa), smooth_p(pa), sparse_p(pa);
    render::PresenterSettings interp_s;
    interp_s.interpolation = true;
    render::PresenterSettings hud_s;
    hud_s.width = 640;
    render::PresenterSettings smooth_s;
    smooth_s.width = 468;
    smooth_s.interpolation = true;
    smooth_s.smooth_transitions = true;
    smooth_s.backdrop = render::BackdropPolicy::Mirror;

    render::IndexedFrame frame;
    std::vector<u32> expect;
    render::RgbFrame got, again;
    std::vector<Pending> pending;
    std::unique_ptr<Scene> previous_view;   // the last distinct ordinary world view (for interpolate())
    u32 view_frame = ~0u, view_step = ~0u, view_epoch = ~0u;

    const bool scripted = start.has_value();
    bool right = false, jump = false, f1 = false;
    const auto push = [&]() {
        const Scene& scene = game.scene();
        const LogicalTime now = game.now();
        const double secs = now.seconds();
        ++c.pushes;
        for (render::Presenter* p : {&faithful_p, &interp_p, &hud_p, &smooth_p, &sparse_p}) p->push(scene, now);
        const render::RenderAssets ra{pa.game, scene.level < pa.levels.size() ? &pa.levels[scene.level] : nullptr, pa.sprites};
        render::render_faithful(scene, ra, frame);
        expect.resize(frame.pixels.size());
        render::to_xrgb(frame, expect);

        // (a)
        faithful_p.render(now, render::PresenterSettings{}, got);
        ++c.faithful;
        if (got.width != frame.width || got.height != frame.height || got.xrgb != expect) fail("(a) faithful equality", secs);

        const bool ordinary = scene.kind == SceneKind::Gameplay && scene.game.world_valid() && scene.transition.kind == TransitionKind::None &&
                              !scene.blank;
        // (b) the first display of each distinct view, checked one presentation delay later.
        if (scene.kind == SceneKind::Gameplay &&
            (scene.sim_frame != view_frame || scene.sim_step != view_step || scene.level_epoch != view_epoch)) {
            view_frame = scene.sim_frame;
            view_step = scene.sim_step;
            view_epoch = scene.level_epoch;
            if (ordinary) {
                pending.push_back(Pending{now + render::kPresentationDelay, expect});
                if (previous_view && previous_view->level_epoch == scene.level_epoch) {
                    render::Pose pose;
                    render::interpolate(*previous_view, scene, 0, pose);
                    const bool a_ok = pose.view == previous_view.get() && pose.positions.empty() && pose.x == previous_view->game.camera_x &&
                                      pose.y == previous_view->game.camera_y;
                    render::interpolate(*previous_view, scene, 1, pose);
                    const bool b_ok = pose.view == &scene && pose.positions.empty() && pose.x == scene.game.camera_x && pose.y == scene.game.camera_y;
                    ++c.alpha;
                    if (!a_ok || !b_ok) fail("(b) interpolate endpoints", secs);
                }
                if (!previous_view) previous_view = std::make_unique<Scene>();
                *previous_view = scene;
            }
        }
        for (std::size_t i = 0; i < pending.size();) {
            if (pending[i].at <= now) {
                interp_p.render(pending[i].at, interp_s, got);
                ++c.endpoints;
                if (got.width != kScreenWidth || got.xrgb != pending[i].expect) fail("(b) alpha 0 endpoint", pending[i].at.seconds());
                pending.erase(pending.begin() + static_cast<std::ptrdiff_t>(i));
            } else {
                ++i;
            }
        }

        // (c)
        if (ordinary) {
            hud_p.render(now, hud_s, got);
            ++c.hud;
            const int w = 640;
            bool ok = got.width == w && got.height == kScreenHeight;
            const int offset[4] = {0, (w - 320) / 2, w - 320, w - 320};
            bool frame_art = false;
            for (const HudElement& e : scene.game.hud.elements) frame_art = frame_art || e.art == HudArt::Background;
            for (int y = kHudTop; y < kScreenHeight && ok; ++y) {
                for (int f = 0; f < 4 && ok; ++f)
                    for (int x = kHudFieldX[static_cast<std::size_t>(f)]; x < kHudFieldX[static_cast<std::size_t>(f + 1)]; ++x)
                        if (got.xrgb[static_cast<std::size_t>(y * w + x + offset[f])] != expect[static_cast<std::size_t>(y * 320 + x)]) ok = false;
                // Gap columns on the art rows: the plain bar (the strip's column 1).
                if (!frame_art || y >= kHudTop + kHudHeight - 1) continue;
                for (int x = 0; x < w && ok; ++x) {
                    bool covered = false;
                    for (int f = 0; f < 4; ++f)
                        covered = covered || (x - offset[f] >= kHudFieldX[static_cast<std::size_t>(f)] && x - offset[f] < kHudFieldX[static_cast<std::size_t>(f + 1)]);
                    if (!covered && got.xrgb[static_cast<std::size_t>(y * w + x)] != expect[static_cast<std::size_t>(y * 320 + 1)]) ok = false;
                }
            }
            if (!ok) fail("(c) anchored HUD fields at 640", secs);
        }

        // (d)
        smooth_p.render(now, smooth_s, got);
        smooth_p.render(now, smooth_s, again);
        ++c.purity;
        if (got.width != again.width || got.height != again.height || got.xrgb != again.xrgb) fail("(d) same time twice", secs);
        if (c.purity % 7 == 0) {
            sparse_p.render(now, smooth_s, again);
            if (got.width != again.width || got.height != again.height || got.xrgb != again.xrgb) fail("(d) sparse renders", secs);
        }
    };

    push();
    while (game.now() < end) {
        const LogicalTime now = game.now();
        if (scripted) {
            const double s = now.seconds();
            const bool want_right = s >= 11.5 && s < 23.0;
            if (want_right != right) {
                game.key_event(Key::Right, want_right);
                right = want_right;
                push();
            }
            const bool want_jump = right && static_cast<long>((s - 11.5) / 0.9) > 0 && (s - 11.5) - 0.9 * static_cast<long>((s - 11.5) / 0.9) < 0.35;
            if (want_jump != jump) {
                game.key_event(Key::Up, want_jump);
                jump = want_jump;
                push();
            }
            const bool want_f1 = s >= 24.0 && s < 24.15;
            if (want_f1 != f1) {
                game.key_event(Key::F1, want_f1);
                f1 = want_f1;
                push();
            }
        }
        const Scheduler& sc = game.scheduler();
        const LogicalTime next = sc.next_timer_tick < sc.next_retrace ? sc.next_timer_tick : sc.next_retrace;
        game.advance(next - game.now());
        game.take_audio();
        push();
    }
}

// Reuse the same layers across changes of level, width, policy and HUD.
// The standalone path samples the source backdrop directly for wide views.
void prepared_layers(const render::PresenterAssets& pa) {
    render::GameplayLayers layers;
    render::IndexedFrame expected, actual;
    Scene scene;
    scene.kind = SceneKind::Gameplay;
    auto& g = scene.game;
    g.surface = Surface::World;
    g.camera_y = g.fine_scroll = 5;
    g.hud.draw(HudArt::Background, 0, 0, 0);
    for (int r = 0; r < kPaintRows; ++r) {
        for (int c = 0; c < kPaintColumns; ++c) {
            auto& p = g.paints[static_cast<std::size_t>(r * kPaintColumns + c)];
            p = {true, 0, 1, static_cast<i16>(16 * c), static_cast<i16>(16 * r - 5)};
        }
    }
    g.paints[3] = {true, 1, 2, -96, 14};   // saved patch beyond the left margin
    g.paints[9] = {true, 0, 1, 48, -3};
    render::GameplayRenderOptions o;
    o.camera_set = true;
    o.camera_y = 3.25;
    for (int level : {0, 3, 0}) {
        const render::RenderAssets ra{pa.game, &pa.levels[static_cast<std::size_t>(level)], pa.sprites};
        for (int width : {384, 640, 384}) {
            o.width = width;
            o.camera_x = 2.75;
            for (auto policy : {render::BackdropPolicy::Black, render::BackdropPolicy::Mirror, render::BackdropPolicy::Stretch}) {
                o.backdrop = policy;
                for (int step = 0; step < 3; ++step) {
                    g.shake_rows = static_cast<i16>(step * 3);
                    o.hud = step == 2 ? render::HudLayout::None : render::HudLayout::Anchored;
                    render::render_gameplay(scene, ra, o, expected);
                    render::render_gameplay(scene, ra, o, actual, &layers);
                    if (actual.pixels != expected.pixels) fail("prepared backdrop and HUD", level);
                }
            }
        }
    }
}

// Region windows on synthetic scenes (no game data needed for the decisions themselves).
void regions() {
    Scene s;
    s.kind = SceneKind::Gameplay;
    s.level = 0;
    s.game.surface = Surface::World;
    // A locked cave of level 0 (record 21E4 -> camera 00DC, gate 1): a fixed 320 room.
    s.game.room = 1;
    s.game.locked_arrival = true;
    s.game.camera_x = 0xDC * 16;
    s.game.camera_y = 0;
    const render::PresentWindow w = render::present_window(s, s.game.camera_x - 74, 0, 468, kViewHeight);
    if (!w.region.fixed_screen || w.region.id != 18 || w.x != s.game.camera_x - 74.0 || w.visible.x0 != s.game.camera_x ||
        w.visible.x1 != s.game.camera_x + 320)
        fail("regions: locked cave centred", 0);
    // The ordinary main region: a wide window rests at the left edge.
    s.game.room = 0;
    s.game.locked_arrival = false;
    s.game.camera_x = 0;
    s.game.camera_y = 32;
    s.game.camera_limit_column = 236;
    const render::PresentWindow m = render::present_window(s, -74, 32, 468, kViewHeight);
    if (m.region.fixed_screen || m.x != 0 || m.visible.x0 != 0 || m.visible.x1 != 468) fail("regions: main region edge", 0);
    // The unsmoothed 320 endpoint keeps its aperture even outside the region.
    s.game.camera_y = 49 * 16;
    const render::PresentWindow p = render::present_window(s, 0, s.game.camera_y, 320, kViewHeight);
    if (p.y != s.game.camera_y || p.visible.y0 != s.game.camera_y) fail("regions: 320 parity", 0);
    // Level 9 (20 columns): centred with black sides at 468.
    s.level = 9;
    s.game.camera_y = 0;
    const render::PresentWindow n = render::present_window(s, -74, 0, 468, kViewHeight);
    if (n.x != -74 || n.visible.x0 != 0 || n.visible.x1 != 320) fail("regions: level 9 centred", 0);
}

void motion_semantics() {
    Scene a, b, live;
    a.kind = b.kind = SceneKind::Gameplay;
    a.level_epoch = b.level_epoch = 1;
    a.game.camera_x = 20;
    b.game.camera_x = 80;
    SceneSprite actor;
    actor.slot = 1;
    actor.id = sprite_id(1, 1);
    actor.gen = 1;
    actor.world_x = 64;
    actor.world_y = 32;
    actor.frame = 10;
    a.game.sprites.push_back(actor);
    b.game.sprites.push_back(actor);
    b.game.sprites[0].frame = 11;

    render::Pose pose;
    render::interpolate(a, b, 0, pose);
    if (pose.view != &a || pose.x != a.game.camera_x) fail("motion: alpha zero endpoint", 0);

    render::approach(a, b, 0.5, live, pose);
    if (pose.view != &live || live.game.sprites[0].frame != 11 || pose.positions.size() != 1 ||
        pose.positions[0].x != actor.world_x)
        fail("motion: stationary player adopts predicted cel", 0.5);

    b.game.camera_cut = CameraCut::Room;
    render::interpolate(a, b, 0, pose);
    if (pose.view != &a || pose.x != a.game.camera_x) fail("motion: cut alpha zero keeps old view camera", 0);
}

}  // namespace

int main(int argc, char** argv) {
    regions();
    motion_semantics();
    const char* env = std::getenv("PRE2_GAME_DATA");
    const std::string dir = argc > 1 ? argv[1] : env ? env : "";
    if (dir.empty() || !std::filesystem::exists(dir)) {
        std::printf("no game data (pass a folder or set PRE2_GAME_DATA)\n");
        return failures ? 1 : 2;
    }
    assets::FolderSource source(dir);
    assets::AssetStore store(source);
    std::vector<assets::LevelAssets> levels;
    for (int i = 0; i < 16; ++i) levels.push_back(store.load_level(i));
    const render::SpriteSource sprites(store.assets().sprites);
    const render::PresenterAssets pa{&store.assets(), levels, &sprites};
    prepared_layers(pa);

    Counts c;
    run(store, pa, std::nullopt, ms(30'000), c);
    run(store, pa, Game::DirectStart{0, false}, ms(33'000), c);
    run(store, pa, Game::DirectStart{6, false}, ms(33'000), c);
    std::printf("%ld pushes: %ld faithful, %ld alpha-0 endpoints, %ld interpolate() pairs, %ld HUD layouts, %ld purity checks\n", c.pushes,
                c.faithful, c.endpoints, c.alpha, c.hud, c.purity);
    std::printf(failures ? "FAILED (%d)\n" : "ok\n", failures);
    return failures ? 1 : 0;
}
