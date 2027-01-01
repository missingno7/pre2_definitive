// The level select (CONTINUE) with the real game, from program start with touch on:
//  - the menu's CONTINUE button opens the level select; a locked cell does nothing; an unlocked
//    one starts that level through the game's own ENTER CODE screen, without a wrong code on the
//    way (beginner level 6 and expert level 3);
//  - expert level 10, which has no code of its own, is started through the code screen's
//    three-rejections sequence; beginner has no cell past level 8;
//  - with the boxes not empty when the code screen appears (the macro's Tab left out, so the
//    menu's '2' is typed), the macro completes a wrong code, waits for the boxes to clear and
//    still reaches the right level;
//  - the pause dialog offers the level select on the menu (gamepad and keyboard route), also
//    while the menu still fades in;
//  - progress: a game played from level 1 records beginner level 0; a direct start records
//    nothing.
//
// Usage: pre2-app-continue-test [game-data-folder] (default: $PRE2_GAME_DATA). Exit 0 = pass, 2 = no data.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>

#include "app/display_layout.hpp"
#include "app/game_session.hpp"
#include "app/host.hpp"
#include "sdl_host_input.hpp"
#include "app/progress.hpp"
#include "app/settings.hpp"
#include "game/scene.hpp"

namespace {

using namespace pre2;
using namespace pre2::app;

int failures = 0;
void check(bool ok, const char* what) {
    if (!ok && ++failures <= 30) std::printf("FAIL %s\n", what);
}

constexpr LogicalDuration kFrame = LogicalDuration::from_ns(16'000'000);
constexpr int kW = 960, kH = 720;

struct Run {
    std::unique_ptr<GameSession> session;
    std::unique_ptr<Configuration> store;
    ProgressStore progress;
    std::unique_ptr<Host> host;
    Run(const std::filesystem::path& data, const Progress& start, bool direct = false, const GameConfig& config = program_config()) {
        SessionOptions so;
        if (direct) so.direct_start = Game::DirectStart{0, false};
        session = std::make_unique<GameSession>(data, config, so);
        store = std::unique_ptr<Configuration>(new Configuration(configuration({}, default_settings(true))));
        progress.set(start);
        HostOptions ho;
        store->active().touch = def::sdl::TouchControls::on;
        ho.direct_start = direct;
        host = std::make_unique<Host>(*session, *store, ho, &progress);
        host->set_window(kW, kH);
    }
    const Game& game() const { return session->game(); }
    bool playing() const { return game().scene().kind == SceneKind::Gameplay && game().state().input_log.demo_playback == 0; }
    void tap(float x, float y, bool second_finger = false) {
        PointerInput d;
        d.id = 21;
        d.x = x;
        d.y = y;
        d.finger = true;
        test::pointer(*host, d, kW, kH);
        if (second_finger) {
            test::pointer(*host, {PointerInput::Phase::down, 22, x, y, true}, kW, kH);
            test::pointer(*host, {PointerInput::Phase::cancel, 22, x, y, true}, kW, kH);
        }
        d.phase = PointerInput::Phase::up;
        test::pointer(*host, d, kW, kH);
    }
    // A tap on a cell of the level select shown now (window pixels = canvas * scale).
    void tap_cell(int level, bool expert) {
        const def::Box r = host->level_select().cell(level, expert);
        const float s = static_cast<float>(ui_scale(kW, kH, store->active().touch == def::sdl::TouchControls::on));
        tap((static_cast<float>(r.x) + 0.5f * static_cast<float>(r.w)) * s, (static_cast<float>(r.y) + 0.5f * static_cast<float>(r.h)) * s);
    }
    void run(int frames) {
        for (int i = 0; i < frames; ++i) host->advance(kFrame);
    }
    // Taps through the start-up screens to the menu, then (unless `early`) waits for its fade-in.
    bool reach_menu(bool early = false) {
        for (int i = 0; i < 6000 && !host->touch_menu(); ++i) {
            if (i % 60 == 30) tap(480, 200);
            host->advance(kFrame);
        }
        if (!early) run(150);
        return host->touch_menu();
    }
};

struct Outcome {
    bool playing = false;
    bool wrong_seen = false;   // the code screen showed a wrong code
    double seconds = 0;        // logical time from the pick to the first gameplay scene
    double code_done = -1;     // ... to leaving the code screen
};

// Advances until a live game runs (at most 60 s of logical time).
Outcome play_until_gameplay(Run& r) {
    Outcome o;
    const LogicalTime t0 = r.game().now();
    bool code_screen_seen = false;
    for (int i = 0; i < 3750 && !r.playing(); ++i) {
        r.host->advance(kFrame);
        const Scene& s = r.game().scene();
        const bool code_screen = s.kind == SceneKind::Screen && s.screen.kind == ScreenKind::Scroll && s.screen.scroll.screen == ScrollScreen::CodeEntry;
        if (code_screen && s.screen.scroll.code_state == 1) o.wrong_seen = true;
        if (code_screen) code_screen_seen = true;
        else if (code_screen_seen && o.code_done < 0) o.code_done = (r.game().now() - t0).seconds();
    }
    o.playing = r.playing();
    o.seconds = (r.game().now() - t0).seconds();
    return o;
}

void pick_by_touch(const std::filesystem::path& data, int level, bool expert, int want_level, const Progress& progress = Progress{5, 2},
                   bool by_sequence = false) {
    Run r(data, progress);
    if (level == 5 && !expert) {
        r.store->active().touch = def::sdl::TouchControls::off;
        r.host->changed("touch_controls");
    }
    check(r.reach_menu(), "taps reach the menu");
    const TouchButtonRect b = menu_continue_button(kW, kH);
    r.tap(b.x + b.w / 2, b.y + b.h / 2);
    check(r.host->level_select().is_open() && r.host->paused(), "CONTINUE opens the level select");
    const LogicalTime frozen = r.game().now();
    r.run(30);
    check(r.game().now() == frozen, "the level select pauses the game");
    if (!level_unlocked(progress, 7, false)) {
        r.tap_cell(7, false);
        check(r.host->level_select().is_open() && !r.host->code_macro_active(), "a locked cell does nothing");
    }
    r.tap_cell(level, expert);
    check(!r.host->paused() && r.host->code_macro_active(), "an unlocked cell starts the macro");
    const Outcome o = play_until_gameplay(r);
    check(o.playing, "the picked level is played");
    check(o.wrong_seen == by_sequence, by_sequence ? "the sequence's rejected codes were seen" : "no wrong code on the way");
    check(r.game().state().game.current_level == want_level, "the picked level");
    check(r.game().state().game.expert_mode == (expert ? 1 : 0), "the picked mode");
    check(!r.host->code_macro_active(), "the macro has ended");
    std::printf("pick %s level %d: code screen left after %.3f s, gameplay after %.3f s of logical time (level %u, expert %u)\n",
                expert ? "expert" : "beginner", level + 1, o.code_done, o.seconds, r.game().state().game.current_level,
                r.game().state().game.expert_mode);
}

}  // namespace

int main(int argc, char** argv) {
    std::filesystem::path data;
    if (argc > 1) data = argv[1];
    else if (const char* env = std::getenv("PRE2_GAME_DATA")) data = env;
    if (data.empty()) {
        std::printf("no game data: skipped\n");
        return 2;
    }

    pick_by_touch(data, 5, false, 5);   // BEGINNER LEVEL 6
    pick_by_touch(data, 2, true, 2);    // EXPERT LEVEL 3
    pick_by_touch(data, 7, false, 7, Progress{7, 9});         // BEGINNER LEVEL 8, the last one
    pick_by_touch(data, 9, true, 9, Progress{7, 9}, true);    // EXPERT LEVEL 10: no code of its own

    // The fallback, with the reference configuration (in which the key that opens the code screen
    // is its first typed key): the menu's '2' is typed into the first box (no Tab), the macro
    // fills the boxes with a wrong code, waits for them to clear and types the real code. Opened
    // through the pause dialog (gamepad Guide) and the keyboard.
    {
        Run r(data, Progress{5, 2}, false, GameConfig{});
        check(r.reach_menu(), "fallback: menu");
        r.host->set_code_macro_tab(false);
        test::pad(*r.host, PadInput::Guide, true);
        check(test::sheet(*r.host, Host::Menu::Sheet::pause) && r.host->system_menu().bounds("select_level").w > 0,
              "the pause dialog offers the level select on the menu");
        for (int i = 0; i < 8 && r.host->system_menu().selected() != "select_level"; ++i) {
            test::key(*r.host, Key::Down, true);
            test::key(*r.host, Key::Down, false);
        }
        test::key(*r.host, Key::Enter, true);
        test::key(*r.host, Key::Enter, false);
        check(r.host->level_select().is_open(), "Continue from a level opens the level select");
        // Focus starts on BEGINNER LEVEL 6; Up twice: LEVEL 4.
        test::key(*r.host, Key::Up, true);
        test::key(*r.host, Key::Up, false);
        test::key(*r.host, Key::Up, true);
        test::key(*r.host, Key::Up, false);
        test::key(*r.host, Key::Enter, true);
        check(!r.host->paused() && r.host->code_macro_active(), "Enter picks");
        test::key(*r.host, Key::Enter, false);
        const Outcome o = play_until_gameplay(r);
        check(o.playing && r.game().state().game.current_level == 3 && r.game().state().game.expert_mode == 0, "fallback reaches the level");
        check(o.wrong_seen, "fallback went through a wrong code");
        std::printf("fallback beginner level 4: code screen left after %.3f s, gameplay after %.3f s of logical time (level %u)\n", o.code_done,
                    o.seconds, r.game().state().game.current_level);
    }

    // A pick as soon as the menu picture appears, while it still fades in and does not read keys:
    // the macro presses key 2 again until the code screen comes.
    {
        Run r(data, Progress{5, 2});
        check(r.reach_menu(true), "early: menu");
        test::pad(*r.host, PadInput::Guide, true);
        for (int i = 0; i < 8 && r.host->system_menu().selected() != "select_level"; ++i)
            test::pad(*r.host, PadInput::Down, true);
        test::pad(*r.host, PadInput::South, true);
        check(r.host->level_select().is_open(), "early: level select");
        test::pad(*r.host, PadInput::South, true);   // BEGINNER LEVEL 6
        const Outcome o = play_until_gameplay(r);
        check(o.playing && !o.wrong_seen && r.game().state().game.current_level == 5, "early pick reaches the level");
    }

    // Progress from a game played from the start: the menu's tap starts a game, the mode screen's
    // tap takes beginner.
    {
        Run r(data, Progress{});
        r.store->active().touch = def::sdl::TouchControls::off;
        r.host->changed("touch_controls");
        check(r.reach_menu(), "progress: menu");
        for (int i = 0; i < 3000 && !r.playing(); ++i) {
            if (i % 60 == 0) r.tap(480, 200, true);
            r.host->advance(kFrame);
        }
        check(r.playing() && r.game().state().game.current_level == 0,
              "the first finger starts level 1 through the original menus with Touch Controls Off");
        check(r.host->progress().progress() == Progress{0, -1}, "beginner level 0 recorded");
    }
    {
        Run r(data, Progress{}, true);
        for (int i = 0; i < 600 && !r.playing(); ++i) {
            if (i % 40 == 0) test::key(*r.host, Key::Space, true);   // through the level's start screen
            if (i % 40 == 10) test::key(*r.host, Key::Space, false);
            r.host->advance(kFrame);
        }
        r.run(100);
        check(r.playing(), "direct start plays");
        check(r.host->progress().progress() == Progress{}, "a direct start records nothing");
    }

    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("app continue tests passed\n");
    return 0;
}
