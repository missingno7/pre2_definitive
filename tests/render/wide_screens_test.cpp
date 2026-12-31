// Presentation checks on scenes published by a real Game:
//
//   (a) Scroll screens drawn wide (render/screens.hpp render_scroll_wide), at 356, 428 and 640
//       columns, for every published picture of the MODE screen and the world map:
//        - the original window's 312 columns are exactly the original picture's;
//        - consecutive world-map pictures are exact translations of each other, so what the
//          wide picture shows beyond the window is what the scroll brings into the window;
//        - the MODE window's background is the MOTIF pattern that the wide picture continues
//          beyond the window (but for the few stale bytes the original leaves in the window);
//        - with smooth transitions the presenter shows a picture between two scroll steps that
//          differs from both of them.
//   (b) The player's overlay (render slot 0: the swung weapon, in flying mode the upper part of
//       the pose) keeps its sprite identity while it is shown in consecutive sprite passes, in
//       an attack and in flying mode (the mode is switched on by a poke: reaching the glider by
//       scripted play is not practical).
//   (c) The cleared images of the exit sequence are interpolated: between two views in which a
//       sprite moved, the picture at the middle of the interval differs from both endpoints.
//   (d) The key that opens the ENTER CODE screen is not typed into the code
//       (GameConfig::load_outlasts_key).
//   (f) The world map begins black at every width, wherever the display start of the screen before
//       it was: the wide picture shows no strip of the map before it scrolls in.
//   (e) In random play on every level, on foot and flying, a wide window never hides half or more
//       of what the original's own 320x176 window shows (render/regions.hpp).
//
// Usage: pre2-wide-screens-test [game-data-folder [ppm-output-folder]]   (default:
// $PRE2_GAME_DATA). Exit 0 = pass, 1 = failure, 2 = no data. With an output folder a few
// pictures are written as PPM files for inspection.
#include <cstdio>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "assets/source.hpp"
#include "assets/store.hpp"
#include "core/keys.hpp"
#include "core/logical_time.hpp"
#include "render/faithful.hpp"
#include "render/presenter.hpp"
#include "render/regions.hpp"
#include "render/screens.hpp"
#include "runtime/game.hpp"
#include "scroll_visits.hpp"

namespace {

using namespace pre2;

int failures = 0;
void fail(const char* what, double t) {
    if (++failures <= 20) std::printf("FAIL %s at t=%.4f s\n", what, t);
}

LogicalTime ms(std::int64_t v) { return LogicalDuration::from_ns(v * 1'000'000LL); }
LogicalDuration half(LogicalDuration d) { return LogicalDuration::from_units((d.sec * kUnitsPerSecond + d.frac) / 2); }

std::string out_dir;
void write_ppm(const std::string& name, const render::RgbFrame& f) {
    if (out_dir.empty()) return;
    std::ofstream o(std::filesystem::path(out_dir) / (name + ".ppm"), std::ios::binary);
    o << "P6\n" << f.width << " " << f.height << "\n255\n";
    for (u32 p : f.xrgb) {
        const char rgb[3] = {static_cast<char>(p >> 16), static_cast<char>(p >> 8), static_cast<char>(p)};
        o.write(rgb, 3);
    }
}

void step(Game& game) {
    const Scheduler& sc = game.scheduler();
    const LogicalTime next = sc.next_timer_tick < sc.next_retrace ? sc.next_timer_tick : sc.next_retrace;
    game.advance(next - game.now());
    game.take_audio();
}

bool same_scroll_position(const Scene& a, const Scene& b) {
    return a.screen.scroll.x == b.screen.scroll.x && a.screen.scroll.y == b.screen.scroll.y;
}

// ---- (a) ------------------------------------------------------------------------------------------

struct ScrollCounts {
    long mode = 0, map = 0, windows = 0, translations = 0, smooth = 0, pattern = 0, off_pattern = 0;
    long off_rows[200] = {};
};

void scroll_screens(const assets::AssetStore& store, const render::PresenterAssets& pa, ScrollCounts& c) {
    Game::Options options;
    options.collect_scenes = true;
    GameConfig config;
    config.load_outlasts_key = true;   // as the program runs: the menu's key does not leave the MODE screen
    Game game(store, config, options);
    render::Presenter presenter(pa);
    render::RenderAssets ra;
    ra.game = pa.game;
    ra.sprites = pa.sprites;

    render::PresenterSettings smooth;
    smooth.smooth_transitions = true;
    smooth.width = 428;

    const int widths[3] = {356, 428, 640};
    render::IndexedFrame original, wide, layer, prev_layer[3];
    bool have_prev = false;
    Scene prev;
    LogicalTime prev_at{};
    bool space = false, shot_mode = false, shot_map = false;
    LogicalTime next_tap = ms(12'500), release{};
    render::RgbFrame a, mid, b;

    while (game.now() < ms(70'000) && game.scene().kind != SceneKind::Gameplay) {
        const LogicalTime now = game.now();
        // Space once the menu is up; on the MODE screen only after 150 of its pictures; never on
        // the world map (it would cut the scroll short).
        const bool on_ring = game.scene().kind == SceneKind::Screen && game.scene().screen.kind == ScreenKind::Scroll;
        const bool on_mode = on_ring && game.scene().screen.scroll.screen == ScrollScreen::ModeSelect;
        if (!space && now >= next_tap && !(on_mode && c.mode < 150) && !(on_ring && !on_mode)) {
            game.key_event(Key::Space, true);
            space = true;
            release = now + ms(150);
        }
        if (space && now >= release) {
            game.key_event(Key::Space, false);
            space = false;
            next_tap = now + ms(3000);
        }
        step(game);
        for (const ScenePublication& p : game.take_scenes()) {
            presenter.push(p.scene, p.at);
            const Scene& s = p.scene;
            const double secs = p.at.seconds();
            const bool ring = s.kind == SceneKind::Screen && s.screen.kind == ScreenKind::Scroll;
            if (!ring) {
                have_prev = false;
                continue;
            }
            const bool map = s.screen.scroll.screen == ScrollScreen::WorldMap;
            ++(map ? c.map : c.mode);
            const render::ScrollLayers layers = map ? render::ScrollLayers::All : render::ScrollLayers::Background;
            const bool pair = have_prev && prev.screen.scroll.screen == s.screen.scroll.screen && !same_scroll_position(prev, s);
            render::render_screen(s, ra, original);
            const int visible = kClassicScrollWidth;
            for (int wi = 0; wi < 3; ++wi) {
                const int w = widths[wi];
                if (!render::render_scroll_wide(s, ra, w, render::ScrollLayers::All, wide)) {
                    fail("(a) render_scroll_wide refused a scroll scene", secs);
                    continue;
                }
                const int ox = map ? w - visible : (w - visible) / 2;
                bool same = wide.width == w && wide.height == original.height;
                for (int y = 0; y < original.height && same; ++y)
                    for (int x = 0; x < visible && same; ++x) same = wide.at(ox + x, y) == original.at(x, y);
                ++c.windows;
                if (!same) fail(map ? "(a) world map window differs from the original" : "(a) MODE window differs from the original", secs);

                // Compare the shared area of consecutive map pictures.
                render::render_scroll_wide(s, ra, w, layers, layer);
                if (pair && map) {
                    const int dx = s.screen.scroll.x - prev.screen.scroll.x;
                    const int dy = s.screen.scroll.y - prev.screen.scroll.y;
                    const render::IndexedFrame& old = prev_layer[wi];
                    bool moved = true;
                    for (int y = 0; y < layer.height && moved; ++y)
                        for (int x = 0; x < w && moved; ++x) {
                            const int sx = x + dx, sy = y + dy;
                            if (sx >= 0 && sx < w && sy >= 0 && sy < layer.height) moved = old.at(sx, sy) == layer.at(x, y);
                        }
                    ++c.translations;
                    if (!moved) fail("(a) world map: not a translation of the previous picture", secs);
                }
                prev_layer[wi] = layer;
            }
            // MODE: the window's background is the MOTIF pattern the margins continue (the
            // original leaves a few stale bytes in the window, mostly in its last row).
            if (!map) {
                const assets::IndexedImage& motif = pa.game->motif.image;
                for (int y = 0; y < original.height; ++y)
                    for (int x = 0; x < visible; ++x) {
                        const u8 tile = motif.at(((s.screen.scroll.x + x) % kMotifPeriodX + kMotifPeriodX) % kMotifPeriodX, ((s.screen.scroll.y + y) % kMotifPeriodY + kMotifPeriodY) % kMotifPeriodY) & 3;
                        ++c.pattern;
                        if ((original.at(x, y) & 3) != tile) {
                            ++c.off_pattern;
                            ++c.off_rows[y];
                        }
                    }
            }
            // The presenter between two scroll steps.
            if (pair && p.at - prev_at <= render::kPresentationDelay) {
                const LogicalTime at_a = prev_at + render::kPresentationDelay;
                presenter.render(at_a, smooth, a);
                presenter.render(at_a + half(p.at - prev_at), smooth, mid);
                presenter.render(p.at + render::kPresentationDelay, smooth, b);
                if (mid.xrgb != a.xrgb && mid.xrgb != b.xrgb) ++c.smooth;
                if (!map && !shot_mode && c.mode > 100) {
                    write_ppm("mode_428", mid);
                    shot_mode = true;
                }
                if (map && !shot_map && c.map > 420) {
                    write_ppm("worldmap_428", mid);
                    shot_map = true;
                }
            }
            prev = s;
            prev_at = p.at;
            have_prev = true;
        }
    }
    if (c.mode < 150) fail("(a) the MODE screen was not reached", game.now().seconds());
    if (c.map < 300) fail("(a) the world map was not reached", game.now().seconds());
    if (c.smooth < 100) fail("(a) no smoothed scroll pictures", game.now().seconds());
}

// ---- (b) ------------------------------------------------------------------------------------------

struct OverlayCounts {
    long attack_pairs = 0, flying_pairs = 0;
};

const SceneSprite* overlay_of(const Scene& s) {
    if (s.kind != SceneKind::Gameplay || s.transition.kind != TransitionKind::None) return nullptr;
    for (const SceneSprite& sp : s.game.sprites)
        if (sp.slot == 0 && !sp.margin_only) return &sp;
    return nullptr;
}

void overlay_identity(const assets::AssetStore& store, bool flying, OverlayCounts& c) {
    struct Poke {
        Game* game = nullptr;
        bool flying = false;
    };
    auto poke = std::make_shared<Poke>();
    Game::Options options;
    options.collect_scenes = true;
    options.direct_start = Game::DirectStart{2, false};
    options.observer = [poke](const FlowEvent& e, const Game& g) {
        if (poke->game && poke->flying && e.kind == FlowEventKind::TickBegin && g.scene().kind == SceneKind::Gameplay)
            poke->game->debug_state().per_life.player.has_glider = true;
    };
    Game game(store, GameConfig{}, options);
    poke->game = &game;

    bool fire = false, right = false;
    bool have_prev = false;
    u32 prev_id = 0, prev_frame = 0, prev_step = 0;
    while (game.now() < ms(24'000)) {
        const LogicalTime now = game.now();
        const double s = now.seconds();
        poke->flying = flying && s >= 13.0;
        const bool want_right = s >= 12.0;
        if (want_right != right) {
            game.key_event(Key::Right, want_right);
            right = want_right;
        }
        // Attack: Space held 0.3 s of every 0.9 s.
        const bool want_fire = !flying && s >= 12.5 && (s - 12.5) - 0.9 * static_cast<long>((s - 12.5) / 0.9) < 0.3;
        if (want_fire != fire) {
            game.key_event(Key::Space, want_fire);
            fire = want_fire;
        }
        step(game);
        for (const ScenePublication& p : game.take_scenes()) {
            const Scene& sc = p.scene;
            if (sc.kind != SceneKind::Gameplay) {
                have_prev = false;
                continue;
            }
            if (have_prev && sc.sim_frame == prev_frame && sc.sim_step == prev_step) continue;   // the same view again
            const SceneSprite* o = overlay_of(sc);
            if (o && have_prev && sc.sim_step == prev_step + 1) {
                ++(flying ? c.flying_pairs : c.attack_pairs);
                if (o->id != prev_id) fail(flying ? "(b) flying overlay changed identity between passes" : "(b) attack overlay changed identity between passes", p.at.seconds());
            }
            have_prev = o != nullptr;
            if (o) prev_id = o->id;
            prev_frame = sc.sim_frame;
            prev_step = sc.sim_step;
        }
    }
    if (!flying && c.attack_pairs < 5) fail("(b) no attack overlay in consecutive passes", game.now().seconds());
    // (the poked mode shows its overlay for about twenty passes, while the player is in the air)
    if (flying && c.flying_pairs < 15) fail("(b) no flying overlay in consecutive passes", game.now().seconds());
}

// ---- (c) ------------------------------------------------------------------------------------------

long exit_interpolation(const assets::AssetStore& store, const render::PresenterAssets& pa) {
    struct Poke {
        Game* game = nullptr;
        bool exit = false;
    };
    auto poke = std::make_shared<Poke>();
    Game::Options options;
    options.collect_scenes = true;
    options.direct_start = Game::DirectStart{0, false};
    options.observer = [poke](const FlowEvent& e, const Game&) {
        // The state a reached level exit leaves (LevelEndMode = 1).
        if (poke->game && poke->exit && e.kind == FlowEventKind::TickBegin) {
            poke->game->debug_state().per_life.outcome.level_end = LevelEnd::Exit;
            poke->exit = false;
        }
    };
    Game game(store, GameConfig{}, options);
    poke->game = &game;
    render::Presenter presenter(pa);
    render::PresenterSettings interp;
    interp.interpolation = true;

    long between = 0;
    std::vector<IrisPass> iris;
    bool poked = false, have_prev = false, shot = false;
    Scene prev;
    LogicalTime prev_at{};
    render::RgbFrame a, mid, b;
    while (game.now() < ms(40'000)) {
        if (!poked && game.now() >= ms(14'000)) {
            poke->exit = true;
            poked = true;
        }
        step(game);
        for (const ScenePublication& p : game.take_scenes()) {
            presenter.push(p.scene, p.at);
            const Scene& s = p.scene;
            if (s.transition.kind == TransitionKind::Iris && !s.transition.iris_passes.empty()) {
                const auto& passes = s.transition.iris_passes;
                iris.push_back(passes[passes.size() - 1]);
                std::size_t sample = 0;
                for (std::size_t j = (iris.size() - 1) % 2; j < iris.size(); j += 2, ++sample) {
                    if (sample >= passes.size() || passes[sample].radius != iris[j].radius ||
                        passes[sample].stale_row != iris[j].stale_row)
                        fail("(c) iris mask missed an alternate-frame cut", p.at.seconds());
                }
                if (passes.size() != sample) fail("(c) iris mask kept an extra cut", p.at.seconds());
            }
            const bool cleared = s.kind == SceneKind::Gameplay && s.game.surface == Surface::Cleared && s.transition.kind == TransitionKind::None;
            if (!cleared) {
                have_prev = false;
                continue;
            }
            if (have_prev && s.sim_frame == prev.sim_frame && s.sim_step == prev.sim_step) continue;
            // A sprite present in both views that moved by two pixels or more (half a step is then
            // a whole pixel at least).
            bool moved = false;
            if (have_prev)
                for (const SceneSprite& q : s.game.sprites)
                    for (const SceneSprite& o : prev.game.sprites)
                        moved = moved || (o.id == q.id && (std::abs(o.world_x - q.world_x) >= 2 || std::abs(o.world_y - q.world_y) >= 2));
            if (moved && p.at - prev_at <= render::kPresentationDelay) {
                const LogicalTime at_a = prev_at + render::kPresentationDelay;
                presenter.render(at_a, interp, a);
                presenter.render(at_a + half(p.at - prev_at), interp, mid);
                presenter.render(p.at + render::kPresentationDelay, interp, b);
                if (a.xrgb == b.xrgb) {
                    // the sprite that moved is not in the picture
                } else if (mid.xrgb != a.xrgb && mid.xrgb != b.xrgb) ++between;
                else fail("(c) an exit-sequence view pair with a moved sprite is not interpolated", p.at.seconds());
                if (!shot && between == 40) {
                    write_ppm("exit_mid_320", mid);
                    shot = true;
                }
            }
            prev = s;
            prev_at = p.at;
            have_prev = true;
        }
    }
    if (between < 20) fail("(c) no interpolated exit-sequence pictures", game.now().seconds());
    if (iris.size() != 48) fail("(c) wrong number of iris pictures", game.now().seconds());
    return between;
}

// ---- (d) ------------------------------------------------------------------------------------------

// "2" on the title opens ENTER CODE; with GameConfig::load_outlasts_key that key press is not the
// screen's first typed digit, and a "2" pressed on the screen is.
void code_screen_key(const assets::AssetStore& store) {
    Game::Options options;
    options.collect_scenes = true;
    GameConfig config;
    config.load_outlasts_key = true;
    Game game(store, config, options);
    auto on_code = [&] {
        const Scene& s = game.scene();
        return s.kind == SceneKind::Screen && s.screen.kind == ScreenKind::Scroll && s.screen.scroll.screen == ScrollScreen::CodeEntry;
    };
    auto box0 = [&] { return static_cast<char>(game.scene().screen.scroll.code_box[0]); };
    // "2" once a second until the menu takes it.
    LogicalTime next_tap = ms(2'000);
    while (game.now() < ms(40'000) && !on_code()) {
        if (game.now() >= next_tap) {
            game.key_event(Key::N2, true);
            for (int i = 0; i < 12 && !on_code(); ++i) step(game);   // held about 150 ms
            if (!on_code()) game.key_event(Key::N2, false);
            next_tap = game.now() + ms(1'000);
        }
        if (!on_code()) step(game);
    }
    if (!on_code()) {
        fail("(d) the ENTER CODE screen was not reached", game.now().seconds());
        return;
    }
    // Still held for a while, then released: nothing typed.
    for (int i = 0; i < 20; ++i) step(game);
    game.key_event(Key::N2, false);
    for (int i = 0; i < 60; ++i) step(game);
    if (!on_code() || box0() != '[') fail("(d) the key that opened ENTER CODE was typed into the code", game.now().seconds());
    // A fresh press is typed.
    game.key_event(Key::N2, true);
    for (int i = 0; i < 12; ++i) step(game);
    game.key_event(Key::N2, false);
    for (int i = 0; i < 12; ++i) step(game);
    if (!on_code() || box0() != '2') fail("(d) a digit pressed on ENTER CODE was not typed", game.now().seconds());
}

// ---- (f) ------------------------------------------------------------------------------------------

// Starting the map discards the previous screen's scroll position.
void map_begins_black(const assets::AssetStore& store, const render::PresenterAssets& pa, int previous_x) {
    Game::Options options;
    options.collect_scenes = true;
    options.direct_start = Game::DirectStart{1, false};
    Game game(store, GameConfig{}, options);
    game.debug_state().frontend.map_scroll_x = previous_x;
    game.debug_state().frontend.display.scroll.x = previous_x;
    render::RenderAssets ra;
    ra.game = pa.game;
    ra.sprites = pa.sprites;
    render::IndexedFrame wide;
    int seen = 0;
    while (game.now() < ms(20'000) && seen < 4) {
        step(game);
        for (const ScenePublication& p : game.take_scenes()) {
            const Scene& s = p.scene;
            if (s.kind != SceneKind::Screen || s.screen.kind != ScreenKind::Scroll || s.screen.scroll.screen != ScrollScreen::WorldMap || seen >= 4) continue;
            ++seen;
            for (const int w : {356, 428, 640}) {
                if (!render::render_scroll_wide(s, ra, w, render::ScrollLayers::All, wide)) continue;
                long lit = 0;
                for (int y = 0; y < wide.height; ++y)
                    for (int x = 0; x < w - 16; ++x) lit += wide.at(x, y) != 0;   // the map comes in at the right edge
                if (lit != 0) {
                    std::printf("  previous scroll %d, picture %d, width %d: %ld pixels of the map\n", previous_x, seen, w, lit);
                    fail("(f) the world map does not begin black", p.at.seconds());
                }
            }
        }
    }
    if (seen < 4) fail("(f) the world map was not reached", game.now().seconds());
}

// ---- (e) ------------------------------------------------------------------------------------------

// Random play on every level, on foot and in flying mode (poked): the wide window must show the
// part of the world the original's own 320x176 window shows. Counts the views where less than
// `need` of that window is inside the wide picture's visible world.
struct ApertureCounts {
    long views = 0, hidden = 0;
};

void aperture_visible(const assets::AssetStore& store, int level, bool flying, ApertureCounts& c) {
    struct Poke {
        Game* game = nullptr;
        bool on = false;
    };
    auto poke = std::make_shared<Poke>();
    Game::Options options;
    options.collect_scenes = true;
    options.direct_start = Game::DirectStart{static_cast<u8>(level), false};
    options.observer = [poke](const FlowEvent& e, const Game& g) {
        if (poke->game && poke->on && e.kind == FlowEventKind::TickBegin && g.scene().kind == SceneKind::Gameplay)
            poke->game->debug_state().per_life.player.has_glider = true;
    };
    Game game(store, GameConfig{}, options);
    poke->game = &game;
    const Key keys[5] = {Key::Left, Key::Right, Key::Up, Key::Down, Key::Space};
    bool down[5] = {};
    u32 rng = 0x1234567u + static_cast<u32>(level) * 977u + (flying ? 31u : 0u);
    LogicalTime next_change = ms(12'000);
    long reported = 0;
    while (game.now() < ms(72'000)) {
        poke->on = flying && game.now() >= ms(13'000);
        if (game.now() >= next_change) {
            rng = rng * 1664525u + 1013904223u;
            const unsigned k = (rng >> 24) % 5;
            // Right and Up are held more often than the others: the runs should travel.
            const bool want = ((rng >> 16) & 7) < (k == 1 || k == 2 ? 6u : 3u);
            if (down[k] != want) {
                game.key_event(keys[k], want);
                down[k] = want;
            }
            next_change = game.now() + ms(120);
        }
        step(game);
        for (const ScenePublication& p : game.take_scenes()) {
            const Scene& s = p.scene;
            if (s.kind != SceneKind::Gameplay || s.game.surface != Surface::World || s.transition.kind != TransitionKind::None || s.blank) continue;
            for (int w : {428, 560}) {
                const i32 ax = s.game.camera_x, ay = s.game.camera_y;
                const render::PresentWindow pw = render::present_window(s, ax - (w - 320) / 2.0, ay, w, kViewHeight);
                const i32 wx0 = static_cast<i32>(std::floor(pw.x)), wy0 = static_cast<i32>(std::floor(pw.y));
                const i32 x0 = std::max({ax, pw.visible.x0, wx0}), x1 = std::min({ax + 320, pw.visible.x1, wx0 + w});
                const i32 y0 = std::max({ay, pw.visible.y0, wy0}), y1 = std::min({ay + kViewHeight, pw.visible.y1, wy0 + kViewHeight});
                const long shown = (x1 > x0 && y1 > y0) ? static_cast<long>(x1 - x0) * (y1 - y0) : 0;
                ++c.views;
                if (shown * 2 < 320L * kViewHeight) {
                    ++c.hidden;
                    if (++reported <= 3)
                        std::printf("    level %d%s t=%.2f width %d: camera %d,%d region %u bounds %d..%d x %d..%d room %d flags %u shown %ld\n", level,
                                    flying ? " flying" : "", p.at.seconds(), w, ax, ay, pw.region.id, pw.region.bounds.x0, pw.region.bounds.x1,
                                    pw.region.bounds.y0, pw.region.bounds.y1, s.game.room ? 1 : 0, static_cast<unsigned>(s.game.level_flags.bits), shown);
                }
            }
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    const char* env = std::getenv("PRE2_GAME_DATA");
    const std::string dir = argc > 1 ? argv[1] : env ? env : "";
    if (dir.empty() || !std::filesystem::exists(dir)) {
        std::printf("no game data (pass a folder or set PRE2_GAME_DATA)\n");
        return 2;
    }
    if (argc > 2) out_dir = argv[2];
    assets::FolderSource source(dir);
    assets::AssetStore store(source);
    std::vector<assets::LevelAssets> levels;
    for (int i = 0; i < 16; ++i) levels.push_back(store.load_level(i));
    const render::SpriteSource sprites(store.assets().sprites);
    const render::PresenterAssets pa{&store.assets(), levels, &sprites};

    unsigned compared = 0;
    for (const Visit& visit : kVisits) {
        if (!compare_scroll_visit(store.assets(), visit)) ++failures;
        compared += visit.pictures;
    }
    std::printf("Frozen scroll visits: %u pictures\n", compared);
    ScrollCounts rc;
    scroll_screens(store, pa, rc);
    std::printf("(a) %ld MODE and %ld world-map pictures: %ld windows, %ld translations, %ld smoothed scroll pictures\n", rc.mode, rc.map,
                rc.windows, rc.translations, rc.smooth);
    std::printf("    MODE window pixels off the MOTIF pattern: %ld of %ld\n", rc.off_pattern, rc.pattern);
    for (int y = 0; y < 199; ++y)
        if (rc.off_rows[y]) fail("(a) the MODE window is off the MOTIF pattern above its last row", static_cast<double>(y));
    OverlayCounts oc;
    overlay_identity(store, false, oc);
    overlay_identity(store, true, oc);
    std::printf("(b) overlay kept its identity over %ld attack and %ld flying pass pairs\n", oc.attack_pairs, oc.flying_pairs);
    const long between = exit_interpolation(store, pa);
    std::printf("(c) %ld exit-sequence pictures between two views\n", between);
    for (const int x : {0, 64, 320, 640, -450}) map_begins_black(store, pa, x);
    std::printf("(f) the world map begins black after any screen\n");
    code_screen_key(store);
    std::printf("(d) the key that opens ENTER CODE is not typed into the code\n");
    ApertureCounts ac;
    for (int level = 0; level < 16; ++level)
        for (bool flying : {false, true}) aperture_visible(store, level, flying, ac);
    std::printf("(e) %ld wide views of random play: %ld hide half or more of the original's window\n", ac.views, ac.hidden);
    if (ac.hidden) fail("(e) wide views hide the original's window", 0.0);
    if (ac.views < 20000) fail("(e) too few gameplay views", 0.0);
    std::printf(failures ? "FAILED (%d)\n" : "ok\n", failures);
    return failures ? 1 : 0;
}
