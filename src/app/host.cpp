#include "app/host.hpp"
#include <definitive/key_names.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "app/display_layout.hpp"
#include "game/effects.hpp"
#include "game/scene.hpp"
#include "game/sim.hpp"
#include "game/state.hpp"

namespace pre2::app {

namespace {

constexpr u8 kCodeStateWrong = 1;   // ScrollView::code_state

// The hidden cheat (passwords.md 6): three rejected codes after which the code screen takes the
// next code as a code index + 1.
constexpr u16 kCheatCodes[3] = {0xDEAD, 0xC0DE, 0xF00D};

// Every code the game accepts (index 0..12h: beginner level, expert level + 0Ah), from the
// game's own ComputePasswordCode with the session's configuration.
std::array<u16, 19> accepted_codes(const GameConfig& cfg) {
    auto state = std::make_unique<GameState>();
    const SimAssets assets{};
    StepOutput out;
    Sim g{*state, assets, cfg, out};
    std::array<u16, 19> codes{};
    for (std::size_t i = 0; i < codes.size(); ++i) codes[i] = compute_password_code(g, static_cast<u16>(i));
    return codes;
}

bool boxes_empty(const FrontendState& f) {
    return std::all_of(f.code_box.begin(), f.code_box.end(), [](u8 c) { return c == '['; });
}

int hex_value(u8 c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return 0;
}

}  // namespace

namespace {
constexpr std::array pause_items{def::sdl::PauseItem{"select_level", "Select level"},
    def::sdl::PauseItem{"lose_life", "Lose a life"}, def::sdl::PauseItem{"end_game", "End game"}};
}

Host::Host(GameSession& session, Configuration& settings, const HostOptions& options, ProgressStore* progress, bool command_ui)
    : session_(session), store_(settings), options_(options), progress_(progress ? progress : &own_progress_),
      menu_(*this, store_, pause_items), canvas_(command_ui ? nullptr : &def::font8) {
    if (options.pad_first) last_device_ = Device::Pad;
    update_presentation();
    update_context();
}

void Host::set_window(int width, int height, double pixels_per_mm, def::Box safe) {
    if (width <= 0 || height <= 0) return;
    window_w_ = width;
    window_h_ = height;
    safe_ = safe;
    touch_pixels_per_mm_ = pixels_per_mm;
    touch_.set_size(static_cast<float>(width), static_cast<float>(height));
    update_presentation();
}

void Host::set_key_chars(const KeyChars& chars) {
    store_.bindings().key_chars = chars;
}

int Host::menu_scale() const {
    return ui_scale(window_w_, window_h_, touch_pixels_per_mm_ > 0 ||
                    settings().touch == def::sdl::TouchControls::on);
}

void Host::layout_menus() {
    const int scale = menu_scale();
    const def::Box output{0, 0, std::max(1, window_w_ / scale), std::max(1, window_h_ / scale)};
    const def::Box safe = safe_.w > 0 && safe_.h > 0
        ? def::Box{safe_.x / scale, safe_.y / scale, std::max(1, safe_.w / scale), std::max(1, safe_.h / scale)}
        : output;
    if (levels_.is_open()) levels_.layout(output, menu_.controls_shown());
    menu_.layout(output, safe, touch_pixels_per_mm_ / scale);
    TouchArrangement arrangement;
    const auto& layout = *store_.layout();
    std::ranges::copy(layout.anchors(), arrangement.spots.begin());
    arrangement.fixed_stick = layout.fixed_stick();
    arrangement.left_handed = layout.mirrored();
    arrangement.look_always = settings().look_always;
    touch_.set_arrangement(arrangement);
    touch_.project(layout, scale);
}

bool Host::menu_event(const SDL_Event& event, std::optional<def::PointerSample> position, PadStyle style) {
    if (event.type == SDL_EVENT_GAMEPAD_REMOVED) store_.bindings().release_pad(event.gdevice.which);
    if ((event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) &&
        event.key.scancode == SDL_SCANCODE_AC_BACK &&
        (levels_.is_open() || (!menu_.paused() && code_entry_ && macro_ == MacroPhase::Idle))) {
        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
            if (levels_.is_open()) handle(levels_.command(def::MenuCommand::Close));
            else leave_code_screen();
        }
        return true;
    }
    if (levels_.is_open()) return false;
    const bool gamepad = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION;
    if (gamepad) {
        store_.bindings().pad_style = style;
        menu_.pad_style(style == PadStyle::Nintendo);
    }
    const bool was_paused = paused();
    std::optional<def::sdl::Pointer> pointer;
    if (position) {
        const auto& p = *position;
        const int scale = menu_scale();
        if (p.finger || p.phase == def::PointerPhase::move || p.id == SDL_BUTTON_LEFT)
            pointer = def::sdl::Pointer{p.phase, p.finger ? p.id : 0,
                int(p.x * window_w_ / scale), int(p.y * window_h_ / scale), p.finger};
    }
    const bool showed_controls = menu_.controls_shown();
    const bool used = menu_.event(event, pointer);
    if (showed_controls && !menu_.controls_shown()) {
        touch_.reset();
        gestures_.reset();
        apply_touch();
    }
    if (used && gamepad) { last_device_ = Device::Pad; pad_style_ = style; }
    if (used && position) last_device_ = Device::Touch;
    if (used && event.type == SDL_EVENT_KEY_DOWN && event.key.scancode != SDL_SCANCODE_AC_BACK)
        last_device_ = Device::Keyboard;
    if (was_paused != paused()) {
        if (paused()) { touch_.reset(); gestures_.reset(); apply_touch(); }
        else resume();
        layout_menus();
    }
    return used;
}

// The presentation, the audio mode, and the widescreen simulation's request for the game's next
// level start (a level that runs keeps the width it latched; docs/WIDESCREEN_SIMULATION.md).
void Host::update_presentation() {
    session_.set_presentation(presenter_settings(store_.active(), window_w_, window_h_));
    session_.set_wide_simulation(static_cast<u16>(simulation_width(store_.active(), window_w_, window_h_)));
    session_.set_modern_camera(store_.active().modern_camera);
    session_.set_responsive_controls(store_.active().responsive_controls);

    const Settings& s = store_.active();
    AudioSettings a;
    a.enhanced = s.audio == AudioMode::Enhanced;
    a.music_gain = static_cast<float>(s.music_volume) / 100.0f;
    a.effects_gain = static_cast<float>(s.effects_volume) / 100.0f;
    a.spatial = s.spatial_effects;
    session_.set_audio(a);
    shown_touch_.reset();
    layout_menus();
}

std::optional<std::string_view> Host::available(std::string_view name) const {
    if (name == "select_level" && (!menu_picture_ || macro_ != MacroPhase::Idle)) return {};
    if ((name == "lose_life" || name == "end_game") && !gameplay_) return {};
    const auto& s = settings();
    if (name == "aspect" || name == "backdrop" || name == "simulation")
        return s.mode == Mode::Widescreen ? "" : "Widescreen only";
    if (name == "interpolation" || name == "smooth_transitions" || name == "smooth_fades" || name == "hud")
        return s.mode == Mode::Faithful ? "Enhanced or widescreen only" : "";
    if (name == "run_ahead") {
        const auto p = presenter_settings(s, window_w_, window_h_);
        return p.interpolation || p.smooth_transitions || p.smooth_fades ? "" : "Smoothing is off";
    }
    if (name == "pack_artwork") return session_.has_tiles() ? "" : "No artwork pack installed";
    if (name == "window_scale") {
        if (!options_.windowed || def::sdl::fixed_display()) return {};
        return s.fullscreen ? "Windowed only" : "";
    }
    if (name == "vsync") return options_.vsync_supported ? "" : "Unsupported";
    if (name == "volume" || name == "mute" || name == "audio")
        return options_.audio_available ? "" : "No audio device";
    if (name == "music" || name == "effects" || name == "directional_sound") {
        if (!options_.audio_available) return "No audio device";
        return s.audio == AudioMode::Enhanced ? "" : "Enhanced audio only";
    }
    return "";
}

// ---- keys ---------------------------------------------------------------------------------------

void Host::forward(Key k) {
    const unsigned i = key_index(k);
    const bool want = sources_[i] != 0;
    if (paused() || want == game_down_[i]) return;
    // A key pressed while the menus were open never reaches the game: only presses that happen
    // now (see set_source) do. Here: releases owed to the game.
    if (!want) {
        game_down_[i] = false;
        session_.key(k, false);
    }
}

void Host::set_source(Key k, Source src, bool down) {
    if (k == Key::None) return;
    const unsigned i = key_index(k);
    const u8 before = sources_[i];
    sources_[i] = down ? static_cast<u8>(before | src) : static_cast<u8>(before & ~src);
    if (paused()) return;
    if (down && before == 0 && !game_down_[i]) {
        game_down_[i] = true;
        session_.key(k, true);
    } else {
        forward(k);
    }
}

ControlContext Host::control_context() const {
    return code_entry_ ? ControlContext::CodeEntry : gameplay_ ? ControlContext::Play : ControlContext::Screens;
}

void Host::key(Key k, bool down) {
    if (k == Key::None) return;
    const unsigned i = key_index(k);
    const bool repeat = down && key_down_[i];
    key_down_[i] = down;
    if (!down) {
        key_gives_.release(i, [&](Key g) { set_source(g, kDevice, false); });
        return;
    }
    if (levels_.is_open()) {
        const bool shift = key_down_[key_index(Key::LeftShift)] || key_down_[key_index(Key::RightShift)];
        if (const auto* key = def::keyboard::by_pc(key_index(k)))
            if (const auto command = def::menu_key(key->usage, repeat, shift, false, true)) handle(levels_.command(*command));
        return;
    }
    if (menu_.paused()) return;
    if (repeat) {
        for (const Key g : key_gives_[i])
            if (g != Key::None && game_down_[key_index(g)]) session_.key(g, true);   // typematic repeat, as the PC delivers it
        return;
    }
    if (last_device_ != Device::Keyboard) {
        last_device_ = Device::Keyboard;
        layout_menus();
    }
    update_context();
    key_gives_.press(i, keyboard_keys(store_.active(), k, control_context()),
                     [&](Key g) { set_source(g, kDevice, true); });
}

// ---- gamepads -----------------------------------------------------------------------------------

void Host::pad(PadInput input, bool down, PadStyle style, unsigned pad) {
    if (input >= PadInput::Count || pad > 7) return;
    u8& held = pad_held_[static_cast<std::size_t>(input)];
    const auto bit = static_cast<u8>(1u << pad);
    if (!down) {
        held = static_cast<u8>(held & ~bit);
        apply_pad();
        return;
    }
    pad_style_ = style;
    if (last_device_ != Device::Pad) {
        last_device_ = Device::Pad;
        layout_menus();
    }
    if (levels_.is_open()) {
        if (const auto command = def::menu_pad(pad_control(input), style == PadStyle::Nintendo, false, true))
            handle(levels_.command(*command));
        return;
    }
    if (menu_.paused()) return;
    update_context();
    if (input == PadInput::Guide) {
        open_pause();
        return;
    }
    if (macro_ != MacroPhase::Idle || screen_pad(input)) return;   // the macro owns the input while it types
    held = static_cast<u8>(held | bit);
    apply_pad();
}

bool Host::screen_pad(PadInput input) {
    const bool nintendo = pad_style_ == PadStyle::Nintendo;
    if (menu_picture_) {
        if (input == PadInput::North) open_level_select();
        else if (input == PadInput::West) pulse(Key::N2);   // the menu's "2": ENTER CODE
        else return false;
        return true;
    }
    if (!code_entry_) return false;
    const int column = keypad_at_ % kCodeKeypadColumns, rows = kCodeKeypadKeys / kCodeKeypadColumns, row = keypad_at_ / kCodeKeypadColumns;
    const auto go = [&](int r, int c) {
        keypad_at_ = ((r + rows) % rows) * kCodeKeypadColumns + (c + kCodeKeypadColumns) % kCodeKeypadColumns;
        return true;
    };
    switch (input) {
        case PadInput::Up:
        case PadInput::StickUp: return go(row - 1, column);
        case PadInput::Down:
        case PadInput::StickDown: return go(row + 1, column);
        case PadInput::Left:
        case PadInput::StickLeft: return go(row, column - 1);
        case PadInput::Right:
        case PadInput::StickRight: return go(row, column + 1);
        case PadInput::South:
        case PadInput::East:
            if ((input == PadInput::South) != nintendo) pulse(code_keypad_key(keypad_at_));
            else leave_code_screen();
            return true;
        default: return true;
    }
}

void Host::apply_pad() {
    std::array<bool, kKeyCount> want{};
    const Settings& s = store_.active();
    const ControlContext context = control_context();
    const auto held = [&](PadInput p) { return pad_held_[static_cast<std::size_t>(p)] != 0; };
    if (context != ControlContext::CodeEntry) {
        want[key_index(Key::Left)] = held(PadInput::Left) || held(PadInput::StickLeft);
        want[key_index(Key::Right)] = held(PadInput::Right) || held(PadInput::StickRight);
        want[key_index(Key::Down)] = held(PadInput::Down) || held(PadInput::StickDown);
        want[key_index(Key::Up)] = held(PadInput::Up);
    }
    for (std::size_t i = 0; i < kPadSlots; ++i) {
        const auto slot = static_cast<PadSlot>(i);
        if (!held(pad_input(slot))) continue;
        for (const Key k : button_keys(button_action(s, slot), context)) want[key_index(k)] = true;
    }
    // Like the touch controls' stick: up aims a strike and climbs with the glider, a button jumps.
    if (held(PadInput::StickUp) && context != ControlContext::CodeEntry &&
        (s.stick_jumps || context == ControlContext::Screens || touch_.offer().flying || want[key_index(Key::Space)]))
        want[key_index(Key::Up)] = true;
    want[0] = false;
    // Up before a strike, so that the two together are a strike upwards from the first frame.
    static constexpr Key kOrder[] = {Key::Left, Key::Right, Key::Down, Key::Up, Key::Space, Key::Pad5, Key::P};
    for (const Key k : kOrder) {
        const unsigned i = key_index(k);
        if (want[i] == pad_gives_[i]) continue;
        pad_gives_[i] = want[i];
        set_source(k, kPad, want[i]);
    }
}

void Host::pad_removed() {
    if (last_device_ == Device::Pad && gameplay_ && !paused()) open_pause();
}

void Host::focus_lost() {
    touch_.reset();
    gestures_.reset();
    level_pointer_.cancel();
    menu_.lost();
    apply_touch();
}

void Host::note_fullscreen(bool on) {
    store_.active().fullscreen = on;
    layout_menus();
}

void Host::open_overlay() {
    levels_.close();
    menu_.open(Menu::Sheet::settings);
    focus_lost();
}

void Host::open_pause() {
    if (paused()) return;
    menu_.open();
    focus_lost();
}

void Host::open_touch_editor() {
    levels_.close();
    menu_.open(Menu::Sheet::touch);
    focus_lost();
}

void Host::open_level_select() {
    if (levels_.is_open()) return;
    levels_from_pause_ = menu_.paused();
    menu_.open(Menu::Sheet::closed);
    levels_.open(progress_->progress());
    layout_menus();
    focus_lost();
}

void Host::close_menus() {
    menu_.open(Menu::Sheet::closed);
    levels_.close();
    resume();
}

void Host::resume() {
    level_pointer_.cancel();
    for (unsigned i = 0; i < kKeyCount; ++i) forward(static_cast<Key>(i));
}

void Host::handle(LevelResult result) {
    switch (result.kind) {
    case LevelResult::Kind::None: return;
    case LevelResult::Kind::Close:
        levels_.close();
        if (levels_from_pause_) menu_.open();
        else resume();
        return;
    case LevelResult::Kind::PickLevel:
        close_menus();
        start_macro(result.level, result.expert);
        return;
    }
}

void Host::changed(std::string_view id) {
    if (id == "quit") { quit_ = true; return; }
    if (id == "select_level") { open_level_select(); levels_from_pause_ = true; return; }
    if (id == "lose_life" || id == "end_game") {
        resume();
        pulse(id == "lose_life" ? Key::F1 : Key::F2);
        return;
    }
    if (Configuration::item(store_.items(), id)) changes_.emplace_back(id);
    update_presentation();
}

std::vector<std::string> Host::take_changes() {
    std::vector<std::string> out;
    out.swap(changes_);
    return out;
}

// ---- pointers and touch -------------------------------------------------------------------------

void Host::pointer(const PointerInput& p) {
    if (p.phase == PointerInput::Phase::down) {
        last_device_ = Device::Touch;
        layout_menus();
    }
    if (levels_.is_open()) {
        const int scale = menu_scale();
        if (p.phase == PointerInput::Phase::down && level_pointer_.acquire(p.id)) {
            level_x_ = int(p.x) / scale;
            level_y_ = int(p.y) / scale;
        } else if (p.phase == PointerInput::Phase::up && level_pointer_.release(p.id)) {
            handle(levels_.tap(level_x_, level_y_));
        } else if (p.phase == PointerInput::Phase::cancel) level_pointer_.release(p.id);
        return;
    }
    if (menu_.paused()) return;
    if (!menu_.controls_shown() || macro_ != MacroPhase::Idle) return;   // the macro owns the input while it types
    update_context();
    switch (p.phase) {
        case PointerInput::Phase::down: {
            if (menu_picture_ && menu_code_button(static_cast<float>(window_w_), static_cast<float>(window_h_)).contains(p.x, p.y)) {
                pulse(Key::N2);   // the menu's "2": ENTER CODE
                return;
            }
            if (menu_picture_ && menu_continue_button(static_cast<float>(window_w_), static_cast<float>(window_h_)).contains(p.x, p.y)) {
                open_level_select();
                return;
            }
            if (code_entry_) {
                // A key types its digit, BACK leaves. A tap beside them does nothing: it was meant for one.
                const int digit = code_keypad_hit(code_keypad(static_cast<float>(window_w_), static_cast<float>(window_h_)), p.x, p.y);
                if (digit >= 0) pulse(code_keypad_key(digit));
                else if (code_back_button(touch_.layout()).contains(p.x, p.y)) leave_code_screen();
                return;
            }
            touch_.down(p.id, p.x, p.y);
            gestures_.down(p.id, p.x, p.y);
            break;
        }
        case PointerInput::Phase::move:
            touch_.move(p.id, p.x, p.y);
            gestures_.move(p.id, p.x, p.y, static_cast<float>(window_w_), static_cast<float>(window_h_));
            break;
        case PointerInput::Phase::up:
            touch_.up(p.id);
            gestures_.up(p.id);
            break;
        case PointerInput::Phase::cancel:
            touch_.up(p.id);
            gestures_.reset();
            break;
    }
}

void Host::update_context() {
    const ControlContext was = control_context();
    const GameState& s = session_.game().state();
    const ScreenScene& screen = s.frontend.display;
    const bool gameplay = s.active_surface == SceneKind::Gameplay && s.input_log.demo_playback == 0;
    const bool ring = s.active_surface == SceneKind::Screen && screen.kind == ScreenKind::Scroll;
    gestures_.set_swipe(ring && screen.scroll.screen == ScrollScreen::ModeSelect);
    code_entry_ = ring && screen.scroll.screen == ScrollScreen::CodeEntry;
    menu_picture_ = s.active_surface == SceneKind::Screen && screen.kind == ScreenKind::Picture && screen.picture == ScreenPicture::Menu;
    if (gameplay) update_offer();
    if (gameplay != gameplay_ || was != control_context()) {
        // A gamepad button held across the switch means something else there; the directions do not.
        for (std::size_t i = static_cast<std::size_t>(PadInput::South); i < kPadInputs; ++i) pad_held_[i] = 0;
        keypad_at_ = 0;
    }
    if (gameplay == gameplay_) return;
    gameplay_ = gameplay;
    apply_pad();
    // A finger held across the switch must not carry into the other context.
    touch_.reset();
    gestures_.reset();
}

void Host::update_offer() {
    const Game& game = session_.game();
    const GameState& s = game.state();
    const PlayerLife& pl = s.per_life.player;
    const PlayerSlot& p = s.slots.player;
    // The look-around branch of update_player_state_idle, where the view may follow.
    const bool can_look = p.vel_x == 0 && p.vel_y == 0 && !pl.on_platform && !pl.has_glider && pl.attack_anim_lock == 0 && p.blink == 0 &&
                          s.live.header.level_flags.follows_horizontally() && s.per_life.follow.scroll_follow_gate == 0;
    if (can_look != can_look_) {
        can_look_ = can_look;
        look_changed_ = game.now();
    }
    // LOOK comes after a moment of rest and goes as slowly, so that it does not flicker in play.
    TouchOffer offer = touch_.offer();
    if (game.now() - look_changed_ >= kLookDelay) offer.look = can_look;
    offer.strikes = !pl.has_glider;
    offer.flying = pl.has_glider && pl.flight != 0;
    touch_.set_offer(offer);
}

void Host::pulse(Key k) {
    if (pulse_key_ != Key::None) return;   // one pulse at a time: a held finger cannot cascade screens
    pulse_key_ = k;
    pulse_end_ = session_.game().now() + kPulse;
    set_source(k, kTouch, true);
}

// The code screen's own way out is Space. It reads no key while it shows a wrong code, so Space is
// held until it does (Host::advance).
void Host::leave_code_screen() {
    if (pulse_key_ != Key::None && pulse_key_ != Key::Space) set_source(pulse_key_, kTouch, false);
    pulse_key_ = Key::None;
    pulse(Key::Space);
}

void Host::apply_touch() {
    TouchKeys k;
    if (menu_.controls_shown() && !paused()) {
        if (gameplay_) {
            k = touch_.poll();
            gestures_.poll();
        } else {
            touch_.poll();
            const MenuGestures::Result g = gestures_.poll();
            if (g.fire) pulse(Key::Space);
            else if (g.arrow) pulse(g.arrow < 0 ? Key::Up : Key::Down);
        }
    }
    if (k == touch_keys_) return;
    const auto set = [&](Key key, bool now, bool before) {
        if (now != before && key != pulse_key_) set_source(key, kTouch, now);
    };
    set(Key::Left, k.left, touch_keys_.left);
    set(Key::Right, k.right, touch_keys_.right);
    set(Key::Up, k.up, touch_keys_.up);
    set(Key::Down, k.down, touch_keys_.down);
    set(Key::Space, k.fire, touch_keys_.fire);
    set(Key::Pad5, k.look, touch_keys_.look);
    set(Key::P, k.pause, touch_keys_.pause);
    touch_keys_ = k;
}

// ---- time ---------------------------------------------------------------------------------------

void Host::advance(LogicalDuration wall, Uint64 now) {
    menu_now_ = now ? now : menu_now_ + Uint64(wall.to_ns());
    menu_.tick_capture(wall.to_ns());
    const bool was_paused = paused();
    menu_.repeat(menu_now_);
    if (was_paused && !paused()) resume();
    if (paused()) return;   // the wall time of a pause is dropped: no catch-up afterwards
    apply_touch();
    apply_pad();   // the stick upwards depends on what the hero does
    session_.advance(wall);
    record_progress();
    update_context();   // current before the next input arrives
    if (code_entry_ && pulse_key_ == Key::Space && session_.game().state().frontend.code_entry_state == kCodeStateWrong)
        pulse_end_ = session_.game().now() + kPulse;
    if (pulse_key_ != Key::None && session_.game().now() >= pulse_end_) {
        const Key k = pulse_key_;
        pulse_key_ = Key::None;
        set_source(k, kTouch, false);
    }
    step_macro();
}

void Host::record_progress() {
    if (options_.direct_start) return;
    const GameState& s = session_.game().state();
    if (s.active_surface != SceneKind::Gameplay || s.input_log.demo_playback != 0) return;
    progress_->record(s.game.current_level, s.game.expert_mode != 0);
}

// ---- the code macro -----------------------------------------------------------------------------
//
// The menu reads key 2 from the held-key table and opens ENTER CODE. With the program's
// configuration (GameConfig::load_outlasts_key) the screen starts with empty boxes. Without it
// the code screen types the last keyboard byte on its first frame, which is still key 2's make
// code ('2'), unless a later byte replaced it: Tab, pressed at the same instant, is such a byte
// and is "not a code key". The macro handles both: boxes that are not empty are filled up to a
// wrong code first. Break codes (bit 7) are ignored by the screen. A wrong code is shown for 8Ch
// frames, then the boxes clear.
//
// Every stage but expert level 10 has a code of its own (index 0..12h). Expert level 10 (index
// 13h) is started the only way the original allows without playing there: the three codes DEAD,
// C0DE, F00D, each rejected, make the screen take 00NN as index NN - 1; 0014 is index 13h
// (the code screen's history test, runtime/screens_map.cpp cheat_history_matches).

void Host::start_macro(int level, bool expert) {
    if (macro_ != MacroPhase::Idle || !menu_picture_) return;
    if (level < 0 || level >= level_count(expert)) return;
    macro_codes_ = accepted_codes(session_.config());
    const std::size_t index = static_cast<std::size_t>(expert ? level + 10 : level);
    if (index < macro_codes_.size()) {
        macro_sequence_ = {macro_codes_[index], 0, 0, 0};
        macro_sequence_count_ = 1;
    } else {
        macro_sequence_ = {kCheatCodes[0], kCheatCodes[1], kCheatCodes[2], static_cast<u16>(index + 1)};
        macro_sequence_count_ = 4;
        // The three must be rejected: with a configuration that accepts one of them as a level's
        // code there is no way to this level from the code screen.
        for (int i = 0; i < 3; ++i)
            if (std::find(macro_codes_.begin(), macro_codes_.end(), macro_sequence_[static_cast<std::size_t>(i)]) != macro_codes_.end()) return;
    }
    macro_sequence_pos_ = 0;
    load_macro_code();
    macro_level_ = level;
    macro_fill_left_ = 0;
    macro_key_ = Key::None;
    macro_ = MacroPhase::Open;
    const LogicalTime now = session_.game().now();
    macro_start_ = now;
    macro_next_ = now;
    press_open(now);
}

void Host::load_macro_code() {
    const u16 code = macro_sequence_[static_cast<std::size_t>(macro_sequence_pos_)];
    for (int i = 0; i < 4; ++i) macro_digits_[static_cast<std::size_t>(i)] = (code >> (12 - 4 * i)) & 0xF;
    macro_typed_ = 0;
}

void Host::press_open(LogicalTime now) {
    set_source(Key::N2, kMacro, true);
    if (macro_tab_) set_source(Key::Tab, kMacro, true);
    macro_open_held_ = true;
    macro_open_up_ = now + kMacroOpenHold;
    // The menu reads keys only after its fade-in: a press before that is repeated.
    macro_retry_ = now + kMacroRetry;
}

bool Host::press_digit(int digit, LogicalTime now) {
    if (macro_key_ != Key::None || now < macro_next_) return false;
    macro_key_ = code_keypad_key(digit);
    macro_key_up_ = now + kMacroKeyDown;
    set_source(macro_key_, kMacro, true);
    return true;
}

void Host::stop_macro() {
    if (macro_open_held_) {
        set_source(Key::N2, kMacro, false);
        set_source(Key::Tab, kMacro, false);
        macro_open_held_ = false;
    }
    if (macro_key_ != Key::None) set_source(macro_key_, kMacro, false);
    macro_key_ = Key::None;
    macro_ = MacroPhase::Idle;
}

void Host::step_macro() {
    if (macro_ == MacroPhase::Idle) return;
    const LogicalTime now = session_.game().now();
    const GameState& s = session_.game().state();
    if (now - macro_start_ >= kMacroTimeout || s.active_surface == SceneKind::Gameplay) return stop_macro();
    if (macro_open_held_ && now >= macro_open_up_) {
        set_source(Key::N2, kMacro, false);
        set_source(Key::Tab, kMacro, false);
        macro_open_held_ = false;
    }
    if (macro_key_ != Key::None && now >= macro_key_up_) {
        set_source(macro_key_, kMacro, false);
        macro_key_ = Key::None;
        macro_next_ = now + kMacroKeyGap;
    }
    const FrontendState& code = s.frontend;
    const bool code_screen = s.active_surface == SceneKind::Screen && code.display.kind == ScreenKind::Scroll &&
                             code.display.scroll.screen == ScrollScreen::CodeEntry;
    if (macro_ != MacroPhase::Open && !code_screen) return stop_macro();   // left the screen (accepted, or cancelled)
    switch (macro_) {
        case MacroPhase::Open:
            if (code_screen) {
                macro_ = MacroPhase::Settle;
                macro_next_ = now + kMacroSettle;
            } else if (menu_picture_ && !macro_open_held_ && now >= macro_retry_) {
                press_open(now);
            }
            return;
        case MacroPhase::Settle: {
            if (macro_open_held_ || now < macro_next_) return;
            if (code.code_entry_state == kCodeStateWrong) {
                macro_ = MacroPhase::WaitClear;
                return;
            }
            if (code.code_entry_state != 0) return stop_macro();
            if (boxes_empty(code)) {
                macro_ = MacroPhase::Type;
                return;
            }
            // Filler digits complete a wrong code; the digit is one that makes no accepted code.
            int typed = 0;
            u16 prefix = 0;
            while (typed < 4 && code.code_box[static_cast<std::size_t>(typed)] != '[') {
                prefix = static_cast<u16>((prefix << 4) | hex_value(code.code_box[static_cast<std::size_t>(typed)]));
                ++typed;
            }
            macro_fill_left_ = 4 - typed;
            for (int d = 0; d < 16; ++d) {
                u16 v = prefix;
                for (int i = typed; i < 4; ++i) v = static_cast<u16>((v << 4) | d);
                if (std::find(macro_codes_.begin(), macro_codes_.end(), v) == macro_codes_.end()) {
                    macro_fill_digit_ = d;
                    break;
                }
            }
            macro_ = MacroPhase::Fill;
            return;
        }
        case MacroPhase::Fill:
            if (macro_fill_left_ > 0) {
                if (press_digit(macro_fill_digit_, now)) --macro_fill_left_;
            } else if (macro_key_ == Key::None) {
                macro_ = MacroPhase::WaitClear;
            }
            return;
        case MacroPhase::WaitClear:
            if (code.code_entry_state == 2) return stop_macro();
            if (code.code_entry_state == 0 && boxes_empty(code) && macro_key_ == Key::None && now >= macro_next_) macro_ = MacroPhase::Type;
            return;
        case MacroPhase::Type:
            if (macro_typed_ < 4) {
                if (press_digit(macro_digits_[static_cast<std::size_t>(macro_typed_)], now)) ++macro_typed_;
            } else if (macro_key_ == Key::None) {
                macro_ = MacroPhase::Typed;
            }
            return;
        case MacroPhase::Typed:
            // Accepted: the game goes on to the map and the level by itself. Rejected: the next
            // code of the sequence after the wrong-code display, or done.
            if (code.code_entry_state == kCodeStateWrong && macro_sequence_pos_ + 1 < macro_sequence_count_) {
                ++macro_sequence_pos_;
                load_macro_code();
                macro_ = MacroPhase::WaitClear;
            } else if (code.code_entry_state != 0) {
                stop_macro();
            }
            return;
        case MacroPhase::Idle: return;
    }
}

// ---- output -------------------------------------------------------------------------------------

FrameView Host::frame() {
    FrameView frame = session_.frame();
    frame.pixel_aspect = frame_pixel_aspect(store_.active(), frame.width / frame.density, frame.height / frame.density);
    return frame;
}

}  // namespace pre2::app
