// The pause freezes the game: a real GameSession behind a Host, started at level 0.
//
//  - While the overlay (or the pause dialog) is open, wall time passes but logical time does
//    not; closing it continues from the same instant with no catch-up burst.
//  - No key reaches the game while paused: a run that pauses (and presses and releases keys in
//    the overlay meanwhile) gives the same game as one that never paused, when the key held into
//    the pause is released at the pause instant in the other run.
//  - The presenter: with faithful settings the presented picture equals the faithful one; a
//    presentation edit during the pause changes the frozen picture and nothing else.
//
// Usage: pre2-app-pause-test [game-data-folder] (default: $PRE2_GAME_DATA). Exit 0 = pass, 2 = no data.
#include <cstdio>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "app/game_session.hpp"
#include "app/display_layout.hpp"
#include "app/host.hpp"
#include "sdl_host_input.hpp"
#include "menu_shots.hpp"
#include "platform/platform.hpp"
#include "app/settings.hpp"

namespace {

using namespace pre2;
using namespace pre2::app;

int failures = 0;
void check(bool ok, const char* what) {
    if (!ok && ++failures <= 30) std::printf("FAIL %s\n", what);
}

constexpr LogicalDuration kFrame = LogicalDuration::from_ns(16'000'000);

struct Run {
    std::unique_ptr<GameSession> session;
    std::unique_ptr<Configuration> store;
    std::unique_ptr<Host> host;
    Run(const std::filesystem::path& data, bool touch, bool direct = true, HostOptions ho = {}) {
        SessionOptions so;
        if (direct) so.direct_start = Game::DirectStart{0, false};
        session = std::make_unique<GameSession>(data, program_config(), so);
        store = std::unique_ptr<Configuration>(new Configuration(configuration({}, default_settings(false))));
        store->active().touch = touch ? def::sdl::TouchControls::on : def::sdl::TouchControls::off;
        host = std::make_unique<Host>(*session, *store, ho);
        host->set_window(960, 720);
    }
    LogicalTime now() const { return session->game().now(); }
};

std::vector<u32> picture(Host& h) {
    const FrameView& f = h.frame();
    return {f.xrgb.begin(), f.xrgb.end()};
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
    {
        int requests = 0;
        HostOptions options;
        options.fullscreen = [&](bool requested) { requests += requested; return false; };
        Run refused(data, false, true, options);
        SDL_Event f11{};
        f11.type = SDL_EVENT_KEY_DOWN;
        f11.key.scancode = SDL_SCANCODE_F11;
        check(refused.host->menu_event(f11) && requests == 1 && !refused.store->active().fullscreen,
              "fullscreen refusal leaves the active setting windowed");
    }

    {
        Run sample(data, true);
        const char* env = SDL_getenv("DEF_MENU_SHOTS");
        const auto shots = env ? std::filesystem::path(env) : std::filesystem::path{};
        if (!shots.empty()) {
            std::filesystem::create_directories(shots);
            for (int i = 0; i < 600 && !sample.host->touch_gameplay(); ++i) {
                if (i % 40 == 0) test::key(*sample.host, Key::Space, true);
                if (i % 40 == 10) test::key(*sample.host, Key::Space, false);
                sample.host->advance(kFrame);
            }
            test::key(*sample.host, Key::Space, false);
            for (int i = 0; i < 60; ++i) sample.host->advance(kFrame);
        }
        for (const auto& [output, safe, density] : menu_shots::screens) {
            sample.host->set_window(output.w, output.h, density, safe);
            auto& menu = sample.host->system_menu();
            pre2::platform::PlatformConfig cfg;
            cfg.window_width = output.w;
            cfg.window_height = output.h;
            cfg.video_driver = "dummy";
            cfg.audio = cfg.gamepad = cfg.vsync = false;
            std::optional<pre2::platform::Platform> window;
            if (!shots.empty()) window.emplace(cfg);
            menu_shots::sheets(menu, "jump", density > 0, {}, [&](auto sheet, auto) {
                if (!window) return;
                const auto name = "pre2-" + std::to_string(output.w) + "x" + std::to_string(output.h) + "-" + std::string(sheet) + ".png";
                const auto layer = sample.host->ui();
                const auto f = sample.host->frame();
                const pre2::platform::VideoFrame picture{{f.width, f.height, f.xrgb, f.pixel_aspect, f.density, f.serial}, f.opening, f.kept};
                std::vector<u32> pixels;
                int width = 0, height = 0;
                if (!window->present_and_read(picture, &layer, pixels, width, height))
                    throw std::runtime_error(name + ": could not read the renderer: " + SDL_GetError());
                if (width != output.w || height != output.h)
                    throw std::runtime_error(name + ": renderer returned " + std::to_string(width) + "x" + std::to_string(height));
                if (pixels.size() != std::size_t(width) * height)
                    throw std::runtime_error(name + ": incomplete renderer readback");
                if (!def::write_png(shots / name, width, height, pixels))
                    throw std::runtime_error(name + ": PNG write failed: " + std::generic_category().message(errno));
            });
        }
    }
    {
        Run run(data, true);
        auto& host = *run.host;
        const auto& game = run.session->game();
        run.store->active().responsive_controls = true;
        host.changed("responsive_controls");
        for (int i = 0; i < 800 && game.state().present.sim_frame < 5; ++i) {
            if (i % 40 == 0) test::key(host, Key::Space, true);
            if (i % 40 == 10) test::key(host, Key::Space, false);
            host.advance(kFrame);
        }
        test::key(host, Key::Space, false);
        check(host.touch_gameplay(), "cut fixture reached gameplay");
        const auto& jump = host.touch_controls().layout().button(TouchButton::Jump);
        const auto finger = [&](auto phase) { test::pointer(host, {phase, 1, jump.x, jump.y, true}); };
        const auto held = [&](Key k) { return game.state().input.key_down_table[key_index(k)] != 0; };
        for (const auto cut : {SDL_EVENT_KEY_DOWN, SDL_EVENT_WINDOW_FOCUS_LOST, SDL_EVENT_WILL_ENTER_BACKGROUND}) {
            test::key(host, Key::Right, true);
            test::pad(host, PadInput::Left, true);
            test::key(host, Key::Space, true);
            test::key(host, Key::Space, false);
            finger(PointerInput::Phase::down);
            finger(PointerInput::Phase::up);
            check(held(Key::Right) && held(Key::Left) && game.state().controls.pressed.pending() &&
                  host.touch_controls().held(TouchButton::Jump), "cut fixture has held inputs and both tap latches");
            if (cut == SDL_EVENT_KEY_DOWN) {
                test::key(host, Key::F10, true);
                test::key(host, Key::F10, false);
                check(host.paused() && !held(Key::Right), "opening pause drops held keys immediately");
                test::key(host, Key::F10, true);
                test::key(host, Key::F10, false);
            } else {
                SDL_Event event{};
                event.type = cut;
                host.menu_event(event);
            }
            const auto& state = game.state();
            check(!host.paused() && !held(Key::Right) && !held(Key::Left) && !state.input.last_scan_code &&
                  !state.controls.pressed.pending() && !host.touch_controls().held(TouchButton::Jump),
                  "cut silently drops keyboard, pad, touch and responsive input");
            test::key(host, Key::Right, true, true);
            for (int i = 0; i < 6; ++i) host.advance(kFrame);
            check(!held(Key::Right) && !state.input.input_up && !state.input.input_fire &&
                  !state.input.input_left && !state.input.input_right, "stale repeat and taps do nothing after a cut");
            test::key(host, Key::Right, false);
            test::pad(host, PadInput::Left, false);
        }
        const auto press = [&](auto phase, u64 id) { test::pointer(host, {phase, id, jump.x, jump.y, true}); };
        press(PointerInput::Phase::down, 1);
        press(PointerInput::Phase::down, 2);
        press(PointerInput::Phase::cancel, 2);
        check(host.touch_controls().held(TouchButton::Jump), "a second finger cannot take or cancel Jump");
        press(PointerInput::Phase::cancel, 1);
        check(!host.touch_controls().held(TouchButton::Jump), "a cancelled finger makes no tap");
        run.store->active().touch = def::sdl::TouchControls::off;
        host.changed("touch_controls");
        press(PointerInput::Phase::down, 1);
        press(PointerInput::Phase::up, 1);
        host.advance(kFrame);
        check(!held(Key::Up) && !host.touch_controls().held(TouchButton::Jump), "Off disables gameplay touch");
    }

    {
        Run run(data, false, false);
        const auto& state = run.session->game().state();
        for (int i = 0; i < 8000 && !(state.active_surface == SceneKind::Gameplay && state.input_log.demo_playback); ++i)
            run.host->advance(kFrame);
        check(state.active_surface == SceneKind::Gameplay && state.input_log.demo_playback, "cut fixture reached the attract demo");
        using Phase = PointerInput::Phase;
        test::pointer(*run.host, {Phase::down, 1, 480, 200, true});
        test::pointer(*run.host, {Phase::up, 1, 480, 200, true});
        test::key(*run.host, Key::F10, true);
        test::key(*run.host, Key::F10, false);
        test::key(*run.host, Key::F10, true);
        test::key(*run.host, Key::F10, false);
        for (int i = 0; i < 15; ++i) run.host->advance(kFrame);
        check(state.active_surface == SceneKind::Gameplay && !state.input.last_scan_code &&
              state.input_log.demo_playback && state.per_life.outcome.game_end == GameEnd::None,
              "a tap before the menu cannot end the demo on resume");
    }

    // Run A: never paused. Right held from frame 30 to frame 90.
    Run a(data, false);
    // Run B: Right held from frame 30; at frame 90 the overlay opens, Right is released inside
    // it, Space and Enter are pressed (Enter stays held past the resume), five seconds of wall
    // time pass, the overlay closes.
    Run b(data, false);
    for (int i = 0; i < 250; ++i) {
        if (i == 30) {
            test::key(*a.host, Key::Right, true);
            test::key(*b.host, Key::Right, true);
        }
        if (i == 90) {
            test::key(*a.host, Key::Right, false);

            const LogicalTime t0 = b.now();
            const u64 clamped = b.session->stats().clamped;
            test::key(*b.host, Key::F10, true);
            check(test::sheet(*b.host, Host::Menu::Sheet::pause), "F10 opens pause");
            test::key(*b.host, Key::F10, false);
            test::key(*b.host, Key::Down, true);
            test::key(*b.host, Key::Down, false);
            test::key(*b.host, Key::Enter, true);
            test::key(*b.host, Key::Enter, false);
            test::key(*b.host, Key::Right, false);
            test::key(*b.host, Key::Space, true);
            test::key(*b.host, Key::Space, false);
            test::key(*b.host, Key::Enter, true);
            const std::vector<u32> frozen = picture(*b.host);
            for (int k = 0; k < 300; ++k) b.host->advance(kFrame);   // 4.8 s of wall time
            check(b.now() == t0, "logical time frozen while paused");
            check(picture(*b.host) == frozen, "picture frozen while paused");
            // A presentation edit while paused shows at once, at the same instant.
            b.store->active().mode = Mode::Widescreen;
            b.host->changed("mode");
            check(b.host->frame().width > 320 && b.now() == t0, "edit applies to the frozen picture");
            b.store->active().mode = Mode::Faithful;
            b.host->changed("mode");
            check(picture(*b.host) == frozen, "and back");
            test::key(*b.host, Key::Esc, true);   // closes the overlay; never reaches the game
            test::key(*b.host, Key::Esc, false);
            test::key(*b.host, Key::Esc, true);
            test::key(*b.host, Key::Esc, false);
            check(!b.host->paused() && !b.host->quit_requested(), "Esc closes the overlay");
            check(b.now() == t0, "closing takes no time");
            b.host->advance(kFrame);
            check(b.now() == t0 + kFrame && b.session->stats().clamped == clamped, "no catch-up after the pause");
            a.host->advance(kFrame);
            continue;
        }
        if (i == 150) test::key(*b.host, Key::Enter, false);   // pressed during the pause: never the game's
        a.host->advance(kFrame);
        b.host->advance(kFrame);
    }
    check(a.now() == b.now(), "same logical time");
    check(picture(*a.host) == picture(*b.host), "same game with and without the pause");

    // The pause dialog: Back opens it, Back again resumes; Quit asks the program to end.
    const LogicalTime t1 = b.now();
    const auto back = [](Host& host) {
        SDL_Event event{};
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.scancode = SDL_SCANCODE_AC_BACK;
        check(host.menu_event(event), "Android Back down is consumed");
        event.type = SDL_EVENT_KEY_UP;
        event.key.scancode = SDL_SCANCODE_AC_BACK;
        host.menu_event(event);
    };
    back(*b.host);
    check(test::sheet(*b.host, Host::Menu::Sheet::pause), "Back opens the pause dialog");
    b.host->advance(kFrame);
    check(b.now() == t1, "pause dialog freezes time");
    test::pad(*b.host, PadInput::Down, true);   // Settings
    test::pad(*b.host, PadInput::South, true);
    check(test::sheet(*b.host, Host::Menu::Sheet::settings), "Settings opens the overlay");
    test::pad(*b.host, PadInput::East, true);
    check(test::sheet(*b.host, Host::Menu::Sheet::pause) && !test::sheet(*b.host, Host::Menu::Sheet::settings), "closing the overlay returns to the dialog");
    test::key(*b.host, Key::Esc, true); test::key(*b.host, Key::Esc, false);
    check(!b.host->paused(), "Back resumes");
    test::pad(*b.host, PadInput::Guide, true);
    check(test::sheet(*b.host, Host::Menu::Sheet::pause), "Guide opens the pause dialog");
    test::pad(*b.host, PadInput::Up, true);   // Quit (wraps)
    test::key(*b.host, Key::Enter, true);
    check(b.host->quit_requested(), "Quit");

    // Touch, in a live game: the stick gives Right, a BASH tap gives one fire press.
    // A hot-plugged screen can show Menu without changing the game's controls setting.
    {
        Run late(data, false);
        const auto tap = [&](float x, float y, bool finger) {
            test::pointer(*late.host, {PointerInput::Phase::down, 7, x, y, finger});
            test::pointer(*late.host, {PointerInput::Phase::up, 7, x, y, finger});
        };
        tap(480, 360, false);
        check(late.host->ui().argb.empty(), "mouse does not enable touchscreen controls");
        tap(480, 360, true);
        const auto& menu = late.host->system_menu();
        const auto layer = late.host->ui();
        const int scale = ui_scale(960, 720, false);
        def::Canvas8 expected(&def::font8);
        expected.resize(960 / scale, 720 / scale);
        expected.paint(menu.draw());
        check(!late.host->paused() && menu.menu_control_visible() &&
              std::ranges::equal(layer.argb, expected.pixels()), "first contact reveals Menu alone");
        const auto corner = menu.control_bounds(def::sdl::menu_control);
        tap((corner.x + corner.w * .5f) * scale, (corner.y + corner.h * .5f) * scale, true);
        check(test::sheet(*late.host, Host::Menu::Sheet::pause), "Menu opens the pause dialog with controls off");
    }
    Run t(data, true);
    for (int i = 0; i < 600 && !t.host->touch_gameplay(); ++i) {
        if (i % 40 == 0) test::key(*t.host, Key::Space, true);   // through the level's start screen
        if (i % 40 == 10) test::key(*t.host, Key::Space, false);
        t.host->advance(kFrame);
    }
    check(t.host->touch_gameplay(), "touch in gameplay context");
    const TouchLayout l = t.host->touch_controls().layout();
    test::pointer(*t.host, {PointerInput::Phase::move, 7, 480, 40, true});
    const u64 idle = t.host->ui().version;
    check(t.host->ui().version == idle, "idle controls reuse the same picture");
    const TouchCircle& jump = l.button(TouchButton::Jump);
    test::pointer(*t.host, {PointerInput::Phase::down, 6, jump.x, jump.y, true});
    check(t.host->ui().version != idle, "JUMP lights up");
    test::pointer(*t.host, {PointerInput::Phase::up, 6, jump.x, jump.y, true});
    t.host->advance(kFrame);
    const u64 released = t.host->ui().version;
    check(released == idle + 2, "JUMP returns to its idle picture");
    PointerInput p;
    p.id = 7;
    p.finger = true;
    p.x = 200;
    p.y = 500;
    test::pointer(*t.host, p);
    const u64 planted = t.host->ui().version;
    check(planted != released, "stick appears");
    p.phase = PointerInput::Phase::move;
    p.x += l.stick.r;
    test::pointer(*t.host, p);
    check(t.host->ui().version != planted, "stick knob moves");
    const LogicalTime before = t.now();
    for (int i = 0; i < 60; ++i) t.host->advance(kFrame);
    check(t.now() > before, "touch run advances");
    p.phase = PointerInput::Phase::up;
    test::pointer(*t.host, p);
    const auto controls = t.host->ui().argb;
    const std::vector<u32> before_pause(controls.begin(), controls.end());
    // The pause corner pauses.
    PointerInput corner;
    corner.id = 8;
    corner.finger = true;
    const auto menu_bounds = t.host->system_menu().control_bounds(def::sdl::menu_control);
    const int scale = ui_scale(960, 720, true);
    corner.x = (menu_bounds.x + menu_bounds.w * .5f) * scale;
    corner.y = (menu_bounds.y + menu_bounds.h * .5f) * scale;
    test::pointer(*t.host, corner);
    corner.phase = PointerInput::Phase::up;
    test::pointer(*t.host, corner);
    check(test::sheet(*t.host, Host::Menu::Sheet::pause), "pause corner opens the dialog");
    const u64 paused = t.host->ui().version;
    test::key(*t.host, Key::Esc, true); test::key(*t.host, Key::Esc, false);
    test::pointer(*t.host, {PointerInput::Phase::move, 7, 480, 40, true});
    const auto resumed = t.host->ui();
    check(resumed.version != paused && std::vector<u32>(resumed.argb.begin(), resumed.argb.end()) == before_pause,
          "resume restores the identical controls after the dialog used their canvas");
    p = {PointerInput::Phase::down, 20, 200, 500, true};
    test::pointer(*t.host, p);
    check(t.host->touch_controls().stick_active(), "stick held before resize");
    t.host->set_window(720, 960);
    check(!t.host->touch_controls().stick_active(), "resize releases the old stick contact");
    t.host->set_window(960, 720);
    auto& touch = *t.store->layout();
    touch.begin();
    touch.toggle(unsigned(TouchPart::Stick));
    touch.finish(true);
    t.host->set_window(960, 720);
    test::pointer(*t.host, p);
    p.phase = PointerInput::Phase::move;
    p.x += 130;
    test::pointer(*t.host, p);
    check(!t.host->touch_controls().stick_active(), "a hidden floating stick cannot steer");
    t.host->open_touch_editor();
    t.host->system_menu().edit(Host::Menu::Tool::reset_all);
    t.host->system_menu().edit(Host::Menu::Tool::fixed_stick);
    t.host->system_menu().edit(Host::Menu::Tool::apply);
    t.host->set_window(720, 960);
    const auto home = t.host->touch_controls().layout().stick;
    test::pointer(*t.host, {PointerInput::Phase::down, 40, home.x, home.y, true}, 720, 960);
    test::pointer(*t.host, {PointerInput::Phase::move, 40, home.x + home.r, home.y, true}, 720, 960);
    t.host->advance(kFrame);
    check(t.host->touch_controls().stick_active() &&
          t.session->game().state().input.key_down_table[key_index(Key::Right)],
          "the fixed stick steers from its rotated home");
    test::pointer(*t.host, {PointerInput::Phase::up, 40, home.x + home.r, home.y, true}, 720, 960);
    t.host->advance(kFrame);
    touch.begin(); touch.reset(); touch.finish(true);
    t.host->set_window(960, 720);
    // The released Menu target is hidden and inactive while the sheet is open.
    corner.phase = PointerInput::Phase::down;
    test::pointer(*t.host, corner);
    corner.phase = PointerInput::Phase::up;
    test::pointer(*t.host, corner);
    check(test::sheet(*t.host, Host::Menu::Sheet::pause), "the press that opened it does not close it");
    corner.phase = PointerInput::Phase::down;
    test::pointer(*t.host, corner);
    corner.phase = PointerInput::Phase::up;
    test::pointer(*t.host, corner);
    check(t.host->paused(), "the hidden Menu corner cannot close the dialog");
    test::key(*t.host, Key::Esc, true); test::key(*t.host, Key::Esc, false);
    // LOOK: offered to a hero at rest, and it moves the view; not offered while he runs.
    const auto look_shown = [&] { return t.host->touch_controls().shown(TouchButton::Look); };
    for (int i = 0; i < 240; ++i) t.host->advance(kFrame);
    check(look_shown(), "LOOK is offered at rest");
    const TouchCircle& look = l.button(TouchButton::Look);
    const auto view = [&] { return t.session->game().state().camera.camera_col; };
    const auto from = view();
    test::pointer(*t.host, {PointerInput::Phase::down, 9, look.x, look.y});
    for (int i = 0; i < 90; ++i) t.host->advance(kFrame);
    check(view() != from, "LOOK moves the view");
    test::pointer(*t.host, {PointerInput::Phase::up, 9, look.x, look.y});
    test::pointer(*t.host, {PointerInput::Phase::down, 7, 200, 500});
    test::pointer(*t.host, {PointerInput::Phase::move, 7, 200 + l.stick.r, 500});
    for (int i = 0; i < 60; ++i) t.host->advance(kFrame);
    check(!look_shown(), "no LOOK while he runs");
    test::pointer(*t.host, {PointerInput::Phase::up, 7, 200, 500});
    // The editor of the buttons, from the dialog: JUMP to another place, which counts in play and is saved.
    const auto finger = [&](PointerInput::Phase phase, float x, float y) { test::pointer(*t.host, {phase, 31, x, y, true}); };
    const auto tap_editor = [&](Host::Menu::Tool b) {
        const def::Box r = t.host->system_menu().tool_bounds(b);
        const float k = float(ui_scale(960, 720, true)), x = static_cast<float>(r.x + r.w / 2) * k, y = static_cast<float>(r.y + r.h / 2) * k;
        finger(PointerInput::Phase::down, x, y);
        finger(PointerInput::Phase::up, x, y);
    };
    t.host->open_pause();
    check(test::sheet(*t.host, Host::Menu::Sheet::pause), "the dialog again");
    t.host->open_touch_editor();
    check(test::sheet(*t.host, Host::Menu::Sheet::touch) && t.host->paused() && !test::sheet(*t.host, Host::Menu::Sheet::pause), "the editor instead of the dialog");
    const LogicalTime frozen = t.now();
    finger(PointerInput::Phase::down, jump.x, jump.y);
    test::pointer(*t.host, {PointerInput::Phase::up, 32, jump.x, jump.y, true});
    check(test::sheet(*t.host, Host::Menu::Sheet::touch), "a second finger cannot finish the captured drag");
    finger(PointerInput::Phase::move, 500, 600);
    finger(PointerInput::Phase::up, 500, 600);
    t.host->advance(kFrame);
    check(t.now() == frozen, "the game stands still");
    tap_editor(Host::Menu::Tool::apply);
    check(!test::sheet(*t.host, Host::Menu::Sheet::touch) && test::sheet(*t.host, Host::Menu::Sheet::pause), "Done leads back to the dialog");
    check(t.store->layout()->anchors()[0] != default_touch_spot(TouchPart::Jump), "and saves");
    test::key(*t.host, Key::Esc, true); test::key(*t.host, Key::Esc, false);
    finger(PointerInput::Phase::down, 500, 600);
    check(t.host->touch_controls().held(TouchButton::Jump), "JUMP is where it was put");
    finger(PointerInput::Phase::up, 500, 600);
    // Cancel; and the keys of the pause: Back keeps what was done.
    t.host->open_pause();
    t.host->open_touch_editor();
    const auto kept = std::vector<TouchSpot>(t.store->layout()->anchors().begin(), t.store->layout()->anchors().end());
    t.host->ui();
    tap_editor(Host::Menu::Tool::mirror);
    tap_editor(Host::Menu::Tool::cancel);
    check(test::sheet(*t.host, Host::Menu::Sheet::pause) && std::ranges::equal(t.store->layout()->anchors(), kept), "Cancel");
    // PAUSE is the game's own key P.
    t.store->layout()->begin();
    t.store->layout()->toggle(unsigned(TouchPart::Pause));
    t.store->layout()->finish(true);
    test::key(*t.host, Key::Esc, true); test::key(*t.host, Key::Esc, false);
    t.host->set_window(960, 720);
    for (int i = 0; i < 120; ++i) t.host->advance(kFrame);
    const TouchCircle pause = t.host->touch_controls().layout().button(TouchButton::Pause);
    const auto still = [&] { return t.session->game().state().flow.frame == FramePhase::PauseReleased; };
    for (const bool stops : {true, false}) {
        finger(PointerInput::Phase::down, pause.x, pause.y);
        for (int i = 0; i < 10; ++i) t.host->advance(kFrame);
        finger(PointerInput::Phase::up, pause.x, pause.y);
        for (int i = 0; i < 20; ++i) t.host->advance(kFrame);
        check(still() == stops && t.host->touch_gameplay(), stops ? "PAUSE stops the game" : "and lets it go on");
    }
    // Giving up the life costs one, ending the game leads to the menu; both from the dialog.
    const auto choose = [&](std::string_view item) {
        t.host->open_pause();
        const auto& menu = t.host->system_menu();
        check(menu.bounds(item).w > 0, "the dialog offers it");
        for (int i = 0; i < 10 && menu.selected() != item; ++i) {
            test::key(*t.host, Key::Down, true);
            test::key(*t.host, Key::Down, false);
        }
        check(menu.selected() == item, "select by stable ID");
        test::key(*t.host, Key::Enter, true);
        test::key(*t.host, Key::Enter, false);
        check(!t.host->paused(), "and the game goes on");
    };
    const auto lives = [&] { return static_cast<int>(t.session->game().state().game.lives); };
    const int had = lives();
    choose("lose_life");
    for (int i = 0; i < 400; ++i) t.host->advance(kFrame);
    check(lives() == had - 1 && t.host->touch_gameplay(), "one life less, and the level again");
    choose("end_game");
    for (int i = 0; i < 3000 && t.host->touch_gameplay(); ++i) t.host->advance(kFrame);
    check(!t.host->touch_gameplay(), "the game is over");
    t.host->open_pause();
    check(t.host->system_menu().bounds("lose_life").w == 0, "nothing to give up outside a game");
    test::key(*t.host, Key::Esc, true); test::key(*t.host, Key::Esc, false);
    const int width = t.host->ui().width;
    t.host->set_window(1080, 720);
    check(t.host->ui().width != width, "touch picture follows window size");

    // Touch, from the start of the program: taps pass the start-up screens, the menu's ENTER CODE
    // button opens the code screen, the keypad types into its boxes.
    {
        Run c(data, false, false);
        const auto tap = [&](float x, float y) {
            PointerInput d;
            d.id = 21;
            d.x = x;
            d.y = y;
            d.finger = true;
            test::pointer(*c.host, d);
            test::pointer(*c.host, {PointerInput::Phase::down, 22, x, y, true});
            test::pointer(*c.host, {PointerInput::Phase::cancel, 22, x, y, true});
            d.phase = PointerInput::Phase::up;
            test::pointer(*c.host, d);
        };
        const auto run = [&](int frames) {
            for (int i = 0; i < frames; ++i) c.host->advance(kFrame);
        };
        for (int i = 0; i < 6000 && !c.host->touch_menu(); ++i) {
            if (i % 60 == 30) tap(480, 200);
            c.host->advance(kFrame);
        }
        check(c.host->touch_menu(), "the menu appears with Touch Controls Off");
        run(150);   // the fade-in ends; the menu reads keys
        check(c.host->touch_menu(), "the menu waits");
        const TouchButtonRect button = menu_code_button(960, 720);
        tap(button.x + button.w / 2, button.y + button.h / 2);
        for (int i = 0; i < 1500 && !c.host->touch_code_entry(); ++i) c.host->advance(kFrame);
        check(c.host->touch_code_entry(), "ENTER CODE opens the code screen");
        run(120);
        const CodeKeypad pad = code_keypad(960, 720);
        const auto press = [&](int digit) {
            tap(pad.x0 + (static_cast<float>(digit % kCodeKeypadColumns) + 0.5f) * pad.key_w,
                pad.y0 + (static_cast<float>(digit / kCodeKeypadColumns) + 0.5f) * pad.key_h);
            run(30);
        };
        press(0xA);
        press(6);
        const auto& box = c.session->game().scene().screen.scroll.code_box;
        // The menu's "2" is not typed (GameConfig::consume_map_opening_key): the boxes start empty.
        const bool typed = box[0] == 'A' && box[1] == '6' && box[2] == '[' && box[3] == '[';
        check(typed, "the keypad types into the boxes");
        if (!typed) std::printf("  boxes: %c%c%c%c\n", box[0], box[1], box[2], box[3]);
        check(c.host->touch_code_entry(), "still on the code screen");

        // The other two digits make a wrong code. It is shown for two seconds, then the boxes are
        // empty again on the same screen; taps beside the keypad change nothing.
        const auto& ring = c.session->game().scene().screen.scroll;
        const auto active = [&](std::size_t slot) { return (c.session->game().state().audio.resource_flags[slot] & 1) != 0; };
        constexpr std::size_t kCodeMusic = 1, kTitleMusic = 3;
        press(0);
        press(0);
        check(ring.code_state == 1, "a wrong code is shown");
        tap(480, 300);
        run(200);
        tap(480, 300);
        run(200);
        check(c.host->touch_code_entry() && ring.code_state == 0 && box[0] == '[', "after it the same screen, empty, and taps beside the keys do nothing");
        check(active(kCodeMusic) && !active(kTitleMusic), "with its own music");

        // BACK, while a wrong code is shown: it leaves as soon as the screen reads keys again, and
        // the menu it leads to starts no game.
        const TouchButtonRect leave = code_back_button(c.host->touch_controls().layout());
        const auto to_code_screen = [&] {
            tap(button.x + button.w / 2, button.y + button.h / 2);
            for (int i = 0; i < 1500 && !c.host->touch_code_entry(); ++i) c.host->advance(kFrame);
            run(120);
            return c.host->touch_code_entry();
        };
        for (int i = 0; i < 4; ++i) press(0);
        check(ring.code_state == 1, "a wrong code again");
        tap(leave.x + leave.w / 2, leave.y + leave.h / 2);
        run(250);
        check(c.host->touch_menu(), "BACK leads to the menu, also from a wrong code");
        check(active(kCodeMusic) && !active(kTitleMusic), "with the code screen's music, as in the original");
        run(300);
        check(c.host->touch_menu(), "and which stays");

        // The device's Back does the same.
        check(to_code_screen(), "the code screen again");
        back(*c.host);
        check(!c.host->paused(), "Back opens no dialog on the code screen");
        run(250);
        check(c.host->touch_menu(), "Back leads to the menu");
    }

    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("app pause tests passed\n");
    return 0;
}
