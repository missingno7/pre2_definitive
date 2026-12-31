// The pause freezes the game: a real GameSession behind a Host, started at level 0.
//
//  - While the overlay (or the pause dialog) is open, wall time passes but logical time does
//    not; closing it continues from the same instant with no catch-up burst.
//  - No key reaches the game while paused: a run that pauses (and presses and releases keys in
//    the overlay meanwhile) gives the same game as one that never paused, when the key held into
//    the pause is released at the resume instant in the other run.
//  - The presenter: with faithful settings the presented picture equals the faithful one; a
//    presentation edit during the pause changes the frozen picture and nothing else.
//
// Usage: pre2-app-pause-test [game-data-folder] (default: $PRE2_GAME_DATA). Exit 0 = pass, 2 = no data.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "app/game_session.hpp"
#include "app/host.hpp"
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
    std::unique_ptr<SettingsStore> store;
    std::unique_ptr<Host> host;
    Run(const std::filesystem::path& data, bool touch, bool direct = true) {
        SessionOptions so;
        if (direct) so.direct_start = Game::DirectStart{0, false};
        session = std::make_unique<GameSession>(data, program_config(), so);
        store = std::make_unique<SettingsStore>(std::filesystem::path{}, default_settings(false));
        HostOptions ho;
        ho.touch = touch;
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

    // Run A: never paused. Right held from frame 30 to frame 90.
    Run a(data, false);
    // Run B: Right held from frame 30; at frame 90 the overlay opens, Right is released inside
    // it, Space and Enter are pressed (Enter stays held past the resume), five seconds of wall
    // time pass, the overlay closes.
    Run b(data, false);
    for (int i = 0; i < 250; ++i) {
        if (i == 30) {
            a.host->key(Key::Right, true);
            b.host->key(Key::Right, true);
        }
        if (i == 90) {
            a.host->key(Key::Right, false);

            const LogicalTime t0 = b.now();
            const u64 clamped = b.session->stats().clamped;
            b.host->key(Key::F10, true);
            check(b.host->paused() && b.host->overlay().is_open(), "F10 opens the overlay");
            b.host->key(Key::F10, false);
            // To the Window tab: the keys below then act on its first row (fullscreen), which
            // does not change the picture.
            b.host->key(Key::Tab, true);
            b.host->key(Key::Tab, false);
            b.host->key(Key::Right, false);
            b.host->key(Key::Space, true);
            b.host->key(Key::Space, false);
            b.host->key(Key::Enter, true);
            const std::vector<u32> frozen = picture(*b.host);
            for (int k = 0; k < 300; ++k) b.host->advance(kFrame);   // 4.8 s of wall time
            check(b.now() == t0, "logical time frozen while paused");
            check(picture(*b.host) == frozen, "picture frozen while paused");
            // A presentation edit while paused shows at once, at the same instant.
            b.store->active().mode = Mode::Widescreen;
            b.host->changed(SettingId::Mode);
            check(b.host->frame().width > 320 && b.now() == t0, "edit applies to the frozen picture");
            b.store->active().mode = Mode::Faithful;
            b.host->changed(SettingId::Mode);
            check(picture(*b.host) == frozen, "and back");
            b.host->key(Key::Esc, true);   // closes the overlay; never reaches the game
            b.host->key(Key::Esc, false);
            check(!b.host->paused() && !b.host->quit_requested(), "Esc closes the overlay");
            check(b.now() == t0, "closing takes no time");
            b.host->advance(kFrame);
            check(b.now() == t0 + kFrame && b.session->stats().clamped == clamped, "no catch-up after the pause");
            a.host->advance(kFrame);
            continue;
        }
        if (i == 150) b.host->key(Key::Enter, false);   // pressed during the pause: never the game's
        a.host->advance(kFrame);
        b.host->advance(kFrame);
    }
    check(a.now() == b.now(), "same logical time");
    check(picture(*a.host) == picture(*b.host), "same game with and without the pause");

    // The pause dialog: Back opens it, Back again resumes; Quit asks the program to end.
    const LogicalTime t1 = b.now();
    b.host->back();
    check(b.host->pause_menu().is_open(), "Back opens the pause dialog");
    b.host->advance(kFrame);
    check(b.now() == t1, "pause dialog freezes time");
    b.host->pad(PadInput::Down, true);   // Settings
    b.host->pad(PadInput::South, true);
    check(b.host->overlay().is_open(), "Settings opens the overlay");
    b.host->pad(PadInput::East, true);
    check(b.host->pause_menu().is_open() && !b.host->overlay().is_open(), "closing the overlay returns to the dialog");
    b.host->back();
    check(!b.host->paused(), "Back resumes");
    b.host->pad(PadInput::Guide, true);
    check(b.host->pause_menu().is_open(), "Guide opens the pause dialog");
    b.host->pad(PadInput::Up, true);   // Quit (wraps)
    b.host->key(Key::Enter, true);
    check(b.host->quit_requested(), "Quit");

    // Touch, in a live game: the stick gives Right, a BASH tap gives one fire press.
    // A hot-plugged screen may report its first contact after startup.
    // The revealing tap must not also press the pause button.
    {
        Run late(data, false);
        const auto corner = touch_layout(960, 720).menu;
        const auto tap = [&](bool finger) {
            late.host->pointer({PointerInput::Phase::down, 7, corner.x, corner.y, finger});
            late.host->pointer({PointerInput::Phase::up, 7, corner.x, corner.y, finger});
        };
        tap(false);
        check(late.host->ui().argb.empty(), "mouse does not enable touchscreen controls");
        tap(true);
        check(!late.host->paused() && !late.host->ui().argb.empty(), "first contact reveals touch controls");
        tap(true);
        check(late.host->pause_menu().is_open(), "next contact activates the touch control");
    }
    Run t(data, true);
    for (int i = 0; i < 600 && !t.host->touch_gameplay(); ++i) {
        if (i % 40 == 0) t.host->key(Key::Space, true);   // through the level's start screen
        if (i % 40 == 10) t.host->key(Key::Space, false);
        t.host->advance(kFrame);
    }
    check(t.host->touch_gameplay(), "touch in gameplay context");
    const TouchLayout l = touch_layout(960, 720);
    const u64 idle = t.host->ui().version;
    check(t.host->ui().version == idle, "idle controls reuse the same picture");
    const TouchCircle& jump = l.button(TouchButton::Jump);
    t.host->pointer({PointerInput::Phase::down, 6, jump.x, jump.y});
    check(t.host->ui().version != idle, "JUMP lights up");
    t.host->pointer({PointerInput::Phase::up, 6, jump.x, jump.y});
    t.host->advance(kFrame);
    const u64 released = t.host->ui().version;
    check(released == idle + 2, "JUMP returns to its idle picture");
    PointerInput p;
    p.id = 7;
    p.x = 200;
    p.y = 500;
    t.host->pointer(p);
    const u64 planted = t.host->ui().version;
    check(planted != released, "stick appears");
    p.phase = PointerInput::Phase::move;
    p.x += l.stick.r;
    t.host->pointer(p);
    check(t.host->ui().version != planted, "stick knob moves");
    const LogicalTime before = t.now();
    for (int i = 0; i < 60; ++i) t.host->advance(kFrame);
    check(t.now() > before, "touch run advances");
    p.phase = PointerInput::Phase::up;
    t.host->pointer(p);
    const auto controls = t.host->ui().argb;
    const std::vector<u32> before_pause(controls.begin(), controls.end());
    // The pause corner pauses.
    PointerInput corner;
    corner.id = 8;
    corner.x = l.menu.x;
    corner.y = l.menu.y;
    t.host->pointer(corner);
    check(t.host->pause_menu().is_open(), "pause corner opens the dialog");
    const u64 paused = t.host->ui().version;
    t.host->back();
    const auto resumed = t.host->ui();
    check(resumed.version != paused && std::vector<u32>(resumed.argb.begin(), resumed.argb.end()) == before_pause,
          "resume restores the identical controls after the dialog used their canvas");
    // The same corner closes the dialog again.
    t.host->pointer(corner);
    corner.phase = PointerInput::Phase::up;
    t.host->pointer(corner);
    check(t.host->pause_menu().is_open(), "the press that opened it does not close it");
    corner.phase = PointerInput::Phase::down;
    t.host->pointer(corner);
    corner.phase = PointerInput::Phase::up;
    t.host->pointer(corner);
    check(!t.host->paused(), "the menu corner closes the dialog");
    // LOOK: offered to a hero at rest, and it moves the view; not offered while he runs.
    const auto look_shown = [&] { return t.host->touch_controls().shown(TouchButton::Look); };
    for (int i = 0; i < 240; ++i) t.host->advance(kFrame);
    check(look_shown(), "LOOK is offered at rest");
    const TouchCircle& look = l.button(TouchButton::Look);
    const auto view = [&] { return t.session->game().state().camera.camera_col; };
    const auto from = view();
    t.host->pointer({PointerInput::Phase::down, 9, look.x, look.y});
    for (int i = 0; i < 90; ++i) t.host->advance(kFrame);
    check(view() != from, "LOOK moves the view");
    t.host->pointer({PointerInput::Phase::up, 9, look.x, look.y});
    t.host->pointer({PointerInput::Phase::down, 7, 200, 500});
    t.host->pointer({PointerInput::Phase::move, 7, 200 + l.stick.r, 500});
    for (int i = 0; i < 60; ++i) t.host->advance(kFrame);
    check(!look_shown(), "no LOOK while he runs");
    t.host->pointer({PointerInput::Phase::up, 7, 200, 500});
    // The editor of the buttons, from the dialog: JUMP to another place, which counts in play and is saved.
    const auto finger = [&](PointerInput::Phase phase, float x, float y) { t.host->pointer({phase, 31, x, y}); };
    const auto tap_editor = [&](TouchEditor::Button b) {
        const UiLayer u = t.host->ui();   // drawn: the buttons have their places
        const def::Box r = t.host->touch_editor().button_rect(b);
        const float k = 960.0f / static_cast<float>(u.width), x = static_cast<float>(r.x + r.w / 2) * k, y = static_cast<float>(r.y + r.h / 2) * k;
        finger(PointerInput::Phase::down, x, y);
        finger(PointerInput::Phase::up, x, y);
    };
    t.host->back();
    check(t.host->pause_menu().is_open(), "the dialog again");
    t.host->open_touch_editor();
    check(t.host->touch_editor().is_open() && t.host->paused() && !t.host->pause_menu().is_open(), "the editor instead of the dialog");
    const LogicalTime frozen = t.now();
    finger(PointerInput::Phase::down, jump.x, jump.y);
    t.host->pointer({PointerInput::Phase::up, 32, jump.x, jump.y});
    check(t.host->touch_editor().is_open(), "a second finger cannot finish the captured drag");
    finger(PointerInput::Phase::move, 500, 600);
    finger(PointerInput::Phase::up, 500, 600);
    t.host->advance(kFrame);
    check(t.now() == frozen, "the game stands still");
    tap_editor(TouchEditor::Button::Done);
    check(!t.host->touch_editor().is_open() && t.host->pause_menu().is_open(), "Done leads back to the dialog");
    check(t.store->active().touch.spots[0] != default_touch_spot(TouchPart::Jump) && t.store->saved().values.touch == t.store->active().touch, "and saves");
    t.host->back();
    finger(PointerInput::Phase::down, 500, 600);
    check(t.host->touch_controls().held(TouchButton::Jump), "JUMP is where it was put");
    finger(PointerInput::Phase::up, 500, 600);
    // Cancel; and the keys of the pause: Back keeps what was done.
    t.host->back();
    t.host->open_touch_editor();
    const TouchArrangement kept = t.store->active().touch;
    t.host->ui();
    tap_editor(TouchEditor::Button::LeftHanded);
    tap_editor(TouchEditor::Button::Cancel);
    check(t.host->pause_menu().is_open() && t.store->active().touch == kept, "Cancel");
    // PAUSE is the game's own key P.
    t.store->active().touch.spots[static_cast<std::size_t>(TouchPart::Pause)].hidden = false;
    t.host->back();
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
    const auto choose = [&](UiAction::Kind item) {
        t.host->back();
        const PauseMenu& menu = t.host->pause_menu();
        int at = 0;
        while (at < menu.item_count() && menu.item_at(at).kind != item) ++at;
        check(at < menu.item_count(), "the dialog offers it");
        for (int i = 0; i < at; ++i) {
            t.host->key(Key::Down, true);
            t.host->key(Key::Down, false);
        }
        t.host->key(Key::Enter, true);
        t.host->key(Key::Enter, false);
        check(!t.host->paused(), "and the game goes on");
    };
    const auto lives = [&] { return static_cast<int>(t.session->game().state().game.lives); };
    const int had = lives();
    choose(UiAction::Kind::LoseLife);
    for (int i = 0; i < 400; ++i) t.host->advance(kFrame);
    check(lives() == had - 1 && t.host->touch_gameplay(), "one life less, and the level again");
    choose(UiAction::Kind::EndGame);
    for (int i = 0; i < 3000 && t.host->touch_gameplay(); ++i) t.host->advance(kFrame);
    check(!t.host->touch_gameplay(), "the game is over");
    t.host->back();
    bool gives_up = false;
    for (int i = 0; i < t.host->pause_menu().item_count(); ++i) gives_up = gives_up || t.host->pause_menu().item_at(i).kind == UiAction::Kind::LoseLife;
    check(!gives_up, "nothing to give up outside a game");
    t.host->back();
    const int width = t.host->ui().width;
    t.host->set_window(1080, 720);
    check(t.host->ui().width != width, "touch picture follows window size");

    // Touch, from the start of the program: taps pass the start-up screens, the menu's ENTER CODE
    // button opens the code screen, the keypad types into its boxes.
    {
        Run c(data, true, false);
        const auto tap = [&](float x, float y) {
            PointerInput d;
            d.id = 21;
            d.x = x;
            d.y = y;
            c.host->pointer(d);
            d.phase = PointerInput::Phase::up;
            c.host->pointer(d);
        };
        const auto run = [&](int frames) {
            for (int i = 0; i < frames; ++i) c.host->advance(kFrame);
        };
        for (int i = 0; i < 6000 && !c.host->touch_menu(); ++i) {
            if (i % 60 == 30) tap(480, 200);
            c.host->advance(kFrame);
        }
        check(c.host->touch_menu(), "taps reach the menu");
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
        // The menu's "2" is not typed (GameConfig::load_outlasts_key): the boxes start empty.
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
        c.host->back();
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
