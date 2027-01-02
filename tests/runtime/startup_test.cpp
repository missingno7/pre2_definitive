// The program's start-up.
//
//   (a) ReadClockYear's decoding (game/config.hpp read_clock_year).
//   (b) The late-year credits page is the first screen from clock year 1996 on and waits for a
//       fire key press and release; with clock year 1995 it does not appear.
//       After it the titles and the menu follow.
//   (c) That wait records over the head of the shipped demo log, as in the original, each direction
//       with its own bit. When recording is off, the log stays as shipped throughout the wait.
//   (d) GameConfig::skippable_intro: a fire key during the title screens goes on to the menu;
//       without it the same key changes nothing, and both reach the same menu.
//
// Usage: pre2-startup-test [game-data-folder] (default: $PRE2_GAME_DATA). Exit 0 = pass,
// 1 = failure, 2 = no data.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>

#include "assets/source.hpp"
#include "assets/store.hpp"
#include "core/keys.hpp"
#include "core/logical_time.hpp"
#include "core/trap.hpp"
#include "game/config.hpp"
#include "runtime/game.hpp"
#include "runtime/play.hpp"

namespace {

using namespace pre2;

static_assert(read_clock_year(1993) == 1993 && read_clock_year(1995) == 1995 && read_clock_year(2026) == 2026);
static_assert(read_clock_year(2048) == 1792 && read_clock_year(2049) == 1793);   // the lost carry
static_assert(read_clock_year(2066) == 2066 && read_clock_year(2067) == 1980 && read_clock_year(2100) == 1980);

int failures = 0;
void check(bool ok, const char* what) {
    if (!ok && ++failures <= 20) std::printf("FAIL %s\n", what);
}

void check_wipe(void (*begin)(Sim&), TransitionKind kind, unsigned steps) {
    auto state = std::make_unique<GameState>();
    auto output = std::make_unique<StepOutput>();
    const SimAssets assets;
    const GameConfig config;
    Sim sim{*state, assets, config, *output};
    begin(sim);
    for (unsigned step = 1; step <= steps; ++step) {
        check(play::step_wipe(sim) == Pace::Retrace, "a wipe step waits for the first retrace");
        const Transition& transition = output->scene.transition;
        check(transition.kind == kind && transition.step == step && transition.steps == steps,
              "each wipe step publishes the next picture");
        check(output->scene_serial == step, "exactly one picture per wipe step");
        check(play::step_wipe(sim) == Pace::Retrace && output->scene_serial == step,
              "the second retrace keeps the same picture");
    }
    check(play::step_wipe(sim) == Pace::Done && output->scene_serial == steps,
          "the wipe finishes after the last two retraces");
}

void check_dark_exit() {
    auto state = std::make_unique<GameState>();
    auto output = std::make_unique<StepOutput>();
    const SimAssets assets;
    const GameConfig config;
    Sim sim{*state, assets, config, *output};
    reset_render_slots(*state);
    state->slots.player.y = 100;
    state->game.current_level = kLevelNightForest;
    Lights& lights = state->per_life.lights;
    lights.off = true;
    lights.begin_fade(LightFade::Darken);
    play::step_palette_fade(sim);
    check(lights.fade_step == 1, "an active fade has one step recorded");

    play::begin_level_exit(sim);
    check(play::step_level_exit(sim, {}) == Pace::Retrace, "the exit starts with an iris picture");
    check(lights.off && lights.fade == LightFade::Brighten && lights.fade_step == 0,
          "the exit reverses the fade from step zero while the switch stays off");
    check(play::step_level_exit(sim, {}) == Pace::Retrace && lights.off && lights.fade_step == 1,
          "the exit advances its brightening fade during the retrace");
}

LogicalTime ms(std::int64_t v) { return LogicalDuration::from_ns(v * 1'000'000LL); }

void step(Game& game) {
    const Scheduler& sc = game.scheduler();
    const LogicalTime next = sc.next_timer_tick < sc.next_retrace ? sc.next_timer_tick : sc.next_retrace;
    game.advance(next - game.now());
    game.take_audio();
}
void run_until(Game& game, LogicalTime t) {
    while (game.now() < t) step(game);
}

bool text_page(const Game& g) { return g.scene().kind == SceneKind::Screen && g.scene().screen.kind == ScreenKind::TextPage; }
bool menu(const Game& g) {
    const Scene& s = g.scene();
    return s.kind == SceneKind::Screen && s.screen.kind == ScreenKind::Picture && s.screen.picture == ScreenPicture::Menu;
}
bool same_log(const InputLog& a, const InputLog& b) {
    if (a.input_log_cursor != b.input_log_cursor || a.demo_start_level != b.demo_start_level || a.demo_expert_flag != b.demo_expert_flag)
        return false;
    for (std::size_t i = 0; i < a.entries.size(); ++i)
        if (a.entries[i].value != b.entries[i].value || a.entries[i].count != b.entries[i].count) return false;
    return true;
}

// Space pressed at `at` for 150 ms.
void tap(Game& game, LogicalTime at) {
    run_until(game, at);
    game.key_event(Key::Space, true);
    run_until(game, at + ms(150));
    game.key_event(Key::Space, false);
}

// The instant the menu picture first shows, with one tap at 3 s (during the titles). 0: never.
double menu_after_tap(const assets::AssetStore& store, bool skippable, GameState* at_menu) {
    GameConfig config;
    config.skippable_intro = skippable;
    Game game(store, config, Game::Options{});
    run_until(game, ms(500));
    check(!text_page(game), "(b) clock year 1995: no late-year page");
    tap(game, ms(3'000));
    while (game.now() < ms(60'000) && !menu(game)) step(game);
    if (!menu(game)) return 0.0;
    if (at_menu) *at_menu = game.state();
    return game.now().seconds();
}

}  // namespace

int main(int argc, char** argv) {
    check_wipe(play::begin_staggered_blocks, TransitionKind::StaggeredBlocks, 9);
    check_wipe(play::begin_reveal_columns, TransitionKind::ColumnReveal, 10);
    check_dark_exit();

    const char* env = std::getenv("PRE2_GAME_DATA");
    const std::string dir = argc > 1 ? argv[1] : env ? env : "";
    if (dir.empty() || !std::filesystem::exists(dir)) {
        std::printf("no game data (pass a folder or set PRE2_GAME_DATA)\n");
        return 2;
    }
    assets::FolderSource source(dir);
    assets::AssetStore store(source);

    for (u8 level : {u8{kLevelCount}, u8{255}}) {
        bool rejected = false;
        try {
            Game::Options options;
            options.direct_start = Game::DirectStart{level, true};
            Game game(store, GameConfig{}, options);
            run_until(game, ms(2'000));
        } catch (const UnreachableQuirk& e) {
            rejected = std::string(e.what()) == "LevelStart: CurrentLevel beyond the 16 levels";
        }
        check(rejected, "invalid direct level is caught before entering its view or requesting its music");
    }

    // The shipped demo log, as a game holds it before anything polls input.
    Game reference(store, GameConfig{}, Game::Options{});
    run_until(reference, ms(500));
    const InputLog shipped = reference.state().input_log;

    // (b), (c): clock year 2026, with and without the kept demo.
    for (const bool keep : {false, true}) {
        GameConfig config;
        config.clock_year = read_clock_year(2026);
        config.record_late_year_input = !keep;
        Game game(store, config, Game::Options{});
        run_until(game, ms(2'000));
        check(text_page(game), "(b) clock year 2026: the late-year page is the first screen");
        run_until(game, ms(6'000));
        check(text_page(game), "(b) the late-year page waits for a key");
        check(same_log(game.state().input_log, shipped) == keep, "(c) only DOS mode records the wait");
        for (const auto& [key, bit] : {std::pair{Key::Left, 0x01}, {Key::Right, 0x02}, {Key::Up, 0x04}, {Key::Down, 0x08}}) {
            game.key_event(key, true);
            run_until(game, game.now() + ms(200));
            const InputLog& log = game.state().input_log;
            if (keep) check(same_log(log, shipped), "(c) live credits leave the log alone while a direction is held");
            else check(log.input_log_cursor >= 2 && log.entries[log.input_log_cursor / 2u - 1].value == bit,
                       "(c) DOS credits record the held direction");
            game.key_event(key, false);
            run_until(game, game.now() + ms(100));
        }
        tap(game, ms(8'000));
        run_until(game, ms(8'500));
        check(!text_page(game), "(b) a fire key press and release ends the late-year page");
        if (keep) check(same_log(game.state().input_log, shipped), "(c) kept demo: the log is as shipped after the page");
        else check(!same_log(game.state().input_log, shipped), "(c) original: the log stays recorded over");
        while (game.now() < ms(60'000) && !menu(game)) step(game);
        check(menu(game), "(b) the menu follows the late-year page and the titles");
    }

    // (d)
    GameState plain_state, skipped_state;
    const double plain = menu_after_tap(store, false, &plain_state);
    const double skipped = menu_after_tap(store, true, &skipped_state);
    std::printf("(d) menu at %.2f s; with the skippable intro and a tap at 3 s, at %.2f s\n", plain, skipped);
    check(plain > 0.0 && skipped > 0.0, "(d) the menu is reached");
    check(skipped < 6.0 && skipped + 2.0 < plain, "(d) the tap skips the titles");
    check(plain_state.game.lives == skipped_state.game.lives && plain_state.game.current_level == skipped_state.game.current_level &&
              plain_state.game.expert_mode == skipped_state.game.expert_mode && same_log(plain_state.input_log, skipped_state.input_log),
          "(d) the same menu either way");
    {
        GameConfig config;
        Game a(store, config, Game::Options{});
        run_until(a, ms(8'000));
        Game b(store, config, Game::Options{});
        tap(b, ms(3'000));
        run_until(b, ms(8'000));
        check(a.scene().screen.kind == b.scene().screen.kind && a.scene().screen.picture == b.scene().screen.picture && !menu(b),
              "(d) without the setting a key changes nothing on the titles");
    }

    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("startup tests passed\n");
    return 0;
}
