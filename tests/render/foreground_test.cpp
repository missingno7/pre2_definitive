// The foreground tiles (tile flag 40h, FRONT.SQZ graphics) of an interpolating presentation
// (render/faithful.hpp GameplayRenderOptions::interpolating): one rule in every picture, so the
// foreground over a sprite cannot flicker.
//
//   (a) informational: a front graphic's non-zero pixels against what the tile layer shows for the
//       same tile, for every foreground tile of all 16 levels. They are equal for most tiles but
//       not for all (listed): the foreground of a tile that no sprite is near must therefore not
//       be drawn, so the rule is the neighbourhood of the sprites, not every foreground tile;
//   (b) real play with interpolation on, one picture every 1/60 s (the classic simulation at 320
//       columns, the widescreen simulation with the modern camera at 468), on levels that have
//       foreground tiles: in every picture (alpha 0 and 1 included, sprites moving or not) the
//       DrawForegroundOverSprites neighbourhood of every sprite, at the place the picture gave
//       the sprite, shows its front graphics' non-zero pixels on top (a margin sprite's outside the
//       simulation's window). Counted: pictures, pictures with a moved sprite, cells, pixels, and
//       pixels under a sprite's box;
//   (c) on every published scene with recorded foreground requests, the picture with no sprite
//       positions of its own (alpha 0 or 1) equals the picture with every sprite at its record
//       position given explicitly (a picture in which all moved): the rule does not depend on
//       whether a sprite moved. Without the option these differ on some scenes (counted).
//
// Usage: pre2-foreground-test [game-data-folder]   (default: $PRE2_GAME_DATA). Exit 0 = pass,
// 1 = failure, 2 = no data.
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

#include "assets/source.hpp"
#include "assets/store.hpp"
#include "core/keys.hpp"
#include "core/logical_time.hpp"
#include "render/faithful.hpp"
#include "render/presenter.hpp"
#include "render/regions.hpp"
#include "runtime/game.hpp"

namespace {

using namespace pre2;

int failures = 0;
void fail(const std::string& what) {
    if (++failures <= 30) std::printf("FAIL %s\n", what.c_str());
}

constexpr u32 kBlack = 0xFF000000u;
u32 xrgb(assets::Rgb6 c) { return kBlack | static_cast<u32>(render::expand6(c.r)) << 16 | static_cast<u32>(render::expand6(c.g)) << 8 | render::expand6(c.b); }

int divfloor(int x, int d) { return x >= 0 ? x / d : -((-x + d - 1) / d); }

const assets::Tile16* front_graphic(const assets::GameAssets& game, const assets::LevelAssets& level, u8 tile) {
    const unsigned g = static_cast<unsigned>(level.file.tile_props.foreground_graphic[tile]) & 0x1FFu;
    return g < game.front_tiles.tiles.size() ? &game.front_tiles.tiles[g] : nullptr;
}

// (a)
void static_report(const assets::GameAssets& game, const std::vector<assets::LevelAssets>& levels) {
    long tiles = 0, differing = 0;
    for (std::size_t l = 0; l < levels.size(); ++l) {
        const assets::LevelAssets& lv = levels[l];
        for (unsigned t = 0; t < assets::kTileIdCount; ++t) {
            if (!(lv.file.tile_props.flags[t] & assets::kTileFlagForeground)) continue;
            const assets::Tile16* fg = front_graphic(game, lv, static_cast<u8>(t));
            if (!fg) continue;
            ++tiles;
            // The tile ids the layer shows for this map tile: itself, or its animation phases.
            std::array<unsigned, 3> shown{t, t, t};
            if (lv.tiles.anim_flag[t])
                for (std::size_t p = 0; p < 3; ++p) shown[p] = lv.tiles.anim_phase[p][t];
            int worst = 0;
            for (const unsigned s : shown) {
                const unsigned cls = lv.tiles.tile_class[s];
                int diff = 0;
                for (std::size_t i = 0; i < 256; ++i) {
                    const u8 f = fg->pixels[i];
                    if (!f) continue;
                    const u8 px = lv.tiles.graphic[s].pixels[i];
                    const bool layer_shows_pixel = cls == 0 || (cls >= 2 && px);
                    if (!layer_shows_pixel || px != f) ++diff;
                }
                worst = std::max(worst, diff);
            }
            if (worst) {
                ++differing;
                std::printf("  level %zu tile %u: %d front pixels differ from the tile layer\n", l, t, worst);
            }
        }
    }
    std::printf("(a) %ld foreground tiles of 16 levels, %ld with front pixels that differ from the tile layer\n", tiles, differing);
}

// What of a published view the check needs.
struct ViewInfo {
    std::shared_ptr<const MapSnapshot> map;
    std::size_t level = 0;
    std::array<assets::Rgb6, 256> palette{};
    bool usable = false;     // a world picture, not blank, no transition
    bool has_dots = false;   // points are ORed over the foreground
    bool foreground = false;
};

struct Totals {
    long pictures = 0, checked_pictures = 0, moved_pictures = 0, cells = 0, pixels = 0, under_sprite = 0;
    long same_checked = 0, rules_differ_without = 0;
};

// (b) one run.
void run_play(const assets::AssetStore& store, const render::PresenterAssets& pa, const char* name, int level, u16 sim_width, bool modern, int width,
              Totals& tot) {
    Game::Options options;
    options.direct_start = Game::DirectStart{static_cast<u8>(level), false};
    options.wide_simulation_width = sim_width;
    options.modern_camera = modern;
    Game game(store, GameConfig{}, options);
    render::Presenter presenter(pa);
    render::PresenterSettings settings;
    settings.interpolation = true;
    settings.width = width;
    const int ph = kViewHeight;

    using ViewKey = std::tuple<u32, u32, u32>;
    // Every distinct publication of a view (its map snapshot and palette may change between them).
    std::map<ViewKey, std::vector<ViewInfo>> views;
    std::vector<ViewKey> order;
    std::array<assets::Rgb6, 256> last_palette{};
    LogicalTime last_palette_change{};
    bool right = false, jump = false;
    const LogicalDuration step = LogicalDuration::from_ns(16'666'667LL);
    LogicalTime next_picture = LogicalDuration::from_ns(10'000'000'000LL);
    const LogicalTime end = LogicalDuration::from_ns(40'000'000'000LL);
    render::RgbFrame out;

    // The rule does not depend on whether a sprite has a position of its own in the picture: the
    // scene drawn with interpolating set and no positions (alpha 0 or 1) equals the scene drawn
    // with every sprite given its own record position explicitly (a picture in which they all
    // "moved"). Without the option the two differ where the recorded requests and the regenerated
    // neighbourhoods do not cover the same tiles (counted: the test is sensitive to it).
    render::GameplayRenderOptions same_options;
    same_options.width = width;
    same_options.hud = render::HudLayout::Anchored;
    std::vector<render::SpritePosition> own_positions;
    render::IndexedFrame plain_frame, own_frame;
    const auto same_rule = [&](const Scene& scene) {
        if (!scene.game.world_valid() || scene.blank || scene.transition.kind != TransitionKind::None || !scene.game.foreground_enabled ||
            scene.level >= pa.levels.size() || scene.game.foreground.size() == 0)
            return;
        const render::RenderAssets ra{pa.game, &pa.levels[scene.level], pa.sprites};
        own_positions.clear();
        for (const SceneSprite& sp : scene.game.sprites)
            if (!sp.screen_space) own_positions.push_back({sp.id, static_cast<double>(sp.world_x), static_cast<double>(sp.world_y)});
        for (const bool option : {true, false}) {
            same_options.interpolating = option;
            same_options.positions = {};
            render::render_gameplay(scene, ra, same_options, plain_frame);
            same_options.positions = own_positions;
            render::render_gameplay(scene, ra, same_options, own_frame);
            const bool equal = plain_frame.pixels == own_frame.pixels;
            if (option) {
                ++tot.same_checked;
                if (!equal) fail(std::string(name) + ": the foreground depends on whether sprites moved (sim frame " + std::to_string(scene.sim_frame) + ")");
            } else if (!equal) {
                ++tot.rules_differ_without;
            }
        }
    };

    const auto push = [&]() {
        const Scene& scene = game.scene();
        const LogicalTime now = game.now();
        presenter.push(scene, now);
        // The colours of a fade, or no picture at all (video output off), are not the front graphics'.
        if (scene.palette != last_palette || scene.blank) {
            last_palette = scene.palette;
            last_palette_change = now;
        }
        if (scene.kind != SceneKind::Gameplay) return;
        same_rule(scene);
        const ViewKey key{scene.sim_frame, scene.sim_step, scene.level_epoch};
        std::vector<ViewInfo>& list = views[key];
        const bool plain = scene.game.world_valid() && !scene.blank && scene.transition.kind == TransitionKind::None && scene.level < pa.levels.size();
        if (!list.empty() && list.back().map == scene.game.map && list.back().palette == scene.palette && list.back().usable == plain) return;
        if (list.empty()) order.push_back(key);
        ViewInfo v;
        v.map = scene.game.map;
        v.level = scene.level;
        v.palette = scene.palette;
        v.usable = plain;
        v.has_dots = !scene.game.dots.empty();
        v.foreground = scene.game.foreground_enabled;
        list.push_back(v);
        if (order.size() > 256) {
            views.erase(order.front());
            order.erase(order.begin());
        }
    };

    // One candidate publication of the shown view against the picture: empty when every pixel the
    // rule asks for is the front graphic's, else the first that is not.
    const auto evaluate = [&](const ViewInfo& v, const render::CameraDebug& d, LogicalTime at, Totals& t_out) -> std::string {
        const assets::LevelAssets& lv = pa.levels[v.level];
        const int last_column = render::backing_end_column(lv.info.id);
        // The cells the rule asks for: DrawForegroundOverSprites' neighbourhood of each sprite at
        // its place in this picture (a margin sprite's only outside the simulation's window).
        // value 1: required everywhere; 2: required outside the window only.
        std::map<std::pair<int, int>, int> required;
        bool moved = false;
        for (const render::CameraDebugSprite& s : d.sprites) {
            moved = moved || s.moved;
            if (s.screen_space) continue;
            const int ix = s.anchor_x + d.raster_x, iy = s.anchor_y + d.raster_y;
            const int col = divfloor(ix, 16), row = divfloor(iy, 16);
            for (int r = row - 3; r <= row - ((iy % 16) == 0 ? 1 : 0); ++r) {
                for (int c = col - 2; c <= col + 1; ++c) {
                    if (r < 0 || r >= v.map->rows || c < 0 || c >= last_column) continue;
                    int& q = required[{c, r}];
                    if (!s.margin) q = 1;
                    else if (!q) q = 2;
                }
            }
        }
        t_out.moved_pictures += moved ? 1 : 0;
        const int win_x0 = d.sim.x0 & ~15, win_x1 = win_x0 + (d.sim.x1 - d.sim.x0), win_y0 = d.sim.y0, win_y1 = d.sim.y1;
        for (const auto& [cell, how] : required) {
            const int c = cell.first, r = cell.second;
            const u8 t = v.map->at(c, r);
            if (!(lv.file.tile_props.flags[t] & assets::kTileFlagForeground)) continue;
            const assets::Tile16* fg = front_graphic(*pa.game, lv, t);
            if (!fg) continue;
            ++t_out.cells;
            for (int y = 0; y < 16; ++y) {
                for (int x = 0; x < 16; ++x) {
                    const u8 f = fg->pixels[static_cast<std::size_t>(y * 16 + x)];
                    const int wx = c * 16 + x, wy = r * 16 + y;
                    const int px = wx - d.raster_x, py = wy - d.raster_y;
                    if (!f || px < 0 || px >= out.width || py < 0 || py >= ph) continue;
                    if (wx < d.visible.x0 || wx >= d.visible.x1 || wy < d.visible.y0 || wy >= d.visible.y1) continue;
                    if (how == 2 && wx >= win_x0 && wx < win_x1 && wy >= win_y0 && wy < win_y1) continue;
                    ++t_out.pixels;
                    bool under = false;
                    for (const render::CameraDebugSprite& s : d.sprites)
                        under = under || (!s.screen_space && px >= s.x && px < s.x + s.w && py >= s.y && py < s.y + s.h);
                    t_out.under_sprite += under ? 1 : 0;
                    const u32 got = out.xrgb[static_cast<std::size_t>(py) * static_cast<std::size_t>(out.width) + static_cast<std::size_t>(px)];
                    // Points (snow, particles, fireflies) are ORed over the foreground afterwards.
                    const bool ok = got == xrgb(v.palette[f]) || (v.has_dots && (got == xrgb(v.palette[f | 15]) || got == xrgb(v.palette[f | 14])));
                    if (!ok) {
                        return std::string(name) + ": foreground pixel of tile " + std::to_string(t) + " at cell (" + std::to_string(c) + ", " +
                               std::to_string(r) + ") not on top at t=" + std::to_string(at.seconds()) + (under ? " (under a sprite)" : "") +
                               (moved ? " (moved)" : "");
                    }
                }
            }
        }
        return {};
    };

    const auto check_picture = [&](LogicalTime at) {
        presenter.render(at, settings, out);
        ++tot.pictures;
        const render::CameraDebug& d = presenter.camera_debug();
        if (!d.gameplay) return;
        const auto it = views.find(ViewKey{d.sim_frame, d.sim_step, d.level_epoch});
        if (it == views.end() || it->second.empty()) return;
        // The palette steps of a fade change the colours of the picture while it is shown.
        if (at < last_palette_change + LogicalDuration::from_ns(500'000'000LL)) return;
        if (out.width != settings.width || d.view_w != out.width) {
            fail(std::string(name) + ": picture width");
            return;
        }
        // The picture shows one of the publications of the view (they differ in the map snapshot,
        // the palette, a wipe in progress); it must satisfy the rule with it. A view that has a
        // publication with a wipe or no video output is not told apart from the others: skipped
        // unless one of the plain publications satisfies the rule.
        std::string why;
        bool any = false, other = false;
        for (const ViewInfo& v : it->second) {
            if (!v.usable || !v.foreground || !v.map) {
                other = true;
                continue;
            }
            any = true;
            Totals local;
            why = evaluate(v, d, at, local);
            if (why.empty()) {
                ++tot.checked_pictures;
                tot.moved_pictures += local.moved_pictures;
                tot.cells += local.cells;
                tot.pixels += local.pixels;
                tot.under_sprite += local.under_sprite;
                return;
            }
        }
        if (any && !other) fail(why);
    };

    const auto pictures_up_to = [&](LogicalTime now) {
        while (next_picture <= now) {
            check_picture(next_picture);
            next_picture = next_picture + step;
        }
    };

    push();
    while (game.now() < end) {
        const double s = game.now().seconds();
        const bool want_right = s >= 11.5;
        if (want_right != right) {
            game.key_event(Key::Right, want_right);
            right = want_right;
            push();
        }
        const bool want_jump = right && (s - 11.5) - 0.9 * static_cast<long>((s - 11.5) / 0.9) < 0.35;
        if (want_jump != jump) {
            game.key_event(Key::Up, want_jump);
            jump = want_jump;
            push();
        }
        const Scheduler& sc = game.scheduler();
        const LogicalTime next = sc.next_timer_tick < sc.next_retrace ? sc.next_timer_tick : sc.next_retrace;
        game.advance(next - game.now());
        game.take_audio();
        push();
        pictures_up_to(game.now());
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
    assets::FolderSource source(dir);
    assets::AssetStore store(source);
    std::vector<assets::LevelAssets> levels;
    for (int i = 0; i < 16; ++i) levels.push_back(store.load_level(i));
    const render::SpriteSource sprites(store.assets().sprites);
    const render::PresenterAssets pa{&store.assets(), levels, &sprites};

    static_report(store.assets(), levels);

    Totals tot;
    run_play(store, pa, "level 2 classic 320", 2, kClassicViewWidth, false, 320, tot);
    run_play(store, pa, "level 3 classic 320", 3, kClassicViewWidth, false, 320, tot);
    run_play(store, pa, "level 13 classic 320", 13, kClassicViewWidth, false, 320, tot);
    run_play(store, pa, "level 2 wide 464 modern 468", 2, 464, true, 468, tot);
    std::printf("(b) %ld pictures (%ld checked, %ld with a moved sprite), %ld foreground cells, %ld pixels (%ld under a sprite's box)\n", tot.pictures,
                tot.checked_pictures, tot.moved_pictures, tot.cells, tot.pixels, tot.under_sprite);
    std::printf("(c) %ld scenes drawn with and without positions of their own, equal with the option; %ld differ without it\n", tot.same_checked,
                tot.rules_differ_without);
    if (tot.cells == 0 || tot.under_sprite == 0 || tot.moved_pictures == 0) fail("(b) the runs check nothing");
    if (tot.same_checked == 0 || tot.rules_differ_without == 0) fail("(c) the runs check nothing");
    std::printf(failures ? "FAILED (%d)\n" : "ok\n", failures);
    return failures ? 1 : 0;
}
