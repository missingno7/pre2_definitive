// The whole program with nothing but a gamepad: from the title screens to the menu, a level code
// typed on the pad's keypad, play, the pause dialog, the settings and new buttons. Also the
// keyboard with other keys, and what touch controls do when a gamepad is used.
//
// Usage: pre2-app-gamepad-test <game folder>. Exit 0 = pass.
#include <cstdio>
#include <filesystem>
#include <memory>
#include <vector>

#include "app/controls.hpp"
#include "app/game_session.hpp"
#include "app/host.hpp"
#include "sdl_host_input.hpp"
#include "app/settings.hpp"

namespace {

using namespace pre2;
using namespace pre2::app;

constexpr LogicalDuration kFrame = LogicalDuration::from_ns(16'666'667);
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}

struct Run {
    std::unique_ptr<GameSession> session;
    std::unique_ptr<Configuration> store;
    std::unique_ptr<Host> host;
    PadStyle style = PadStyle::Xbox;
    explicit Run(const std::filesystem::path& data, bool level, HostOptions ho = {}) {
        SessionOptions so;
        if (level) so.direct_start = Game::DirectStart{0, false};
        session = std::make_unique<GameSession>(data, program_config(), so);
        store = std::unique_ptr<Configuration>(new Configuration(configuration({}, default_settings(false))));
        host = std::make_unique<Host>(*session, *store, ho);
        host->set_window(960, 600);
    }
    void frames(int n) {
        for (int i = 0; i < n; ++i) host->advance(kFrame);
    }
    void down(PadInput p) { test::pad(*host, p, true, style); }
    void up(PadInput p) { test::pad(*host, p, false, style); }
    void press(PadInput p, int hold = 6) {
        down(p);
        frames(hold);
        up(p);
        frames(hold);
    }
    const GameState& state() const { return session->game().state(); }
    const InputState& input() const { return state().input; }
    bool key(Key k) const { return input().key_down_table[key_index(k)] != 0; }
    int x() const { return static_cast<int>(state().slots.player.x); }
    int y() const { return static_cast<int>(state().slots.player.y); }
    // To where the hero stands in the level and can be moved.
    void to_play() {
        for (int i = 0; i < 40 && !host->touch_gameplay(); ++i) press(PadInput::South, 15);
        frames(120);
        check(host->touch_gameplay(), "in play");
    }
};

void from_the_start(const std::filesystem::path& data) {
    Run r(data, false);
    for (int i = 0; i < 400 && !r.host->touch_menu(); ++i) r.press(PadInput::South, 15);
    check(r.host->touch_menu(), "A leads through the title screens to the menu");
    r.frames(150);
    check(r.host->touch_menu() && r.host->ui().width > 0, "which shows the gamepad's hints");
    test::key(*r.host, Key::ScrollLock, true);
    test::key(*r.host, Key::ScrollLock, false);
    check(r.host->ui().width == 0, "but not to a player at the keyboard");
    r.press(PadInput::North);
    check(r.host->level_select().is_open(), "Y: continue from a level");
    r.press(PadInput::East);
    check(!r.host->paused() && r.host->touch_menu(), "B: back");
    r.press(PadInput::West);
    for (int i = 0; i < 100 && !r.host->touch_code_entry(); ++i) r.frames(15);
    check(r.host->touch_code_entry(), "X: the code screen");
    r.frames(120);
    const auto& box = r.session->game().scene().screen.scroll.code_box;
    // From 0 to B: once down, three to the right (8 9 A B); then to 5: up and two to the right.
    r.press(PadInput::Down, 15);
    for (int i = 0; i < 3; ++i) r.press(PadInput::StickRight, 15);
    r.press(PadInput::South, 15);
    r.press(PadInput::Up, 15);
    for (int i = 0; i < 2; ++i) r.press(PadInput::Right, 15);
    r.press(PadInput::South, 15);
    check(box[0] == 'B' && box[1] == '5' && box[2] == '[', "a code typed with the d-pad");
    if (box[0] != 'B' || box[1] != '5') std::printf("  boxes: %c%c%c%c\n", box[0], box[1], box[2], box[3]);
    r.press(PadInput::East, 15);
    for (int i = 0; i < 100 && r.host->touch_code_entry(); ++i) r.frames(15);
    check(!r.host->touch_code_entry(), "B leaves the code screen");
}

void in_a_level(const std::filesystem::path& data) {
    Run r(data, true);
    r.to_play();
    int from = r.x();
    r.down(PadInput::StickRight);
    r.frames(40);
    r.up(PadInput::StickRight);
    check(r.x() > from, "the stick moves him");
    r.frames(60);
    // The stick pushed up aims; A jumps; the d-pad's up is the original's.
    const int ground = r.y();
    const auto jumps = [&](PadInput p) {
        int top = r.y();
        r.down(p);
        for (int i = 0; i < 40; ++i) {
            r.frames(1);
            top = std::min(top, r.y());
        }
        r.up(p);
        r.frames(90);
        return top < ground - 10;
    };
    check(!jumps(PadInput::StickUp), "the stick alone does not jump");
    check(jumps(PadInput::South), "A jumps");
    check(jumps(PadInput::Up), "the d-pad jumps");
    r.store->active().stick_jumps = true;
    check(jumps(PadInput::StickUp), "the stick jumps when it is set to");
    r.store->active().stick_jumps = false;
    r.down(PadInput::StickUp);
    r.down(PadInput::West);
    check(r.key(Key::Up) && r.key(Key::Space), "stick up with X: a strike upwards");
    r.frames(10);
    check(r.y() == ground, "from the ground");
    r.up(PadInput::West);
    r.up(PadInput::StickUp);
    check(!r.key(Key::Up) && !r.key(Key::Space), "let go");
    r.frames(60);
    r.press(PadInput::East, 10);
    check(r.y() == ground, "B strikes upwards, too");
    // Two gamepads: a button is let go when the last one lets go.
    test::pad(*r.host, PadInput::Right, true, PadStyle::Xbox, 0);
    test::pad(*r.host, PadInput::Right, true, PadStyle::PlayStation, 1);
    test::pad(*r.host, PadInput::Right, false, PadStyle::Xbox, 0);
    check(r.key(Key::Right), "the other one still holds it");
    test::pad(*r.host, PadInput::Right, false, PadStyle::PlayStation, 1);
    check(!r.key(Key::Right), "now nobody");

    // Start opens the dialog, and nothing pressed there reaches the game.
    r.down(PadInput::Right);
    r.press(PadInput::Start);
    check(test::sheet(*r.host, Host::Menu::Sheet::pause), "Start opens the dialog");
    r.up(PadInput::Right);
    r.press(PadInput::Down);
    check(r.host->system_menu().selected() == "settings", "one press, one step");
    r.press(PadInput::Down, 60);   // held for a second
    check(r.host->system_menu().selected() != "touch_layout", "held: it goes on");
    while (r.host->system_menu().selected() != "settings") r.press(PadInput::Down);
    r.press(PadInput::South);
    check(test::sheet(*r.host, Host::Menu::Sheet::settings), "to the settings");
    // A new button for the jump: choose the row, press A, press the button.
    r.press(PadInput::LeftShoulder);
    check(r.host->system_menu().page() == "touch", "LB wraps to Touch");
    r.press(PadInput::LeftShoulder);
    check(r.host->system_menu().page() == "gamepad" && r.host->system_menu().selected() == "jump", "LB: the gamepad's page");
    r.down(PadInput::RightTrigger);
    SDL_Event lost{};
    lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    r.host->menu_event(lost);
    // The device supplies no neutral on focus loss. A new capture still sees the next squeeze.
    r.press(PadInput::South);
    check(r.host->system_menu().capturing(), "it waits for a button after focus loss");
    r.press(PadInput::RightTrigger);
    check(!r.host->system_menu().capturing() && button_action(r.host->settings(), PadSlot::RightTrigger) == Action::Jump &&
              button_action(r.host->settings(), PadSlot::South) == Action::Strike,
          "RT jumps, A has what RT had");
    r.press(PadInput::East);
    r.press(PadInput::Start);
    check(!r.host->paused(), "back in the game");
    check(!r.key(Key::Right), "what was let go in the menu is let go");
    r.frames(90);
    from = r.y();
    int top = from;
    r.down(PadInput::RightTrigger);
    for (int i = 0; i < 40; ++i) {
        r.frames(1);
        top = std::min(top, r.y());
    }
    r.up(PadInput::RightTrigger);
    check(top < from - 10, "RT jumps in the game");
    r.frames(90);
    // Unplugged: the game waits. Not when the player is at the keyboard.
    r.host->pad_removed();
    check(test::sheet(*r.host, Host::Menu::Sheet::pause), "an unplugged gamepad pauses");
    test::key(*r.host, Key::Esc, true); test::key(*r.host, Key::Esc, false);
    test::key(*r.host, Key::Left, true);
    test::key(*r.host, Key::Left, false);
    r.host->pad_removed();
    check(!r.host->paused(), "not when it was not in use");
}

void nintendo(const std::filesystem::path& data) {
    Run r(data, true);
    r.style = PadStyle::Nintendo;
    r.to_play();
    r.press(PadInput::Start);
    r.press(PadInput::Down);
    r.press(PadInput::East);
    check(test::sheet(*r.host, Host::Menu::Sheet::settings), "A, on the right, chooses");
    r.press(PadInput::South);
    r.press(PadInput::South);
    check(!r.host->paused(), "B goes back");
}

void keyboard(const std::filesystem::path& data) {
    Run r(data, true);
    r.to_play();
    const auto tap = [&](Key k) {
        test::key(*r.host, k, true);
        test::key(*r.host, k, false);
    };
    tap(Key::F10);
    tap(Key::Down);
    tap(Key::Enter);
    while (r.host->system_menu().page() != "keys") tap(Key::Tab);
    while (r.host->system_menu().selected() != "jump") tap(Key::Down);
    tap(Key::Enter);
    tap(Key::F11);
    check(r.host->system_menu().capturing() && bound_key(r.host->settings(), Action::Jump, 0) == Key::Up,
          "F11 leaves capture waiting without changing the binding");
    tap(Key::F10);
    check(!r.host->system_menu().capturing() && bound_key(r.host->settings(), Action::Jump, 0) == Key::Up,
          "F10 cancels capture without changing the binding");
    test::key(*r.host, Key::Enter, true);
    check(r.host->system_menu().capturing(), "waits for a key");
    test::key(*r.host, Key::Enter, true, true);   // Enter still held: its repeats are no answer
    check(r.host->system_menu().capturing(), "still");
    test::key(*r.host, Key::Enter, false);
    test::key(*r.host, Key::Left, true);
    check(bound_key(r.host->settings(), Action::Jump, 0) == Key::Left && bound_key(r.host->settings(), Action::Left, 0) == Key::Up, "jump with Left, left with Up");
    test::key(*r.host, Key::Left, true, true);   // held: does not move in the menu
    check(r.host->system_menu().selected() == "jump", "the new key does nothing else");
    test::key(*r.host, Key::Left, false);
    tap(Key::Esc);
    tap(Key::Esc);
    check(!r.host->paused(), "closed");
    test::key(*r.host, Key::Left, true);
    check(r.key(Key::Up) && !r.key(Key::Left), "in play it jumps");
    test::key(*r.host, Key::Left, false);
    check(!r.key(Key::Up), "and lets go");
    // A key held while its binding changes is still let go.
    test::key(*r.host, Key::Space, true);
    tap(Key::F10);
    bind_key(r.store->active(), Action::Strike, 0, Key::X);
    tap(Key::Esc);
    test::key(*r.host, Key::Space, false);
    check(!r.key(Key::Space), "no key stays down");
}

void touch(const std::filesystem::path& data) {
    HostOptions ho;
    Run r(data, true, ho);
    r.host->set_window(1280, 720);
    r.to_play();
    const auto drawn = [&] {
        int n = 0;
        for (const u32 p : r.host->ui().argb) n += p != 0;
        return n;
    };
    check(r.host->pad_in_use() && drawn() == 0, "no touch controls in a gamepad player's picture");
    test::pointer(*r.host, {PointerInput::Phase::down, 1, 640, 300, true}, 1280, 720);
    check(drawn() > 0, "a touch brings them back");
    ho.pad_first = true;
    Run console(data, true, ho);
    check(console.host->pad_in_use(), "a console begins with its buttons");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    from_the_start(argv[1]);
    in_a_level(argv[1]);
    nintendo(argv[1]);
    keyboard(argv[1]);
    touch(argv[1]);
    if (failures) return 1;
    std::printf("gamepad tests passed\n");
    return 0;
}
