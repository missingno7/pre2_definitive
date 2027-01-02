// App-layer models that need no game files: the settings record and its JSON file (round trip,
// precedence, unknown keys, invalid values, limits, atomic replacement), the display layout, the
// overlay model (navigation, a row edit saves only its field), the touch math (stick
// thresholds, up only with BASH, edge-driven taps), the progress record and its file, and the
// level select (unlocking, navigation, taps, layout).
//
// Usage: pre2-app-model-test <scratch folder>. Exit 0 = pass.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "app/controls.hpp"
#include "app/display_layout.hpp"
#include "app/host.hpp"
#include "app/level_select.hpp"
#include "app/menu_settings.hpp"
#include "app/progress.hpp"
#include "app/settings.hpp"
#include "app/touch_controls.hpp"
#include <definitive/ui_canvas.hpp>
#include "game/tables/frontend.hpp"

namespace {

using namespace pre2;
using namespace pre2::app;

int failures = 0;
void check(bool ok, const char* what) {
    if (!ok && ++failures <= 50) std::printf("FAIL %s\n", what);
}

std::string read_file(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
void write_file(const std::filesystem::path& p, const std::string& s) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f << s;
}

void settings_values() {
    auto config = configuration({}, {});
    std::string error;
    check(config.override_setting("window-scale", "4", error) && config.active().window_scale == 4, "window scale");
    check(!config.override_setting("window_scale", "7", error) && config.active().window_scale == 4, "range");
    check(config.override_setting("music", "40", error) && config.active().music_volume == 40, "music");
    check(config.override_setting("audio", "original", error) && config.active().audio == AudioMode::Original, "audio mode");
}

void settings_bindings(const std::filesystem::path& dir) {
    const auto path = dir / "bindings.json";
    const auto key = [](SDL_Scancode code) { return "{\"key\":" + std::to_string(code) + "}"; };
    const auto jump = "{\"key\":" + std::to_string(SDL_SCANCODE_X) + ",\"pad\":" +
        std::to_string(SDL_GAMEPAD_BUTTON_START) + "}";
    const auto menu = "{\"pad\":" + std::to_string(SDL_GAMEPAD_BUTTON_LEFT_STICK) + "}";
    write_file(path, "{\"bindings\":{\"left\":" + key(SDL_SCANCODE_F10) + ",\"right\":" + key(SDL_SCANCODE_AC_BACK) +
        ",\"down\":" + key(SDL_SCANCODE_ESCAPE) + ",\"strike\":" + key(SDL_SCANCODE_F11) +
        ",\"jump\":" + jump + ",\"menu\":" + menu + "}}");
    auto config = configuration(path, {});
    config.load([](auto code) { return Host::reserved(code); });
    const auto& settings = config.active();
    check(bound_key(settings, Action::Left, 0) == Key::Left && bound_key(settings, Action::Right, 0) == Key::Right &&
          bound_key(settings, Action::Down, 0) == Key::Down && bound_key(settings, Action::Jump, 0) == Key::X,
          "engine shortcuts and Escape keep defaults without losing another binding");
    check(bound_key(settings, Action::Strike, 0) == (def::sdl::fixed_display() ? Key::F11 : Key::Space),
          "a resizable display reserves F11 for Fullscreen");
    check(button_action(settings, PadSlot::Start) == Action::Jump && button_action(settings, PadSlot::LeftStick) == Action::Menu,
          "Start stays bindable with a declared Menu action");
}

void controls_model() {
    const Settings first;
    Settings s;
    const auto play = [&](Key k) { return keyboard_keys(s, k, ControlContext::Play); };
    const auto one = [](Key k) { return GameKeys{k, Key::None}; };
    for (const Key k : {Key::Up, Key::Down, Key::Left, Key::Right, Key::Space, Key::Enter, Key::Pad5, Key::P, Key::F1, Key::F11, Key::Q, Key::Esc})
        check(play(k) == one(k), "at first every key is the original's");
    // A new key: the old one is free, the original's others stay.
    check(bind_key(s, Action::Strike, 0, Key::Ctrl), "bind");
    check(play(Key::Ctrl) == one(Key::Space) && play(Key::Space) == GameKeys{} && play(Key::Enter) == one(Key::Enter) && play(Key::F11) == one(Key::F11), "strike with Ctrl");
    check(keyboard_keys(s, Key::Space, ControlContext::Screens) == one(Key::Space) && keyboard_keys(s, Key::Ctrl, ControlContext::Screens) == one(Key::Space) &&
              keyboard_keys(s, Key::Ctrl, ControlContext::CodeEntry) == one(Key::Ctrl),
          "the game's screens know both, the code screen its own keys");
    // Two actions change keys; the letters of the original give way.
    bind_key(s, Action::Jump, 0, Key::Ctrl);
    check(play(Key::Ctrl) == one(Key::Up) && play(Key::Up) == one(Key::Space), "the two changed places");
    bind_key(s, Action::Left, 1, Key::A);
    check(play(Key::A) == one(Key::Left) && play(Key::Left) == one(Key::Left), "a secondary key beside the primary");
    bind_key(s, Action::StrikeUp, 0, Key::X);
    check(play(Key::X) == GameKeys{Key::Up, Key::Space}, "strike up is two keys");
    bind_key(s, Action::Left, 1, Key::Left);
    check(bound_key(s, Action::Left, 0) == Key::A && bound_key(s, Action::Left, 1) == Key::Left, "primary and secondary change places");
    check(!bind_key(s, Action::Menu, 0, Key::M) && !bind_key(s, Action::Jump, 0, Key::Esc), "fixed game keys");
    bind_key(s, Action::Pause, 0, Key::None);
    check(play(Key::P) == GameKeys{}, "cleared");
    KeyChars chars{};
    chars[key_index(Key::Y)] = 'Z';
    check(key_label(Key::Y, chars) == "Z" && key_label(Key::Y, {}) == "Y" && key_label(Key::Space, chars) == "Space", "the player's own keyboard");
    for (unsigned i = 1; i < kKeyCount; ++i) {
        const Key k = static_cast<Key>(i);
        Key back{};
        if (std::string(key_name(k)) != "none") check(find_key(key_name(k), back) && back == k && key_label(k, {}).size() <= 11, "each key's name, short enough for its field");
    }

    // Buttons. No binding, clearing or exchange may leave the menu without one.
    s = first;
    check(button_action(s, PadSlot::Start) == Action::Menu && !bind_button(s, Action::Menu, 0, PadSlot::Count) && s == first, "the menu's last button cannot be cleared");
    check(!bind_button(s, Action::Pause, 1, PadSlot::Start) && s == first, "nor taken for an empty field");
    check(bind_button(s, Action::Jump, 0, PadSlot::Start) && button_action(s, PadSlot::Start) == Action::Jump && button_action(s, PadSlot::South) == Action::Menu, "but exchanged");
    check(bind_button(s, Action::Menu, 1, PadSlot::LeftStick) && bind_button(s, Action::Menu, 0, PadSlot::Count) && button_action(s, PadSlot::LeftStick) == Action::Menu,
          "or cleared when there is another");
    u32 seed = 1;
    s = first;
    for (int i = 0; i < 20000; ++i) {
        seed = seed * 1103515245u + 12345u;
        const auto a = static_cast<Action>(static_cast<unsigned>(Action::Jump) + (seed >> 16) % kButtonActions);
        bind_button(s, a, (seed >> 20) & 1, static_cast<PadSlot>((seed >> 22) % (kPadSlots + 1)));
        int menu = 0;
        for (std::size_t b = 0; b < kPadSlots; ++b) {
            menu += button_action(s, static_cast<PadSlot>(b)) == Action::Menu;
            int places = 0;
            for (const auto& row : s.buttons) places += static_cast<int>(std::count(row.begin(), row.end(), static_cast<PadSlot>(b)));
            if (places > 1) check(false, "one button, two actions");
        }
        if (menu == 0) check(false, "no menu button left");
    }
    for (auto& b : s.buttons.back()) b = PadSlot::Count;   // as a file may have it
    check(button_action(s, PadSlot::Start) == Action::Menu, "Start opens the menu when nothing does");
}

void display_layout() {
    Settings s;
    s.mode = Mode::Widescreen;
    s.pixel_aspect = PixelAspect::Square;
    s.aspect = Aspect::R16x9;
    check(presentation_width(s, 0, 0) == 356, "16:9 square = 356");
    s.aspect = Aspect::R16x10;
    check(presentation_width(s, 0, 0) == 320, "16:10 square = 320");
    s.aspect = Aspect::R21x9;
    check(presentation_width(s, 0, 0) == 468, "21:9 square = 468");
    s.aspect = Aspect::Window;
    check(presentation_width(s, 20000, 100) == render::kMaxPresentWidth && presentation_width(s, 100, 1000) == 320, "clamped");
    s.pixel_aspect = PixelAspect::Crt;
    check(presentation_width(s, 1600, 1200) == 320, "4:3 crt = 320");
    s.aspect = Aspect::R16x9;
    check(presentation_width(s, 0, 0) == 428, "16:9 crt = 428");
    s.mode = Mode::Enhanced;
    check(presentation_width(s, 0, 0) == 320, "enhanced = 320");
    s.mode = Mode::Faithful;
    s.interpolate = s.smooth_transitions = s.smooth_fades = true;
    const render::PresenterSettings f = presenter_settings(s, 1920, 1080);
    check(!f.interpolation && !f.smooth_transitions && !f.smooth_fades && f.width == 320, "faithful forces everything off");
    s.modern_camera = true;
    s.interpolate = false;
    check(presenter_settings(s, 1920, 1080).interpolation, "the modern camera implies interpolation (faithful)");
    s.mode = Mode::Enhanced;
    check(presenter_settings(s, 1920, 1080).interpolation, "the modern camera implies interpolation (enhanced)");
    s.mode = Mode::Faithful;
    s.modern_camera = false;
    check(std::fabs(frame_pixel_aspect(s, 356, 200) - 5.0 / 6.0) < 1e-12 && frame_pixel_aspect(s, 640, 480) == 1.0, "pixel aspect");
    s.pixel_aspect = PixelAspect::Square;
    check(frame_pixel_aspect(s, 320, 200) == 1.0, "square");
    for (const bool touch : {false, true}) {
        const Settings d = default_settings(touch);
        check(d.run_ahead && d.responsive_controls && d.backdrop == render::BackdropPolicy::Mirror && d.pixel_aspect == PixelAspect::Square,
              "run-ahead, the responsive controls, the mirrored backdrop and square pixels are the defaults");
        check(d.simulation == Simulation::Classic && (d.mode == Mode::Faithful) == !touch, "the original's simulation; its picture on a desktop");
    }
    s = Settings{};
    s.run_ahead = true;
    s.modern_camera = true;
    int w = 0, h = 0;
    window_size_for(Settings{}, w, h);
    check(w == 960 && h == 600, "default window 960x600");
    check(!default_settings(false).modern_camera && !default_settings(true).modern_camera, "the modern camera is off by default, touch included");
}

TouchControls stock_controls(float w, float h) {
    auto settings = configuration({}, {});
    settings.layout()->project({0, 0, int(w), int(h)});
    TouchControls controls;
    controls.project(*settings.layout(), 1, w, h, false);
    return controls;
}

void touch_math() {
    const float w = 1600, h = 900;
    auto t = stock_controls(w, h);
    const TouchLayout& l = t.layout();
    const float r = l.stick.r;
    // Stick: inside the dead zone nothing; past the threshold a direction.
    t.down(1, 300, 600);
    check(t.poll() == TouchKeys{}, "stick at rest");
    t.move(1, 300 + 0.25f * r, 600);
    check(t.poll() == TouchKeys{}, "dead zone");
    t.move(1, 300 + 0.30f * r, 600);
    check(t.poll() == TouchKeys{}, "past the dead zone, below the threshold");
    t.move(1, 300 + 0.40f * r, 600);
    TouchKeys k = t.poll();
    check(k.right && !k.left && !k.up && !k.down, "right");
    t.move(1, 300 + 5 * r, 600);
    check(std::fabs(t.knob_x() - (300 + r)) < 0.01f, "knob stays on the ring");
    // Up only while BASH is held.
    t.move(1, 300, 600 - r);
    k = t.poll();
    check(!k.up, "stick up alone does not jump");
    const auto at = [&l](TouchButton b) { return l.button(b); };
    t.down(2, at(TouchButton::Bash).x, at(TouchButton::Bash).y);
    k = t.poll();
    check(k.up && k.fire, "stick up with BASH");
    // JUMP wins over a crouch.
    t.move(1, 300, 600 + r);
    t.down(3, at(TouchButton::Jump).x, at(TouchButton::Jump).y);
    k = t.poll();
    check(k.up && !k.down, "jump cancels down");
    t.up(3);
    t.up(2);
    k = t.poll();
    check(!k.up && !k.fire && k.down, "released buttons that were seen are up at once");
    // A tap between two polls counts once.
    t.down(2, at(TouchButton::Bash).x, at(TouchButton::Bash).y);
    t.up(2);
    check(t.poll().fire && !t.poll().fire, "a tap between two polls is seen once");
    // The strike upwards is one button; it and the stick's crouch do not mix.
    t.down(2, at(TouchButton::BashUp).x, at(TouchButton::BashUp).y);
    k = t.poll();
    check(k.up && k.fire && !k.down, "the strike upwards");
    // A thumb rolls from one button to another: never both at once.
    t.move(2, at(TouchButton::Jump).x, at(TouchButton::Jump).y);
    k = t.poll();
    check(k.up && !k.fire, "rolled to JUMP");
    t.move(2, at(TouchButton::Bash).x, at(TouchButton::Bash).y);
    k = t.poll();
    check(!k.up && k.fire, "rolled to BASH");
    t.up(2);
    t.poll();
    // LOOK is there only when the hero can look; under a finger it stays.
    t.down(2, at(TouchButton::Look).x, at(TouchButton::Look).y);
    check(!t.poll().look && !t.shown(TouchButton::Look), "no LOOK when it is of no use");
    t.up(2);
    TouchOffer offer;
    offer.look = true;
    t.set_offer(offer);
    t.down(2, at(TouchButton::Look).x, at(TouchButton::Look).y);
    t.set_offer({});
    check(t.poll().look && t.shown(TouchButton::Look), "LOOK held");
    t.move(2, at(TouchButton::BashUp).x, at(TouchButton::BashUp).y);
    k = t.poll();
    check(k.look && !k.fire, "LOOK does not roll");
    t.up(2);
    t.poll();
    check(!t.shown(TouchButton::Look), "and goes when let go");
    // With the hang glider: no strikes, and the stick steers up as well.
    offer = {false, false, true};
    t.set_offer(offer);
    t.move(1, 300, 600 - r);
    k = t.poll();
    check(k.up && !k.fire && !t.shown(TouchButton::Bash) && !t.shown(TouchButton::BashUp) && t.shown(TouchButton::Jump), "flying");
    t.set_offer({});
    // On every shape of screen: inside it, apart from each other, clear of the stick's half and the menu corner.
    for (const auto& [sw, sh] : {std::pair{960.f, 720.f}, {1280.f, 720.f}, {2340.f, 1080.f}, {2560.f, 1080.f}, {1920.f, 1200.f}}) {
        const TouchLayout s = stock_controls(sw, sh).layout();
        for (std::size_t i = 0; i < kTouchButtons; ++i) {
            if (s.hidden[i]) continue;
            const TouchCircle& c = s.buttons[i];
            check(c.x + c.r < sw && c.y + c.r < sh && c.y - c.r > 0 && c.x - c.r > s.zone_to, "button on the right half of the screen");
            for (std::size_t j = i + 1; j < kTouchButtons; ++j)
                check(std::hypot(c.x - s.buttons[j].x, c.y - s.buttons[j].y) > c.r + s.buttons[j].r, "buttons apart");
        }
        check(s.menu.x - s.menu.r >= 0 && !s.takes_stick(s.menu.x, s.menu.y),
              "the Menu centre stays inside the window and outside the stick zone");
    }
    // The top band and the right half do not take the stick.
    t.reset();
    t.down(4, 300, 0.05f * h);
    t.down(5, 0.6f * w, 0.5f * h);
    check(!t.stick_active(), "no stick from the top band or the right");

    MenuGestures g;
    g.down(1, 100, 100);
    g.up(1);
    MenuGestures::Result m = g.poll();
    check(m.fire && m.arrow == 0, "tap within one poll fires");
    check(!g.poll().fire, "one pulse per tap");
    g.down(1, 100, 100);
    g.down(2, 200, 200);
    g.up(2);
    check(!g.poll().fire, "second finger ignored");
    g.up(1);
    check(g.poll().fire, "owner's lift fires");
    g.set_swipe(true);
    g.down(1, 100, 100);
    g.move(1, 100, 100 + 0.07f * h, w, h);
    g.up(1);
    m = g.poll();
    check(!m.fire && m.arrow == 1, "swipe down: an arrow, no fire");
    g.set_swipe(false);
    g.down(1, 100, 100);
    g.move(1, 100, 100 + 0.2f * h, w, h);
    g.up(1);
    m = g.poll();
    check(m.fire && m.arrow == 0, "without swipes a drag is a tap");

    // The code keypad: every key is hit at its centre and types the digit the code screen reads.
    for (const auto& [kw, kh] : {std::pair{1600.0f, 900.0f}, std::pair{960.0f, 720.0f}, std::pair{720.0f, 1280.0f}}) {
        const CodeKeypad pad = code_keypad(kw, kh);
        check(pad.x0 >= 0 && pad.x0 + kCodeKeypadColumns * pad.key_w <= kw + 0.01f && pad.y0 > 0.5f * kh &&
                  pad.y0 + 2 * pad.key_h <= kh,
              "keypad inside the lower half of the window");
        for (int i = 0; i < kCodeKeypadKeys; ++i) {
            const float cx = pad.x0 + (static_cast<float>(i % kCodeKeypadColumns) + 0.5f) * pad.key_w;
            const float cy = pad.y0 + (static_cast<float>(i / kCodeKeypadColumns) + 0.5f) * pad.key_h;
            check(code_keypad_hit(pad, cx, cy) == i, "keypad key at its centre");
        }
        check(code_keypad_hit(pad, pad.x0 - 1, pad.y0 + 1) == -1 && code_keypad_hit(pad, pad.x0 + 1, pad.y0 - 1) == -1 &&
                  code_keypad_hit(pad, pad.x0 + kCodeKeypadColumns * pad.key_w + 1, pad.y0 + 1) == -1 &&
                  code_keypad_hit(pad, pad.x0 + 1, pad.y0 + 2 * pad.key_h + 1) == -1,
              "keypad misses outside");
    }
    // CodeScanCharTable gives each key's digit back.
    for (int i = 0; i < kCodeKeypadKeys; ++i) {
        const Key key = code_keypad_key(i);
        check(tables::kCodeScanCharTable[static_cast<std::size_t>(key)] == kCodeKeypadLabels[i], "keypad key types its digit");
    }
}

// The player's arrangement of the touch controls.
void touch_arrangement() {
    const float w = 2340, h = 1080;
    auto settings = configuration({}, {});
    auto& layout = *settings.layout();
    layout.project({0, 0, int(w), int(h)});
    TouchControls t;
    t.project(layout, 1, w, h, false);
    const TouchLayout plain = t.layout();
    layout.begin();
    layout.mirror();
    t.project(layout, 1, w, h, false);
    const TouchLayout mirrored = t.layout();
    for (std::size_t i = 0; i < kTouchButtons; ++i)
        check(std::fabs(mirrored.buttons[i].x - (w - plain.buttons[i].x)) <= 1.f && mirrored.buttons[i].y == plain.buttons[i].y, "mirrored for the left hand");
    check(!mirrored.takes_stick(300, 800) && mirrored.takes_stick(w - 300, 800), "and so is the stick's side");

    layout.finish(false);
    layout.begin();
    layout.toggle(unsigned(TouchPart::Bash));
    layout.toggle(unsigned(TouchPart::Pause));
    layout.set_fixed_stick(true);
    t.project(layout, 1, w, h, true);
    const TouchLayout l = t.layout();
    check(!t.shown(TouchButton::Bash) && t.shown(TouchButton::Pause) && t.shown(TouchButton::Look), "hidden, shown, LOOK at all times");
    t.down(1, l.button(TouchButton::Bash).x, l.button(TouchButton::Bash).y);
    check(t.poll() == TouchKeys{}, "a hidden button does nothing");
    t.up(1);
    t.down(1, l.button(TouchButton::Pause).x, l.button(TouchButton::Pause).y);
    TouchKeys k = t.poll();
    check(k.pause && !k.up && !k.fire, "PAUSE");
    t.up(1);
    t.poll();
    // The fixed stick: only near its place, and it answers to where the thumb is on it.
    t.down(2, l.stick.x + 3 * l.stick.r, l.stick.y);
    check(!t.stick_active(), "the fixed stick is not taken from afar");
    t.up(2);
    t.down(2, l.stick.x + 0.8f * l.stick.r, l.stick.y);
    k = t.poll();
    check(k.right && t.base_x() == l.stick.x, "the fixed stick stays and gives a direction at once");
    t.project(layout, 1, w, h, true);
    check(t.stick_active(), "redrawing the same projection keeps the contact");


}

void progress_model(const std::filesystem::path& dir) {
    // Record rules: grows only, bonus rooms (level >= 10) ignored, the modes apart.
    Progress p;
    check(record_reached(p, 0, false) && p.beginner == 0 && p.expert == -1, "first level reached");
    check(record_reached(p, 3, false) && p.beginner == 3, "grows");
    check(!record_reached(p, 2, false) && !record_reached(p, 3, false) && p.beginner == 3, "never shrinks");
    check(!record_reached(p, 10, false) && !record_reached(p, 15, true) && !record_reached(p, -1, false) && p.beginner == 3 && p.expert == -1,
          "bonus levels ignored");
    check(record_reached(p, 1, true) && p.expert == 1 && p.beginner == 3, "modes separate");
    check(!record_reached(p, 8, false) && !record_reached(p, 9, false) && p.beginner == 3, "beginner levels 9 and 10 do not exist");
    {
        Progress e;
        check(record_reached(e, 9, true) && e.expert == 9 && record_reached(e, 7, false) && e.beginner == 7, "the last level of each mode");
    }

    // JSON: round trip, damaged text, clamping, wrong types.
    Progress q;
    check(parse_progress(serialize_progress(p), q) && q == p, "progress round trip");
    check(!parse_progress("{\"beginner\": 5", q) && q == Progress{}, "truncated = nothing reached");
    check(!parse_progress("not json", q) && q == Progress{}, "garbage = nothing reached");
    check(!parse_progress("{\"beginner\": [5]}", q) && q == Progress{}, "nested = damaged");
    check(parse_progress("{\"beginner\": 42, \"expert\": -7}", q) && q.beginner == 7 && q.expert == -1, "clamped to the mode's levels");
    check(parse_progress("{\"beginner\": 8, \"expert\": 42}", q) && q.beginner == 7 && q.expert == 9, "beginner ends at level 8, expert at 10");
    check(parse_progress("{\"beginner\": \"5\", \"expert\": 2.5, \"later\": true}", q) && q.beginner == -1 && q.expert == -1,
          "wrong types: not reached");
    check(parse_progress("{\"expert\": 4}", q) && q.beginner == -1 && q.expert == 4, "missing key: not reached");

    // The store: a missing file is nothing reached; a record saves; a damaged file loads as
    // nothing and is replaced by the next save; no temporary is left.
    const std::filesystem::path path = dir / "progress.json";
    std::filesystem::remove(path);
    ProgressStore store(path);
    store.load();
    check(store.progress() == Progress{}, "missing file");
    check(store.record(2, false) && std::filesystem::exists(path), "record saves");
    check(!store.record(1, false), "no growth, no save");
    ProgressStore again(path);
    again.load();
    check(again.progress().beginner == 2 && again.progress().expert == -1, "reloaded");
    check(!std::filesystem::exists(dir / "progress.json.tmp"), "no temporary left");
    write_file(path, "{\"beginner\": 4,,}");
    ProgressStore damaged(path);
    damaged.load();
    check(damaged.progress() == Progress{}, "damaged file = nothing reached");
    check(damaged.record(0, true) && read_file(path) == serialize_progress(damaged.progress()), "damaged file replaced");
    // Memory only.
    ProgressStore memory;
    memory.load();
    std::string error;
    check(memory.record(5, false) && memory.progress().beginner == 5 && memory.save(error) && memory.path().empty(), "memory-only store");
}

void level_select_model() {
    // Unlocking: a cell is unlocked when its index <= the mode's furthest level. Beginner has
    // eight cells (the game ends at the CASTLE picture after level 8), expert all ten.
    check(kBeginnerLevels == 8 && kExpertLevels == 10 && kLevelRows == 10, "eight beginner levels, ten expert");
    const Progress none;
    const Progress some{5, 2};
    const Progress all{7, 9};
    for (int i = 0; i < kLevelRows; ++i) {
        check(!level_unlocked(none, i, false) && !level_unlocked(none, i, true), "nothing unlocked");
        check(level_unlocked(some, i, false) == (i <= 5) && level_unlocked(some, i, true) == (i <= 2), "unlocked up to the furthest");
        check(level_unlocked(all, i, false) == (i < kBeginnerLevels) && level_unlocked(all, i, true), "beginner has eight cells");
        // Whatever a progress file says, a beginner level past the eighth is never offered.
        check(level_unlocked(Progress{9, 9}, i, false) == (i < kBeginnerLevels), "no beginner cell for levels 9 and 10");
    }

    LevelSelect ls;
    ls.open(some);
    check(ls.is_open() && ls.focus() == LevelSelect::Focus{false, false, 5}, "opens on the furthest beginner level");
    // Navigation: Down past the furthest unlocked cell goes to BACK (locked cells skipped).
    ls.command(def::MenuCommand::Down);
    check(ls.focus().back, "down skips the locked cells to BACK");
    ls.command(def::MenuCommand::Up);
    check(ls.focus() == LevelSelect::Focus{false, false, 5}, "up from BACK: the column's last unlocked cell");
    ls.command(def::MenuCommand::Right);
    check(ls.focus() == LevelSelect::Focus{false, true, 2}, "right: the nearest unlocked expert cell");
    ls.command(def::MenuCommand::Up);
    ls.command(def::MenuCommand::Up);
    check(ls.focus() == LevelSelect::Focus{false, true, 0}, "up in a column");
    ls.command(def::MenuCommand::Up);
    check(ls.focus().back, "up past the top: BACK");
    ls.command(def::MenuCommand::Down);
    check(ls.focus() == LevelSelect::Focus{false, true, 0}, "down from BACK: the column's top");
    ls.command(def::MenuCommand::Left);
    check(ls.focus() == LevelSelect::Focus{false, false, 0}, "left: back to beginner");
    LevelResult a = ls.command(def::MenuCommand::Activate);
    check(a.kind == LevelResult::Kind::PickLevel && a.level == 0 && !a.expert, "activate picks");
    check(ls.command(def::MenuCommand::Close).kind == LevelResult::Kind::Close, "close");
    // Only beginner unlocked: Right stays.
    ls.open(Progress{1, -1});
    ls.command(def::MenuCommand::Right);
    check(ls.focus() == LevelSelect::Focus{false, false, 1}, "right with no expert level: stays");
    // Nothing unlocked: BACK only.
    ls.open(none);
    check(ls.focus().back, "nothing unlocked: BACK");
    ls.command(def::MenuCommand::Up);
    ls.command(def::MenuCommand::Down);
    check(ls.focus().back && ls.command(def::MenuCommand::Activate).kind == LevelResult::Kind::Close, "BACK only");

    // Layout and taps, for the canvases of a 960x720 touch window and of a small one.
    for (const auto& [cw, ch] : {std::pair{480, 360}, std::pair{320, 240}}) {
        for (const bool touch : {true, false}) {
            ls.open(some);
            ls.layout({0, 0, cw, ch}, touch);
            const def::Box panel = ls.panel();
            const auto inside = [&](const def::Box& r) {
                return r.w > 0 && r.h >= 10 && r.x >= panel.x && r.y >= panel.y && r.x + r.w <= panel.x + panel.w && r.y + r.h <= panel.y + panel.h;
            };
            check(panel.x >= 0 && panel.y >= 0 && panel.x + panel.w <= cw && panel.y + panel.h <= ch, "panel inside the canvas");
            bool cells_inside = inside(ls.back_button());
            for (const bool expert : {false, true})
                for (int i = 0; i < level_count(expert); ++i) cells_inside = cells_inside && inside(ls.cell(i, expert));
            check(cells_inside, "cells and BACK inside the panel");
            check(ls.cell(9, true).y + ls.cell(9, true).h <= ls.back_button().y, "BACK below the cells");
            check(ls.cell(8, false).w == 0 && ls.cell(9, false).w == 0, "no beginner cells for levels 9 and 10");
            const auto centre = [](const def::Box& r) { return std::pair{r.x + r.w / 2, r.y + r.h / 2}; };
            auto [x, y] = centre(ls.cell(7, false));
            check(ls.tap(x, y).kind == LevelResult::Kind::None && ls.is_open(), "tap on a locked cell: nothing");
            // Beside EXPERT LEVEL 9 and 10 the beginner column is empty.
            check(ls.tap(x, centre(ls.cell(9, true)).second).kind == LevelResult::Kind::None && ls.is_open(), "tap below the beginner column: nothing");
            std::tie(x, y) = centre(ls.cell(3, true));
            check(ls.tap(x, y).kind == LevelResult::Kind::None, "tap on a locked expert cell: nothing");
            std::tie(x, y) = centre(ls.cell(5, false));
            a = ls.tap(x, y);
            check(a.kind == LevelResult::Kind::PickLevel && a.level == 5 && !a.expert, "tap on BEGINNER LEVEL 6");
            std::tie(x, y) = centre(ls.cell(2, true));
            a = ls.tap(x, y);
            check(a.kind == LevelResult::Kind::PickLevel && a.level == 2 && a.expert, "tap on EXPERT LEVEL 3");
            std::tie(x, y) = centre(ls.back_button());
            check(ls.tap(x, y).kind == LevelResult::Kind::Close, "tap on BACK closes");
            check(ls.tap(panel.x + 2, panel.y + panel.h / 2).kind == LevelResult::Kind::None, "tap inside the panel between cells: nothing");
            if (panel.x > 0) check(ls.tap(panel.x - 1, 0).kind == LevelResult::Kind::Close, "tap outside closes");
        }
    }

    // The menu's two buttons: side by side, the same size, inside the window.
    for (const auto& [w, h] : {std::pair{960.0f, 720.0f}, std::pair{1600.0f, 900.0f}, std::pair{720.0f, 1280.0f}}) {
        // BACK on the code screen: inside, clear of the keypad and of the menu button in either corner.
        for (const bool menu_right : {false, true}) {
            auto settings = configuration({}, {});
            auto& layout = *settings.layout();
            layout.project({0, 0, int(w), int(h)});
            layout.begin();
            if (menu_right) layout.mirror();
            TouchControls controls;
            controls.project(layout, 1, w, h, false);
            const auto& tl = controls.layout();
            const TouchButtonRect b = code_back_button(tl);
            check(b.x >= 0 && b.y >= 0 && b.x + b.w <= w && b.y + b.h < code_keypad(w, h).y0, "BACK is on the screen above the keypad");
            bool clear = true;
            for (float y = b.y; y <= b.y + b.h; y += 1)
                for (float x = b.x; x <= b.x + b.w; x += 1) clear = clear && !touch_hits(tl.menu, x, y);
            check(clear, "BACK and the menu button do not touch");
        }
        const TouchButtonRect c = menu_continue_button(w, h), k = menu_code_button(w, h);
        check(c.w == k.w && c.h == k.h && c.y == k.y && c.x + c.w < k.x && c.x >= 0 && k.x + k.w <= w && c.y + c.h <= h,
              "menu buttons side by side");
    }
}

}  // namespace

int main(int argc, char** argv) {
    const std::filesystem::path dir = argc > 1 ? argv[1] : std::filesystem::temp_directory_path() / "pre2_app_model_test";
    std::filesystem::create_directories(dir);
    settings_values();
    settings_bindings(dir);
    controls_model();
    display_layout();
    touch_math();
    touch_arrangement();
    progress_model(dir);
    level_select_model();
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("app model tests passed\n");
    return 0;
}
