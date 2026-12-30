// Run-ahead (Game::look_ahead, Presenter::set_ahead, PresenterSettings::run_ahead) with the real game.
//
//   exact FIRST LAST  levels FIRST..LAST under seeded random play, classic, and wide with the modern
//                     camera and the responsive controls: every picture looked ahead to is the one
//                     the game then publishes, at the same instant; looking changes nothing.
//   pictures          the program from its start (titles, menu, intro, demo) and a level in play:
//                     what run-ahead shows at a time is what the delayed presentation shows one
//                     kPresentationDelay later. In play that holds at the game's own instants;
//                     between them the hero already shows his next cel.
//   response          a key pressed at every phase of a gameplay frame: when the picture reacts, with
//                     and without run-ahead; and the same through GameSession.
//
// Usage: pre2-app-run-ahead-test <game-data-folder> exact FIRST LAST | pictures | response
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <definitive/diagnostics.hpp>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "app/game_session.hpp"
#include "assets/source.hpp"
#include "assets/store.hpp"
#include "render/presenter.hpp"
#include "render/scene_compare.hpp"
#include "runtime/game.hpp"
#include "../committed_trace.hpp"

namespace {

using namespace pre2;

int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok && ++failures <= 20) std::printf("FAIL %s\n", what.c_str());
}

constexpr LogicalDuration ms(i64 n) { return LogicalDuration::from_ns(n * 1'000'000); }

// same_picture compares map snapshots by address; the game and its copy build their own.
bool same_scene(const Scene& a, Scene b) {
    const auto &ma = a.game.map, &mb = b.game.map;
    if (ma && mb && ma != mb && ma->rows == mb->rows) {
        bool equal = true;
        for (int r = 0; r < ma->rows && equal; ++r) equal = *ma->row[static_cast<std::size_t>(r)] == *mb->row[static_cast<std::size_t>(r)];
        if (equal) b.game.map = ma;
    }
    return render::same_picture(a, b);
}

struct KeyAt {
    LogicalTime at{};
    Key key{};
    bool down = false;
};

// Seeded play: one of the keys changes every 40 to 400 ms.
std::vector<KeyAt> random_play(unsigned seed, LogicalTime from, LogicalTime to) {
    constexpr std::array<Key, 6> keys = {Key::Left, Key::Right, Key::Up, Key::Down, Key::Space, Key::Right};
    std::array<bool, 6> held{};
    std::mt19937 rng(seed);
    std::vector<KeyAt> out;
    for (LogicalTime t = from; t < to; t = t + LogicalDuration::from_ns(40'000'000 + rng() % 360'000'000)) {
        const std::size_t k = rng() % keys.size();
        held[k] = !held[k];
        out.push_back({t, keys[k], held[k]});
    }
    return out;
}

// Runs a game to `end` over a key schedule in display steps, telling what happens in order.
template <class OnKey, class OnScene, class OnStep>
void play(Game& game, const std::vector<KeyAt>& keys, LogicalTime end, LogicalDuration step, OnKey on_key, OnScene on_scene, OnStep on_step) {
    std::size_t next = 0;
    while (game.now() < end) {
        LogicalTime stop = std::min(game.now() + step, end);
        if (next < keys.size() && keys[next].at < stop) stop = keys[next].at;
        game.advance(stop - game.now());
        for (const ScenePublication& p : game.take_scenes()) on_scene(p);
        for (; next < keys.size() && keys[next].at <= game.now(); ++next) {
            game.key_event(keys[next].key, keys[next].down);
            for (const ScenePublication& p : game.take_scenes()) on_scene(p);
            on_key();
        }
        on_step();
    }
}

void exact(const assets::AssetStore& store, u8 level, bool wide) {
    Game::Options o;
    o.direct_start = Game::DirectStart{level, false};
    o.collect_scenes = true;
    if (wide) {
        o.wide_simulation_width = 416;
        o.modern_camera = o.responsive_controls = true;
    }
    test::CommittedTrace with_trace, plain_trace;
    o.observer = [&](const FlowEvent& e, const Game& g) { with_trace.observe(e, g); };
    Game game(store, GameConfig{}, o);
    o.observer = [&](const FlowEvent& e, const Game& g) { plain_trace.observe(e, g); };
    Game plain(store, GameConfig{}, o);
    const std::string name = "level " + std::to_string(level) + (wide ? " wide" : " classic");
    const std::vector<KeyAt> keys = random_play(level * 31u + wide, ms(3'000), ms(60'000));
    LookAhead ahead;
    bool known = false;
    u64 looked = 0;
    static u64 total = 0;
    const auto look = [&] { known = game.look_ahead(render::kPresentationDelay, ahead); };
    game.take_scenes();   // the picture of the start
    look();
    play(game, keys, ms(60'000), LogicalDuration::from_ns(16'666'667), look,
         [&](const ScenePublication& p) {
             // Every publication within the delay was foreseen, unless several came in this one step.
             if (known && ahead.at() == p.at) {
                 ++looked;
                 check(same_scene(p.scene, ahead.scene()), name + ": the picture ahead, frame " + std::to_string(p.scene.sim_frame));
                 check(p.scene.palette_change == ahead.scene().palette_change, name + ": how its palette is reached");
             } else {
                 check(!known || ahead.at() < p.at, name + ": a picture before the one ahead");
             }
         },
         [&] {
             with_trace.take_audio(game);
             look();
         });
    total += looked;
    check(looked > 900, name + ": pictures compared (" + std::to_string(looked) + ")");
    play(plain, keys, ms(60'000), ms(50), [] {}, [](const ScenePublication&) {}, [&] { plain_trace.take_audio(plain); });
    std::stringstream recorded;
    plain_trace.write(recorded);
    if (const auto mismatch = with_trace.difference(recorded)) {
        ++failures;
        std::printf("FAIL %s: %s\n", name.c_str(), mismatch->c_str());
    }
    const GameState &a = game.state(), &b = plain.state();
    check(a.rng.random_seed == b.rng.random_seed && a.slots.player.x == b.slots.player.x && a.slots.player.y == b.slots.player.y &&
              a.game.score == b.game.score && same_scene(game.scene(), plain.scene()),
          name + ": looking ahead leaves the game alone");
    if (wide) std::printf("up to %s: %llu pictures\n", name.c_str(), static_cast<unsigned long long>(total));
}

// A game with a presenter of its own.
struct Viewer {
    std::unique_ptr<Game> game;
    render::Presenter presenter;
    render::PresenterSettings settings;
    LookAhead ahead;

    Viewer(const assets::AssetStore& store, const render::PresenterAssets& pa, const Game::Options& options, bool run_ahead) : presenter(pa) {
        game = std::make_unique<Game>(store, GameConfig{}, options);
        settings.interpolation = settings.smooth_transitions = settings.smooth_fades = true;
        settings.run_ahead = run_ahead;
        settings.width = 428;
        presenter.push(game->scene(), game->now());
        take();
    }
    void take() {
        for (const ScenePublication& p : game->take_scenes()) presenter.push(p.scene, p.at);
    }
    void to(LogicalTime t) {
        if (game->now() < t) game->advance(t - game->now());
        take();
    }
    void key(Key k, bool down) {
        game->key_event(k, down);
        take();
    }
    const render::RgbFrame& picture() {
        if (settings.run_ahead) {
            if (game->look_ahead(render::kPresentationDelay, ahead, [this](const Scene& s) { return presenter.shows(s); })) presenter.set_ahead(ahead.scene(), ahead.at());
            else presenter.clear_ahead();
        }
        presenter.render(game->now(), settings, frame);
        return frame;
    }
    render::RgbFrame frame;
};

bool in_play(const Scene& s) { return s.kind == SceneKind::Gameplay && s.transition.kind == TransitionKind::None; }

void pictures(const assets::AssetStore& store, const render::PresenterAssets& pa, const std::string& name, const Game::Options& options,
              const std::vector<KeyAt>& keys, LogicalTime end) {
    Viewer live(store, pa, options, true), late(store, pa, options, false);   // late's game runs one delay further
    std::size_t live_key = 0, late_key = 0;
    const auto run = [&](Viewer& v, std::size_t& next, LogicalTime t) {
        for (; next < keys.size() && keys[next].at <= t; ++next) {
            v.to(keys[next].at);
            v.key(keys[next].key, keys[next].down);
        }
        v.to(t);
    };
    u64 instants = 0, between = 0;
    std::mt19937 rng(5);
    for (LogicalTime t = ms(100); t < end;) {
        run(live, live_key, t);
        run(late, late_key, t + render::kPresentationDelay);
        // Between two instants of play the hero is one cel further, and a key may still come.
        const bool at_instant = live.presenter.newest_time() == t;
        if (at_instant || (!in_play(live.game->scene()) && keys.empty())) {
            at_instant ? ++instants : ++between;
            check(live.picture().xrgb == late.picture().xrgb, name + " at " + std::to_string(t.seconds()) + " s");
        }
        // To the next instant, or to a moment before it.
        const bool known = live.game->look_ahead(render::kPresentationDelay, live.ahead);
        const LogicalTime next = known ? live.ahead.at() : t + ms(20);
        const LogicalTime mid = t + LogicalDuration::from_ns(1 + static_cast<i64>(rng() % 40'000'000));
        t = rng() % 3 == 0 && mid < next ? mid : next;
        if (live_key < keys.size() && keys[live_key].at < t) t = keys[live_key].at;
    }
    std::printf("%s: %llu pictures at the game's instants, %llu between\n", name.c_str(), static_cast<unsigned long long>(instants),
                static_cast<unsigned long long>(between));
    check(instants > 300, name + ": pictures compared");
}

// The time from a key press to the first picture that differs from the run without it, on a display
// of 240 pictures a second.
double reaction_ms(const assets::AssetStore& store, const render::PresenterAssets& pa, bool run_ahead, Key key, int phase_ms) {
    Game::Options o;
    o.direct_start = Game::DirectStart{0, false};
    o.collect_scenes = true;
    Viewer with(store, pa, o, run_ahead), without(store, pa, o, run_ahead);
    const LogicalDuration display = LogicalDuration::from_ns(1'000'000'000 / 240);
    LogicalTime t = ms(1'000);
    while (with.game->scene().sim_frame < 60) with.to(t = t + ms(1));
    const u32 frame = with.game->scene().sim_frame;
    while (with.game->scene().sim_frame == frame) with.to(t = t + LogicalDuration::from_ns(100'000));
    t = t + ms(phase_ms);
    with.to(t);
    without.to(t);
    with.key(key, true);
    for (int n = 1; n <= 60; ++n) {
        with.to(t + LogicalDuration::from_ns(display.to_ns() * n));
        without.to(with.game->now());
        if (with.picture().xrgb != without.picture().xrgb) return static_cast<double>(display.to_ns() * n) * 1e-6;
    }
    return 1e9;
}

void response(const assets::AssetStore& store, const render::PresenterAssets& pa, const char* folder) {
    const std::array<std::pair<Key, const char*>, 3> keys = {{{Key::Right, "run"}, {Key::Up, "jump"}, {Key::Space, "attack"}}};
    for (const auto& [key, name] : keys) {
        double sum[2] = {0, 0}, worst[2] = {0, 0};
        int n = 0;
        for (int phase = 2; phase < 41; phase += 6, ++n)
            for (int ahead = 0; ahead < 2; ++ahead) {
                const double r = reaction_ms(store, pa, ahead != 0, key, phase);
                sum[ahead] += r;
                worst[ahead] = std::max(worst[ahead], r);
            }
        std::printf("%-6s reacts after %5.1f ms on average (worst %5.1f), with run-ahead %4.1f ms (worst %4.1f)\n", name, sum[0] / n, worst[0], sum[1] / n, worst[1]);
        check(worst[1] <= 4.2, std::string(name) + ": the next picture reacts with run-ahead");
    }

    // The session looks ahead by itself, once per interval, and again after a key.
    def::Diagnostics diagnostics;
    diagnostics.enabled = true;
    app::SessionOptions so;
    so.direct_start = Game::DirectStart{0, false};
    app::GameSession session(folder, app::program_config(), so);
    session.set_diagnostics(&diagnostics);
    render::PresenterSettings p;
    p.interpolation = p.run_ahead = true;
    session.set_presentation(p);
    while (session.game().scene().sim_frame < 60) session.advance(ms(10));
    const u32 frame = session.game().scene().sim_frame;
    while (session.game().scene().sim_frame == frame) session.advance(ms(1));
    session.advance(ms(8));
    diagnostics.cut();
    session.frame();
    check(diagnostics.cut().steps == 0 && diagnostics[def::Phase::predict].samples == 1,
          "prediction is timed and commits no steps");
    const u64 looks = session.stats().looks_ahead, serial = session.frame().serial;
    session.advance(ms(4));
    session.frame();
    check(session.stats().looks_ahead == looks, "one look holds for the interval");
    const u64 before = session.frame().serial;
    session.key(Key::Right, true);
    check(session.frame().serial == before + 1, "a key shows in the picture of the same instant");
    check(session.stats().looks_ahead == looks + 1 && serial <= before, "after one more look");
    check(diagnostics[def::Phase::predict].samples == session.stats().looks_ahead, "only actual looks are timed");
    const u32 before_step = session.game().state().present.sim_step;
    diagnostics.cut();
    session.advance(ms(100));
    const auto cost = diagnostics.cut();
    const u32 after_step = session.game().state().present.sim_step;
    check(cost.steps > 1 && cost.steps == after_step - before_step && cost.step == after_step,
          "a single advance reports every committed sprite pass");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: pre2-app-run-ahead-test <game-data-folder> exact FIRST LAST | pictures | response\n");
        return 2;
    }
    const assets::FolderSource source(argv[1]);
    const assets::AssetStore store(source);
    const std::string mode = argv[2];
    if (mode == "exact" && argc == 5) {
        for (int level = std::atoi(argv[3]); level <= std::atoi(argv[4]); ++level)
            for (const bool wide : {false, true}) exact(store, static_cast<u8>(level), wide);
    } else {
        std::vector<assets::LevelAssets> levels;
        for (int i = 0; i < 16; ++i) levels.push_back(store.load_level(i));
        const render::SpriteSource sprites(store.assets().sprites);
        const render::PresenterAssets pa{&store.assets(), levels, &sprites};
        if (mode == "pictures") {
            Game::Options o;
            o.collect_scenes = true;
            pictures(store, pa, "program start", o, {}, ms(75'000));
            o.direct_start = Game::DirectStart{1, false};
            pictures(store, pa, "level 1", o, random_play(9, ms(3'000), ms(40'000)), ms(40'000));
            o.modern_camera = true;
            o.wide_simulation_width = 416;
            pictures(store, pa, "level 1 wide", o, random_play(11, ms(3'000), ms(40'000)), ms(40'000));
        } else {
            response(store, pa, argv[1]);
        }
    }
    std::printf("app_run_ahead %s: %s\n", mode.c_str(), failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
