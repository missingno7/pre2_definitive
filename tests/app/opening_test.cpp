// Smooth wipes and the iris as the player sees them: the real game, the session's pictures and the
// display of platform/, read back after drawing. Without a pack and with painted packs of two and
// three times the size, in every image filter:
//   - a transition changes neither the size nor the density of the picture, and where it is open
//     the display shows the very pixels it showed before the transition began;
//   - the display draws what render/lay_opening.hpp says: black, and outside of an iris the hero as
//     the same filter draws him; only on the edge of a circle the two may round differently;
//   - an iris only shrinks, bands only grow, a curtain only opens, in small moves and alike on both sides;
//   - bands lie between the original's step on the screen and its next one.
//
// Usage: pre2-opening-test <game-data-folder>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <optional>
#include <vector>

#include "app/game_session.hpp"
#include "game/levels.hpp"
#include "platform/platform.hpp"
#include "render/lay_opening.hpp"
#include "render/pack.hpp"

using namespace pre2;

namespace {

constexpr int kWindowW = 960, kWindowH = 600, kFilters = 4;
constexpr double kFirstCircle = 230;   // the original's first step of an iris, from an open picture
int failures = 0;
void fail(const char* what, int density, int filter, double t) {
    if (++failures <= 20) std::printf("FAIL pack %dx, filter %d, t=%.4f: %s\n", density, filter, t, what);
}

def::PackLayer painted(const def::PackCatalog& catalog, std::span<const assets::Rgb6> palette, int density, bool hero) {
    def::PackLayer layer;
    for (const auto& [key, original] : catalog.items()) {
        const bool level = original.name.starts_with("level-");
        if (original.frames.empty() || original.kind == def::PackKind::music || original.kind == def::PackKind::sound ||
            (level && !original.name.starts_with("level-1/")) || (!hero && !level)) continue;
        auto item = original;
        for (auto& frame : item.frames) {
            const int w = frame->width() * density, h = frame->height() * density;
            std::vector<def::Color> pixels;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    auto colour = render::display_color(palette[frame->indices()[y / density * frame->width() + x / density] % 16]);
                    if ((x + y) % 2) colour.g ^= 16;   // detail of its own
                    colour.a = frame->pixel(x / density, y / density).a;
                    pixels.push_back(colour);
                }
            frame = std::make_shared<def::Image>(w, h, std::move(pixels));
        }
        layer.replacements.emplace(key, std::move(item));
    }
    return layer;
}

struct Counts {
    int iris = 0, bands = 0, curtain = 0;
    int begins = 0;   // pictures of an iris before its first step (the look ahead cannot know of an exit made here)
};

enum class Look { Whole, LevelOnly };   // LevelOnly: the pack leaves the hero as he was, and no look ahead

// The first level, where the hero loses a life first; or the exit of `level` with the hero at column
// `at_x` of the view.
Counts run(const char* data, platform::Platform& display, int density, int width, Look look = Look::Whole, u8 level = 0, std::optional<i16> at_x = {}) {
    Counts seen;
    const bool whole = look == Look::Whole;
    const int filters = whole && !at_x ? kFilters : 1;
    bool exit_now = false;
    app::SessionOptions options;
    options.direct_start = Game::DirectStart{level, level >= kFirstExpertOnlyLevel};
    options.observer = [&](const FlowEvent& e, const Game& game) {
        if (!exit_now || e.kind != FlowEventKind::TickBegin) return;
        exit_now = false;
        GameState& state = const_cast<Game&>(game).debug_state();
        state.per_life.outcome.level_end = LevelEnd::Exit;
        if (at_x) {
            state.slots.player.x = static_cast<i16>(state.camera.col_px() + *at_x);
            state.per_life.lights.off = true;   // they go on during the iris
        }
    };
    auto session = std::make_unique<app::GameSession>(data, app::program_config(), options);
    if (density > 1) session->use_pack({painted(session->pack_catalog(), session->game().levels()[0].info.palette, density, whole)});
    render::PresenterSettings exact, smooth;
    exact.width = smooth.width = width;
    exact.tile_levels = smooth.tile_levels = density > 1 ? 1u : 0u;
    smooth.smooth_effects = true;
    exact.run_ahead = smooth.run_ahead = whole;

    const auto at = platform::fit_frame(kWindowW, kWindowH, width, kScreenHeight, 1.0, def::FrameScale::fit);
    const auto shown = [&](const platform::VideoFrame& frame, int filter) {
        std::vector<u32> pixels;
        int w = 0, h = 0;
        display.set_filter(static_cast<def::Filter>(filter));
        if (!display.present_and_read(frame, nullptr, pixels, w, h) || w != kWindowW || h != kWindowH) fail("no picture", density, filter, 0);
        // The picture without the bars around it; the unused byte differs between drawing calls.
        std::vector<u32> picture;
        for (int y = at.y; y < at.y + at.h; ++y)
            for (int x = at.x; x < at.x + at.w; ++x) picture.push_back(pixels[std::size_t(y) * w + x] | 0xFF000000u);
        return picture;
    };
    std::array<std::vector<u32>, kFilters> before;
    app::FrameView normal;
    Opening last;
    double last_t = 0;
    bool killed = at_x.has_value(), left = false;
    const auto sample = [&] {
        const Scene& scene = session->game().scene();
        const double t = session->game().now().seconds();
        session->set_presentation(smooth);
        app::FrameView f = session->frame();
        const std::vector<u32> picture(f.xrgb.begin(), f.xrgb.end()), on_top(f.kept.begin(), f.kept.end());
        f.xrgb = picture;
        f.kept = on_top;
        const platform::VideoFrame frame{{f.width, f.height, f.xrgb, 1.0, f.density, 0}, f.opening, f.kept};
        if (f.opening == Opening{}) {
            if (scene.kind == SceneKind::Gameplay && scene.transition.kind == TransitionKind::None && scene.game.world_valid()) {
                normal = f;
                for (int filter = 0; !at_x && filter < filters; ++filter) before[filter] = shown(frame, filter);
            }
            last = {};
            return;
        }
        const Opening& o = f.opening;
        const double columns = double(f.width) / f.density, rows = double(f.height) / f.density;
        const bool curtain = !o.iris && o.bars[0].y1 == kViewHeight && o.bars[0].x1 < columns;
        ++(o.iris ? seen.iris : curtain ? seen.curtain : seen.bands);
        const double one = curtain ? o.bars[0].x1 : o.bars[0].y1, other = curtain ? columns - o.bars[1].x0 : kViewHeight - o.bars[1].y0;
        if (!o.iris && std::abs(one - other) > 1e-9) fail("the two sides of a wipe are not alike", density, -1, t);
        seen.begins += o.iris && o.radius > kFirstCircle;
        if (normal.width && (f.width != normal.width || f.height != normal.height || f.density != normal.density))
            fail("the transition changes the picture's size or density", density, -1, t);
        if (o.iris && f.kept.size() != f.xrgb.size()) fail("nothing stays on top of the iris", density, -1, t);
        // What stays outside of the iris is a part of the picture: it ends where the level ends, and
        // the lights that go on light it too.
        if (o.iris && density == 1 && scene.transition.kind == TransitionKind::Iris) {
            for (std::size_t i = 0; i < f.kept.size(); ++i)
                if ((f.kept[i] & 0xFFFFFFu) != 0 && f.kept[i] != f.xrgb[i]) {
                    fail("a part of the hero that is not in the picture stays outside of the iris", density, -1, t);
                    break;
                }
        }
        if (last != Opening{} && last.iris == o.iris && t - last_t < 0.02) {
            const double by = o.iris ? last.radius - o.radius : curtain ? last.bars[0].x1 - o.bars[0].x1 : o.bars[0].y1 - last.bars[0].y1;
            const bool new_wipe = curtain && last.bars[0].x1 == columns;
            const bool first_step = o.iris && last.radius > kFirstCircle;
            if (!new_wipe && by < -1e-9) fail("the transition goes back", density, -1, t);
            if (!new_wipe && !first_step && by > (t - last_t) * (o.iris ? 450 : 800) + 1) fail("the transition jumps", density, -1, t);
        }
        last = o;
        last_t = t;

        if (!o.iris && !curtain && density == 1 && scene.transition.kind == TransitionKind::StaggeredBlocks) {
            std::vector<u32> ours(f.xrgb.begin(), f.xrgb.end());
            render::lay_opening(ours, f.width, f.height, columns, rows, o, {});
            session->set_presentation(exact);
            const app::FrameView stepped = session->frame();
            const int step = scene.transition.step;
            for (int y = 0; y < kViewHeight; ++y) {
                const int edge = std::min(y, kViewHeight - 1 - y) / 10;   // the step that blackens this row
                if (edge < step && std::any_of(&ours[y * f.width], &ours[y * f.width] + f.width, [](u32 c) { return c != 0xFF000000u; }))
                    fail("a row the original has closed is still open", density, -1, t);
                if (edge > step && !std::equal(&ours[y * f.width], &ours[y * f.width] + f.width, &stepped.xrgb[y * f.width]))
                    fail("a row the original shows is not shown", density, -1, t);
            }
            session->set_presentation(smooth);
        }

        for (int filter = 0; filter < filters; ++filter) {
            auto open = frame;
            open.opening = {};
            auto hero = open;
            hero.xrgb = f.kept;
            auto expected = shown(open, filter);
            const auto kept = o.iris ? shown(hero, filter) : std::vector<u32>{};
            render::lay_opening(expected, at.w, at.h, columns, rows, o, kept);
            const auto got = shown(frame, filter);
            const double across = at.w / columns, down = at.h / rows;
            long wrong = 0, moved = 0;
            for (int y = 0; y < at.h; ++y)
                for (int x = 0; x < at.w; ++x) {
                    const std::size_t i = std::size_t(y) * at.w + x;
                    const double inside = o.iris ? (o.radius - std::hypot((x + .5) / across - o.x, (y + .5) / down - o.y)) * std::min(across, down) : 9;
                    if (std::abs(inside) >= 2) {
                        wrong += got[i] != expected[i];
                    } else {
                        for (const int shift : {0, 8, 16}) wrong += std::abs(int(got[i] >> shift & 255) - int(expected[i] >> shift & 255)) > 12;
                    }
                    // The world under an iris stands still; the hero and his surroundings may not.
                    if (o.iris && inside >= 2 && !before[filter].empty() && std::hypot((x + .5) / across - o.x, (y + .5) / down - o.y) > 60)
                        moved += got[i] != before[filter][i];
                }
            if (wrong) fail(("the display draws another transition, pixels: " + std::to_string(wrong)).c_str(), density, filter, t);
            if (moved) fail(("the open part is not the picture from before, pixels: " + std::to_string(moved)).c_str(), density, filter, t);
        }
    };

    for (int i = 0; i < 4000 && session->game().now().seconds() < 30; ++i) {
        const Scene& scene = session->game().scene();
        const bool play = scene.kind == SceneKind::Gameplay && scene.transition.kind == TransitionKind::None;
        if (play && scene.sim_frame >= 10 && !killed) {
            killed = true;
            session->key(Key::F1, true);
        } else if (play && scene.sim_frame >= 40 && !left) {
            left = exit_now = true;
        }
        if (killed && !play) session->key(Key::F1, false);
        const bool wipe = scene.transition.kind != TransitionKind::None && scene.kind == SceneKind::Gameplay;
        session->advance(LogicalDuration::from_ns(wipe ? 11'000'000 : 9'000'000));
        if (scene.sim_frame >= 9) {
            const bool near = wipe || (play && (scene.sim_frame == 10 || scene.sim_frame >= 40)) || last != Opening{};
            if (near) sample();
        }
        if (left && seen.iris && last == Opening{}) break;
    }
    return seen;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    platform::PlatformConfig config;
    config.window_width = kWindowW;
    config.window_height = kWindowH;
    config.audio = config.vsync = config.gamepad = false;
    config.video_driver = config.audio_driver = "dummy";
    platform::Platform display(config);
    for (const int density : {1, 2, 3}) {
        const auto seen = run(argv[1], display, density, density == 2 ? 384 : 320);
        std::printf("pack %dx: %d pictures of an iris, %d of bands, %d of a curtain, in %d filters\n", density, seen.iris, seen.bands, seen.curtain, kFilters);
        if (seen.iris < 30 || seen.bands < 10 || seen.curtain < 10) ++failures, std::printf("FAIL too few pictures\n");
    }
    // Art of two densities, and a picture one frame late, which knows the first step of the iris before it is there.
    if (run(argv[1], display, 3, 320, Look::LevelOnly).begins < 1) ++failures, std::printf("FAIL the iris does not begin with the open picture\n");
    // A level as wide as the original's picture in a wider one, with the hero at either end of it and the lights off.
    for (const i16 x : {i16{2}, i16{318}}) {
        if (run(argv[1], display, 1, 426, Look::Whole, kLevelMinotaur, x).iris < 30) ++failures, std::printf("FAIL no iris in the narrow level\n");
    }
    std::printf(failures ? "FAILED (%d)\n" : "ok\n", failures);
    return failures ? 1 : 0;
}
