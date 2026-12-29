#include "app/host.hpp"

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
constexpr LogicalDuration kPadRepeatDelay = LogicalDuration::from_ns(400'000'000);   // a direction held in a menu
constexpr LogicalDuration kPadRepeat = LogicalDuration::from_ns(90'000'000);
}  // namespace

namespace {

constexpr u8 kCodeStateWrong = 1;   // RingView::code_state

constexpr u32 kButtonBody = argb(0x000000, 85);   // under the gamepad's hints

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

bool boxes_empty(const RingView& r) {
    return std::all_of(r.code_box.begin(), r.code_box.end(), [](u8 c) { return c == '['; });
}

int hex_value(u8 c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return 0;
}

}  // namespace

Host::Host(GameSession& session, SettingsStore& settings, const HostOptions& options, ProgressStore* progress)
    : session_(session), store_(settings), options_(options), progress_(progress ? progress : &own_progress_) {
    if (options.pad_first) last_device_ = Device::Pad;
    update_presentation();
    update_context();
}

void Host::set_window(int width, int height) {
    if (width <= 0 || height <= 0) return;
    window_w_ = width;
    window_h_ = height;
    touch_.set_size(static_cast<float>(width), static_cast<float>(height));
    editor_.set_size(static_cast<float>(width), static_cast<float>(height));
    update_presentation();
}

// The presentation, the audio mode, and the widescreen simulation's request for the game's next
// level start (a level that runs keeps the width it latched; docs/WIDESCREEN_SIMULATION.md).
void Host::update_presentation() {
    session_.set_presentation(presenter_settings(store_.active(), window_w_, window_h_));
    session_.set_wide_simulation(static_cast<u16>(simulation_width(store_.active(), window_w_, window_h_)));
    session_.set_modern_camera(store_.active().modern_camera);
    session_.set_responsive_controls(store_.active().responsive_controls);
    touch_.set_arrangement(store_.active().touch);
    const Settings& s = store_.active();
    AudioSettings a;
    a.enhanced = s.audio == AudioMode::Enhanced;
    a.music_gain = static_cast<float>(s.music_volume) / 100.0f;
    a.effects_gain = static_cast<float>(s.effects_volume) / 100.0f;
    a.spatial = s.spatial_effects;
    session_.set_audio(a);
}

OverlayContext Host::overlay_context() const {
    OverlayContext c;
    c.hd_tiles = session_.has_tiles();
    c.audio_available = options_.audio_available;
    c.windowed = options_.windowed;
    c.vsync_supported = options_.vsync_supported;
    c.touch = options_.touch;
    c.pad = last_device_ == Device::Pad;
    c.pad_style = pad_style_;
    c.key_chars = key_chars_;
    c.save_problem = store_.save_problem();
    return c;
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
        if (swallowed_ == k) swallowed_ = Key::None;
        for (Key& g : key_gives_[i]) {
            if (g != Key::None && --key_holders_[key_index(g)] == 0) set_source(g, kDevice, false);
            g = Key::None;
        }
        return;
    }
    if (paused()) {
        if (!repeat) last_device_ = Device::Keyboard;
        menu_key(k, repeat);
        return;
    }
    if (k == Key::F10) {   // the overlay's key: never the game's
        if (!repeat) {
            last_device_ = Device::Keyboard;
            open_overlay();
        }
        return;
    }
    if (repeat) {
        for (const Key g : key_gives_[i])
            if (g != Key::None && game_down_[key_index(g)]) session_.key(g, true);   // typematic repeat, as the PC delivers it
        return;
    }
    last_device_ = Device::Keyboard;
    update_context();
    key_gives_[i] = keyboard_keys(store_.active(), k, control_context());
    for (const Key g : key_gives_[i])
        if (g != Key::None && key_holders_[key_index(g)]++ == 0) set_source(g, kDevice, true);
}

void Host::menu_key(Key k, bool repeat) {
    if (overlay_.is_open() && overlay_.capturing()) {
        if (repeat) return;
        swallowed_ = k;
        handle(overlay_.capture_key(k, store_.active()));
        return;
    }
    if (repeat && k == swallowed_) return;
    switch (k) {
        case Key::Up: menu_command(UiCommand::Up); break;
        case Key::Down: menu_command(UiCommand::Down); break;
        case Key::Left: menu_command(UiCommand::Left); break;
        case Key::Right: menu_command(UiCommand::Right); break;
        case Key::Enter:
        case Key::Space:
            if (!repeat || overlay_.is_open()) menu_command(UiCommand::Activate);
            break;
        case Key::Delete:
        case Key::Backspace:
            if (!repeat) menu_command(UiCommand::Clear);
            break;
        case Key::Tab: {
            const bool shift = key_down_[key_index(Key::LeftShift)] || key_down_[key_index(Key::RightShift)];
            menu_command(shift ? UiCommand::PrevTab : UiCommand::NextTab);
            break;
        }
        case Key::PageUp: menu_command(UiCommand::PrevTab); break;
        case Key::PageDown: menu_command(UiCommand::NextTab); break;
        case Key::Esc:
            if (!repeat) menu_command(UiCommand::Close);
            break;
        case Key::F10:
            if (repeat) break;
            if (overlay_.is_open()) menu_command(UiCommand::Close);
            else open_overlay();
            break;
        default: break;
    }
}

// ---- gamepads -----------------------------------------------------------------------------------

void Host::pad(PadInput input, bool down, PadStyle style, unsigned pad) {
    if (input >= PadInput::Count || pad > 7) return;
    u8& held = pad_held_[static_cast<std::size_t>(input)];
    const auto bit = static_cast<u8>(1u << pad);
    if (!down) {
        if (pad_repeat_ == input) pad_repeat_ = PadInput::Count;
        held = static_cast<u8>(held & ~bit);
        apply_pad();
        return;
    }
    last_device_ = Device::Pad;
    pad_style_ = style;
    if (paused()) {
        menu_pad(input);
        return;
    }
    update_context();
    if (input == PadInput::Guide || (pad_slot(input) != PadSlot::Count && button_action(store_.active(), pad_slot(input)) == Action::Menu)) {
        open_pause();
        return;
    }
    if (macro_ != MacroPhase::Idle || screen_pad(input)) return;   // the macro owns the input while it types
    held = static_cast<u8>(held | bit);
    apply_pad();
}

// A press in the menus. The confirming button is where the player's own console has it.
void Host::menu_pad(PadInput input) {
    const PadSlot slot = pad_slot(input);
    if (overlay_.is_open() && overlay_.capturing()) {
        if (slot != PadSlot::Count) handle(overlay_.capture_button(slot, store_.active()));
        else if (input == PadInput::Guide) overlay_.cancel_capture();
        return;
    }
    const bool nintendo = pad_style_ == PadStyle::Nintendo;
    const auto command = [&](UiCommand c) {
        menu_command(c);
        if (c == UiCommand::Up || c == UiCommand::Down || c == UiCommand::Left || c == UiCommand::Right) {
            pad_repeat_ = input;
            pad_repeat_in_ = kPadRepeatDelay;
        }
    };
    switch (input) {
        case PadInput::Up:
        case PadInput::StickUp: return command(UiCommand::Up);
        case PadInput::Down:
        case PadInput::StickDown: return command(UiCommand::Down);
        case PadInput::Left:
        case PadInput::StickLeft: return command(UiCommand::Left);
        case PadInput::Right:
        case PadInput::StickRight: return command(UiCommand::Right);
        case PadInput::South: return command(nintendo ? UiCommand::Close : UiCommand::Activate);
        case PadInput::East: return command(nintendo ? UiCommand::Activate : UiCommand::Close);
        case PadInput::West: return command(UiCommand::Clear);
        case PadInput::LeftShoulder: return command(UiCommand::PrevTab);
        case PadInput::RightShoulder: return command(UiCommand::NextTab);
        case PadInput::Start:
        case PadInput::Guide: return command(UiCommand::Close);
        default:
            if (button_action(store_.active(), slot) == Action::Menu) command(UiCommand::Close);
            return;
    }
}

void Host::repeat_pad(LogicalDuration wall) {
    if (pad_repeat_ == PadInput::Count) return;
    if (!paused()) {
        pad_repeat_ = PadInput::Count;
        return;
    }
    if (pad_repeat_in_ > wall) {
        pad_repeat_in_ = pad_repeat_in_ - wall;
        return;
    }
    menu_pad(pad_repeat_);
    pad_repeat_in_ = kPadRepeat;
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

void Host::back() {
    if (paused()) menu_command(UiCommand::Close);
    else if (code_entry_ && macro_ == MacroPhase::Idle) leave_code_screen();
    else open_pause();
}

void Host::focus_lost() {
    touch_.reset();
    gestures_.reset();
    ui_pointer_down_ = false;
    editor_.lost();
    apply_touch();
}

void Host::note_fullscreen(bool on) { store_.active().fullscreen = on; }

// ---- menus --------------------------------------------------------------------------------------

void Host::open_overlay() {
    if (overlay_.is_open()) return;
    overlay_from_pause_ = pause_.is_open();
    pause_.close();
    levels_.close();
    overlay_.open();
    focus_lost();
}

void Host::open_pause() {
    if (paused()) return;
    open_pause_menu();
    focus_lost();
}

void Host::open_pause_menu() { pause_.open(menu_picture_ && macro_ == MacroPhase::Idle, gameplay_, options_.touch); }

void Host::open_touch_editor() {
    if (editor_.is_open() || !options_.touch) return;
    editor_from_overlay_ = overlay_.is_open();
    overlay_.close();
    pause_.close();
    levels_.close();
    editor_.open(store_.active(), static_cast<float>(window_w_), static_cast<float>(window_h_));
    focus_lost();
}

void Host::close_touch_editor(bool keep) {
    if (editor_.finish(keep, store_.active())) {
        commit_changed(SettingId::TouchOpacity, SettingId::KeyFirst);
        update_presentation();
    }
    if (editor_from_overlay_) overlay_.open();
    else open_pause_menu();
}

void Host::open_level_select() {
    if (overlay_.is_open() || levels_.is_open()) return;
    levels_from_pause_ = pause_.is_open();
    pause_.close();
    levels_.open(progress_->progress());
    focus_lost();
}

void Host::close_menus() {
    overlay_.close();
    pause_.close();
    levels_.close();
    if (editor_.is_open()) editor_.finish(false, store_.active());
    resume();
}

void Host::resume() {
    ui_pointer_down_ = false;
    for (unsigned i = 0; i < kKeyCount; ++i) forward(static_cast<Key>(i));
}

void Host::menu_command(UiCommand c) {
    if (editor_.is_open()) {   // it needs a finger; whatever else means yes or back keeps what was done
        if (c == UiCommand::Close || c == UiCommand::Activate) close_touch_editor(true);
    } else if (overlay_.is_open()) handle(overlay_.command(c, store_.active(), overlay_context()));
    else if (levels_.is_open()) handle(levels_.command(c));
    else if (pause_.is_open()) handle(pause_.command(c));
}

void Host::handle(const UiAction& a) {
    switch (a.kind) {
        case UiAction::Kind::None: return;
        case UiAction::Kind::Changed: changed(a.id); return;
        case UiAction::Kind::ControlsChanged:
            commit_changed(SettingId::TouchOpacity, SettingId::Count);
            update_presentation();
            return;
        case UiAction::Kind::EditTouch: open_touch_editor(); return;
        case UiAction::Kind::Close:
            if (levels_.is_open()) {
                levels_.close();
                if (levels_from_pause_) open_pause_menu();
                else resume();
                return;
            }
            overlay_.close();
            if (overlay_from_pause_) open_pause_menu();   // back where the settings were opened from
            else resume();
            return;
        case UiAction::Kind::Resume: close_menus(); return;
        case UiAction::Kind::OpenSettings: open_overlay(); return;
        case UiAction::Kind::LoseLife:
        case UiAction::Kind::EndGame:
            close_menus();
            pulse(a.kind == UiAction::Kind::LoseLife ? Key::F1 : Key::F2);   // life_keys_end_frame
            return;
        case UiAction::Kind::Quit:
            quit_ = true;
            close_menus();
            return;
        case UiAction::Kind::OpenLevelSelect: open_level_select(); return;
        case UiAction::Kind::PickLevel:
            close_menus();
            start_macro(a.level, a.expert);
            return;
    }
}

void Host::changed(SettingId id) {
    store_.commit(id);
    changes_.push_back(id);
    update_presentation();
}

void Host::commit_changed(SettingId from, SettingId to) {
    std::vector<SettingId> ids;
    for (auto i = static_cast<std::size_t>(from); i < static_cast<std::size_t>(to); ++i)
        if (const auto id = static_cast<SettingId>(i); !same_setting(store_.active(), store_.saved().values, id)) ids.push_back(id);
    if (!ids.empty()) store_.commit(ids);
}

std::vector<SettingId> Host::take_changes() {
    std::vector<SettingId> out;
    out.swap(changes_);
    return out;
}

// ---- pointers and touch -------------------------------------------------------------------------

void Host::pointer(const PointerInput& p) {
    if (p.phase == PointerInput::Phase::Down) {
        const bool hidden = options_.touch && pad_in_use() && !paused();
        last_device_ = Device::Touch;
        if (hidden) return;   // the first finger only brings the touch controls back
    }
    const int scale = ui_scale(window_w_, window_h_, options_.touch);
    if (editor_.is_open()) {
        // One finger at a time.
        if (p.phase == PointerInput::Phase::Down && !ui_pointer_down_) {
            ui_pointer_down_ = true;
            ui_pointer_id_ = p.id;
            editor_.down(p.x, p.y, scale);
        } else if (ui_pointer_down_ && p.id == ui_pointer_id_) {
            if (p.phase == PointerInput::Phase::Move) {
                editor_.move(p.x, p.y);
                return;
            }
            ui_pointer_down_ = false;
            if (p.phase == PointerInput::Phase::Cancel) editor_.lost();
            else if (const TouchEditor::Result r = editor_.up(p.x, p.y); r != TouchEditor::Result::Open) close_touch_editor(r == TouchEditor::Result::Done);
        }
        return;
    }
    if (paused()) {
        // Menus: a tap is a press and a release of one pointer; it acts where it went down.
        if (p.phase == PointerInput::Phase::Down && !ui_pointer_down_) {
            ui_pointer_down_ = true;
            ui_pointer_id_ = p.id;
            ui_down_x_ = p.x;
            ui_down_y_ = p.y;
            ui_dragged_ = false;
        } else if (p.phase == PointerInput::Phase::Move && ui_pointer_down_ && p.id == ui_pointer_id_ && overlay_.is_open() && !overlay_.capturing()) {
            // Dragged by a row or more: the list moves, and letting go chooses nothing.
            const float row = static_cast<float>(overlay_.row_height() * scale);
            if (const int by = static_cast<int>((p.y - ui_down_y_) / row); by != 0) {
                overlay_.scroll(by);
                ui_down_y_ += static_cast<float>(by) * row;
                ui_dragged_ = true;
            }
        } else if (p.phase == PointerInput::Phase::Up && ui_pointer_down_ && p.id == ui_pointer_id_) {
            ui_pointer_down_ = false;
            if (ui_dragged_) return;
            const int x = static_cast<int>(ui_down_x_) / scale, y = static_cast<int>(ui_down_y_) / scale;
            // The button that opened the pause dialog closes it, too.
            if (options_.touch && pause_.is_open() && touch_hits(touch_.layout().menu, ui_down_x_, ui_down_y_)) back();
            else if (overlay_.is_open()) handle(overlay_.tap(x, y, store_.active(), overlay_context()));
            else if (levels_.is_open()) handle(levels_.tap(x, y));
            else if (pause_.is_open()) handle(pause_.tap(x, y));
        } else if (p.phase == PointerInput::Phase::Cancel) {
            ui_pointer_down_ = false;
        }
        return;
    }
    if (!options_.touch || macro_ != MacroPhase::Idle) return;   // the macro owns the input while it types
    update_context();
    switch (p.phase) {
        case PointerInput::Phase::Down: {
            if (touch_hits(touch_.layout().menu, p.x, p.y)) {
                open_pause();
                return;
            }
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
        case PointerInput::Phase::Move:
            touch_.move(p.id, p.x, p.y);
            gestures_.move(p.id, p.x, p.y, static_cast<float>(window_w_), static_cast<float>(window_h_));
            break;
        case PointerInput::Phase::Up:
            touch_.up(p.id);
            gestures_.up(p.id);
            break;
        case PointerInput::Phase::Cancel:
            touch_.up(p.id);
            gestures_.reset();
            break;
    }
}

void Host::update_context() {
    const ControlContext was = control_context();
    const Scene& s = session_.game().scene();
    const bool gameplay = s.kind == SceneKind::Gameplay && session_.game().state().input_log.demo_playback == 0;
    const bool ring = s.kind == SceneKind::Screen && s.screen.kind == ScreenKind::Ring;
    gestures_.set_swipe(ring && s.screen.ring.screen == RingScreen::ModeSelect);
    code_entry_ = ring && s.screen.ring.screen == RingScreen::CodeEntry;
    menu_picture_ = s.kind == SceneKind::Screen && s.screen.kind == ScreenKind::Picture && s.screen.picture == ScreenPicture::Menu;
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
    if (options_.touch && !paused()) {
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

void Host::advance(LogicalDuration wall) {
    overlay_.tick(wall);
    repeat_pad(wall);
    if (paused()) return;   // the wall time of a pause is dropped: no catch-up afterwards
    apply_touch();
    apply_pad();   // the stick upwards depends on what the hero does
    session_.advance(wall);
    record_progress();
    update_context();   // current before the next input arrives
    if (code_entry_ && pulse_key_ == Key::Space && session_.game().scene().screen.ring.code_state == kCodeStateWrong)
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
    const Game& g = session_.game();
    if (g.scene().kind != SceneKind::Gameplay || g.state().input_log.demo_playback != 0) return;
    progress_->record(g.state().game.current_level, g.state().game.expert_mode != 0);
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
    const Scene& s = session_.game().scene();
    if (now - macro_start_ >= kMacroTimeout || s.kind == SceneKind::Gameplay) return stop_macro();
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
    const RingView& ring = s.screen.ring;
    const bool code_screen = s.kind == SceneKind::Screen && s.screen.kind == ScreenKind::Ring && ring.screen == RingScreen::CodeEntry;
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
            if (ring.code_state == kCodeStateWrong) {
                macro_ = MacroPhase::WaitClear;
                return;
            }
            if (ring.code_state != 0) return stop_macro();
            if (boxes_empty(ring)) {
                macro_ = MacroPhase::Type;
                return;
            }
            // Filler digits complete a wrong code; the digit is one that makes no accepted code.
            int typed = 0;
            u16 prefix = 0;
            while (typed < 4 && ring.code_box[static_cast<std::size_t>(typed)] != '[') {
                prefix = static_cast<u16>((prefix << 4) | hex_value(ring.code_box[static_cast<std::size_t>(typed)]));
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
            if (ring.code_state == 2) return stop_macro();
            if (ring.code_state == 0 && boxes_empty(ring) && macro_key_ == Key::None && now >= macro_next_) macro_ = MacroPhase::Type;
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
            if (ring.code_state == kCodeStateWrong && macro_sequence_pos_ + 1 < macro_sequence_count_) {
                ++macro_sequence_pos_;
                load_macro_code();
                macro_ = MacroPhase::WaitClear;
            } else if (ring.code_state != 0) {
                stop_macro();
            }
            return;
        case MacroPhase::Idle: return;
    }
}

// ---- output -------------------------------------------------------------------------------------

const FrameView& Host::frame() {
    view_ = session_.frame();
    view_.pixel_aspect = frame_pixel_aspect(store_.active(), view_.width / view_.density, view_.height / view_.density);
    return view_;
}

void Host::draw_touch(UiCanvas& c, int scale) {
    const TouchLayout& l = touch_.layout();
    const double k = 1.0 / scale;
    const u32 line = argb(0xFFFFFF, 150), fill = argb(0xFFFFFF, 50), held = argb(0xFFE080, 140), label = argb(0xFFFFFF, 220);
    if (macro_ != MacroPhase::Idle) {
        const std::string name = "LEVEL " + std::to_string(macro_level_ + 1);
        const Rect r{c.width() / 2 - UiCanvas::text_width(name) / 2 - 6, c.height() - 22, UiCanvas::text_width(name) + 12, 14};
        c.fill(r, argb(0x000000, 140));
        c.text(r.x + 6, r.y + 3, name, label);
        return;
    }
    const bool by_pad = pad_in_use();
    if (!by_pad) draw_menu_corner(c, scale);   // in every context
    const auto menu_button = [&](const TouchButtonRect& b, bool on, const std::string& name) {
        Rect r{static_cast<int>(b.x * k), static_cast<int>(b.y * k), static_cast<int>(b.w * k), static_cast<int>(b.h * k)};
        if (by_pad) {   // a hint, not something to touch: as big as its words
            r.h = 14;
            r.w = UiCanvas::text_width(name) + 10;
            r.x = std::clamp(r.x, 4, std::max(4, c.width() - r.w - 4));
            c.fill(r, kButtonBody);
        }
        c.fill(r, on ? held : fill);
        c.frame(r, line);
        c.text(r.x + r.w / 2 - UiCanvas::text_width(name) / 2, r.y + r.h / 2 - 4, name, label);
    };
    const auto hint = [&](PadSlot b) { return by_pad ? std::string(button_name(b, pad_style_)) + ": " : std::string(); };
    if (menu_picture_) {
        const float ww = static_cast<float>(window_w_), wh = static_cast<float>(window_h_);
        menu_button(menu_continue_button(ww, wh), false, hint(PadSlot::North) + "CONTINUE");
        menu_button(menu_code_button(ww, wh), pulse_key_ == Key::N2, hint(PadSlot::West) + "PASSWORD");   // the menu picture's own word for its key 2
    }
    if (code_entry_) {
        menu_button(code_back_button(l), pulse_key_ == Key::Space, hint(pad_style_ == PadStyle::Nintendo ? PadSlot::South : PadSlot::East) + "BACK");
        const CodeKeypad pad = code_keypad(static_cast<float>(window_w_), static_cast<float>(window_h_));
        for (int i = 0; i < kCodeKeypadKeys; ++i) {
            const double x = (pad.x0 + (i % kCodeKeypadColumns) * pad.key_w + pad.gap) * k;
            const double y = (pad.y0 + (i / kCodeKeypadColumns) * pad.key_h + pad.gap) * k;
            const Rect r{static_cast<int>(x), static_cast<int>(y), static_cast<int>((pad.key_w - 2 * pad.gap) * k),
                                   static_cast<int>((pad.key_h - 2 * pad.gap) * k)};
            const bool on = by_pad && i == keypad_at_;
            if (by_pad) c.fill(r, kButtonBody);
            c.fill(r, pulse_key_ == code_keypad_key(i) ? held : fill);
            c.frame(r, on ? dialog_colour::kTitle : line, on ? 2 : 1);
            const char name[2] = {kCodeKeypadLabels[i], 0};
            c.text(r.x + r.w / 2 - 4, r.y + r.h / 2 - 4, name, label);
        }
    }
    if (!gameplay_ || by_pad) return;
    const int opacity = store_.active().touch_opacity;
    if (l.fixed_stick && !touch_.stick_active()) {
        draw_touch_part(c, TouchPart::Stick, l.stick, k, {false, false, false, false, opacity});
    } else if (touch_.stick_active()) {
        c.ring(touch_.base_x() * k, touch_.base_y() * k, l.stick.r * k, 2, line);
        c.disc(touch_.knob_x() * k, touch_.knob_y() * k, l.knob_radius * k, held);
    }
    for (std::size_t i = 0; i < kTouchButtons; ++i) {
        const auto b = static_cast<TouchButton>(i);
        if (touch_.shown(b)) draw_touch_part(c, static_cast<TouchPart>(i), l.button(b), k, {touch_.held(b), touch_.offer().flying, false, false, opacity});
    }
}

void Host::draw_menu_corner(UiCanvas& c, int scale) const {
    draw_touch_part(c, TouchPart::Menu, touch_.layout().menu, 1.0 / scale, {false, false, false, false, store_.active().touch_opacity});
}

UiLayer Host::ui() {
    const bool menus = paused();
    const bool pad_hints = pad_in_use() && (menu_picture_ || code_entry_ || code_macro_active());
    if (!menus && !(options_.touch || pad_hints)) return {};
    const int scale = ui_scale(window_w_, window_h_, options_.touch);
    const int w = std::max(1, window_w_ / scale), h = std::max(1, window_h_ / scale);
    if (menus) {
        shown_touch_.reset();
    } else {
        // Most frames have identical controls. Skip the clear, redraw and full
        // pixel comparison, even while the game picture underneath changes.
        std::array<bool, kTouchButtons> buttons_held{};
        for (std::size_t b = 0; b < kTouchButtons; ++b) buttons_held[b] = touch_.held(static_cast<TouchButton>(b));
        const TouchPicture touch{window_w_, window_h_, code_macro_active() ? macro_level_ : -1,
                                 menu_picture_, code_entry_, gameplay_, pad_in_use(), keypad_at_, pad_style_, pulse_key_,
                                 touch_.offer(), buttons_held, touch_.stick_active(),
                                 touch_.base_x(), touch_.base_y(), touch_.knob_x(), touch_.knob_y()};
        if (shown_touch_ == touch) return {w, h, shown_ui_, ui_version_, canvas_.drawing()};
        shown_touch_ = touch;
    }
    if (canvas_.width() != w || canvas_.height() != h) canvas_.resize(w, h);
    else canvas_.clear();
    if (editor_.is_open()) editor_.draw(canvas_, scale);
    else if (overlay_.is_open()) overlay_.draw(canvas_, store_.active(), overlay_context());
    else if (levels_.is_open()) levels_.draw(canvas_, options_.touch);
    else if (pause_.is_open()) {
        pause_.draw(canvas_, options_.touch);
        if (options_.touch && !pad_in_use()) draw_menu_corner(canvas_, scale);
    } else draw_touch(canvas_, scale);
    if (canvas_.pixels() != shown_ui_) {
        shown_ui_ = canvas_.pixels();
        ++ui_version_;
    }
    return {w, h, shown_ui_, ui_version_, canvas_.drawing()};
}

}  // namespace pre2::app
