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

// The round touch buttons: dark enough to be seen on the sky, light enough to see the game through.
constexpr u32 kButtonBody = argb(0x000000, 85), kButtonShadow = argb(0x000000, 200);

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
    update_presentation();
    update_context();
}

void Host::set_window(int width, int height) {
    if (width <= 0 || height <= 0) return;
    window_w_ = width;
    window_h_ = height;
    touch_.set_size(static_cast<float>(width), static_cast<float>(height));
    update_presentation();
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
}

OverlayContext Host::overlay_context() const {
    OverlayContext c;
    c.audio_available = options_.audio_available;
    c.windowed = options_.windowed;
    c.vsync_supported = options_.vsync_supported;
    c.touch = options_.touch;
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

void Host::key(Key k, bool down) {
    if (k == Key::None) return;
    const unsigned i = key_index(k);
    const bool repeat = down && (sources_[i] & kDevice) != 0;
    if (paused()) {
        set_source(k, kDevice, down);
        if (!down) return;
        if (overlay_.is_open()) {
            switch (k) {
                case Key::Up: menu_command(UiCommand::Up); break;
                case Key::Down: menu_command(UiCommand::Down); break;
                case Key::Left: menu_command(UiCommand::Left); break;
                case Key::Right: menu_command(UiCommand::Right); break;
                case Key::Enter:
                case Key::Space: menu_command(UiCommand::Activate); break;
                case Key::Tab: {
                    const bool shift = sources_[key_index(Key::LeftShift)] || sources_[key_index(Key::RightShift)];
                    menu_command(shift ? UiCommand::PrevTab : UiCommand::NextTab);
                    break;
                }
                case Key::PageUp: menu_command(UiCommand::PrevTab); break;
                case Key::PageDown: menu_command(UiCommand::NextTab); break;
                case Key::Esc:
                case Key::F10:
                    if (!repeat) menu_command(UiCommand::Close);
                    break;
                default: break;
            }
        } else {
            switch (k) {
                case Key::Up: menu_command(UiCommand::Up); break;
                case Key::Down: menu_command(UiCommand::Down); break;
                case Key::Left: menu_command(UiCommand::Left); break;
                case Key::Right: menu_command(UiCommand::Right); break;
                case Key::Enter:
                case Key::Space:
                    if (!repeat) menu_command(UiCommand::Activate);
                    break;
                case Key::Esc:
                    if (!repeat) menu_command(UiCommand::Close);
                    break;
                case Key::F10:
                    if (!repeat) open_overlay();
                    break;
                default: break;
            }
        }
        return;
    }
    if (k == Key::F10) {   // the overlay's key: never the game's
        if (down && !repeat) open_overlay();
        sources_[i] = 0;
        return;
    }
    if (repeat) {
        if (game_down_[i]) session_.key(k, true);   // typematic repeat, as the PC delivers it
        return;
    }
    set_source(k, kDevice, down);
}

void Host::pad(PadInput input, bool down) {
    if (!down) return;
    if (!paused()) {
        if (input == PadInput::Guide) open_pause();
        return;
    }
    switch (input) {
        case PadInput::Up: menu_command(UiCommand::Up); break;
        case PadInput::Down: menu_command(UiCommand::Down); break;
        case PadInput::Left: menu_command(UiCommand::Left); break;
        case PadInput::Right: menu_command(UiCommand::Right); break;
        case PadInput::South: menu_command(UiCommand::Activate); break;
        case PadInput::East:
        case PadInput::Start:
        case PadInput::Guide: menu_command(UiCommand::Close); break;
        case PadInput::LeftShoulder: menu_command(UiCommand::PrevTab); break;
        case PadInput::RightShoulder: menu_command(UiCommand::NextTab); break;
        default: break;
    }
}

void Host::back() {
    if (paused()) menu_command(UiCommand::Close);
    else open_pause();
}

void Host::focus_lost() {
    touch_.reset();
    gestures_.reset();
    ui_pointer_down_ = false;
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
    pause_.open(menu_picture_ && macro_ == MacroPhase::Idle, gameplay_);
    focus_lost();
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
    resume();
}

void Host::resume() {
    ui_pointer_down_ = false;
    for (unsigned i = 0; i < kKeyCount; ++i) forward(static_cast<Key>(i));
}

void Host::menu_command(UiCommand c) {
    if (overlay_.is_open()) handle(overlay_.command(c, store_.active(), overlay_context()));
    else if (levels_.is_open()) handle(levels_.command(c));
    else if (pause_.is_open()) handle(pause_.command(c));
}

void Host::handle(const UiAction& a) {
    switch (a.kind) {
        case UiAction::Kind::None: return;
        case UiAction::Kind::Changed: changed(a.id); return;
        case UiAction::Kind::Close:
            if (levels_.is_open()) {
                levels_.close();
                if (levels_from_pause_) pause_.open(menu_picture_ && macro_ == MacroPhase::Idle);
                else resume();
                return;
            }
            overlay_.close();
            if (overlay_from_pause_) pause_.open(false, gameplay_);   // back where the settings were opened from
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

std::vector<SettingId> Host::take_changes() {
    std::vector<SettingId> out;
    out.swap(changes_);
    return out;
}

// ---- pointers and touch -------------------------------------------------------------------------

void Host::pointer(const PointerInput& p) {
    const int scale = ui_scale(window_w_, window_h_, options_.touch);
    if (paused()) {
        // Menus: a tap is a press and a release of one pointer; it acts where it went down.
        if (p.phase == PointerInput::Phase::Down && !ui_pointer_down_) {
            ui_pointer_down_ = true;
            ui_pointer_id_ = p.id;
            ui_down_x_ = p.x;
            ui_down_y_ = p.y;
        } else if (p.phase == PointerInput::Phase::Up && ui_pointer_down_ && p.id == ui_pointer_id_) {
            ui_pointer_down_ = false;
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
                // A key types its digit; a tap anywhere else is the screen's own fire (leave).
                const int digit = code_keypad_hit(code_keypad(static_cast<float>(window_w_), static_cast<float>(window_h_)), p.x, p.y);
                if (digit >= 0) {
                    pulse(code_keypad_key(digit));
                    return;
                }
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
    const Scene& s = session_.game().scene();
    const bool gameplay = s.kind == SceneKind::Gameplay && session_.game().state().input_log.demo_playback == 0;
    const bool ring = s.kind == SceneKind::Screen && s.screen.kind == ScreenKind::Ring;
    gestures_.set_swipe(ring && s.screen.ring.screen == RingScreen::ModeSelect);
    code_entry_ = ring && s.screen.ring.screen == RingScreen::CodeEntry;
    menu_picture_ = s.kind == SceneKind::Screen && s.screen.kind == ScreenKind::Picture && s.screen.picture == ScreenPicture::Menu;
    if (gameplay) update_offer();
    if (gameplay == gameplay_) return;
    gameplay_ = gameplay;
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
    touch_keys_ = k;
}

// ---- time ---------------------------------------------------------------------------------------

void Host::advance(LogicalDuration wall) {
    if (paused()) return;   // the wall time of a pause is dropped: no catch-up afterwards
    apply_touch();
    session_.advance(wall);
    record_progress();
    update_context();   // current before the next input arrives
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
            if (ring.code_state == 1) {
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
            if (ring.code_state == 1 && macro_sequence_pos_ + 1 < macro_sequence_count_) {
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
    view_.pixel_aspect = frame_pixel_aspect(store_.active(), view_.width, view_.height);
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
    draw_menu_corner(c, scale);   // in every context
    if (menu_picture_) {
        const auto menu_button = [&](const TouchButtonRect& b, bool on, const char* name) {
            const Rect r{static_cast<int>(b.x * k), static_cast<int>(b.y * k), static_cast<int>(b.w * k), static_cast<int>(b.h * k)};
            c.fill(r, on ? held : fill);
            c.frame(r, line);
            c.text(r.x + r.w / 2 - UiCanvas::text_width(name) / 2, r.y + r.h / 2 - 4, name, label);
        };
        const float ww = static_cast<float>(window_w_), wh = static_cast<float>(window_h_);
        menu_button(menu_continue_button(ww, wh), false, "CONTINUE");
        menu_button(menu_code_button(ww, wh), pulse_key_ == Key::N2, "PASSWORD");   // the menu picture's own word for its key 2
    }
    if (code_entry_) {
        const CodeKeypad pad = code_keypad(static_cast<float>(window_w_), static_cast<float>(window_h_));
        for (int i = 0; i < kCodeKeypadKeys; ++i) {
            const double x = (pad.x0 + (i % kCodeKeypadColumns) * pad.key_w + pad.gap) * k;
            const double y = (pad.y0 + (i / kCodeKeypadColumns) * pad.key_h + pad.gap) * k;
            const Rect r{static_cast<int>(x), static_cast<int>(y), static_cast<int>((pad.key_w - 2 * pad.gap) * k),
                                   static_cast<int>((pad.key_h - 2 * pad.gap) * k)};
            c.fill(r, pulse_key_ == code_keypad_key(i) ? held : fill);
            c.frame(r, line);
            const char name[2] = {kCodeKeypadLabels[i], 0};
            c.text(r.x + r.w / 2 - 4, r.y + r.h / 2 - 4, name, label);
        }
    }
    if (!gameplay_) return;
    if (touch_.stick_active()) {
        c.ring(touch_.base_x() * k, touch_.base_y() * k, l.stick_radius * k, 2, line);
        c.disc(touch_.knob_x() * k, touch_.knob_y() * k, l.knob_radius * k, held);
    }
    // A name, for the smaller ones with a picture above it.
    const auto button = [&](TouchButton b, const char* name, std::span<const char* const> picture = {}) {
        if (!touch_.shown(b)) return;
        const TouchCircle& at = l.button(b);
        const int x = static_cast<int>(at.x * k), y = static_cast<int>(at.y * k);
        c.disc(at.x * k, at.y * k, at.r * k, touch_.held(b) ? held : kButtonBody);
        c.ring(at.x * k, at.y * k, at.r * k, 2, line);
        const int height = static_cast<int>(picture.size());
        const int top = y - (height + (height != 0 ? 2 : 0) + 8) / 2;
        // A shadow first: the game's sky and clouds are as bright as the letters.
        for (const auto& [shift, color] : {std::pair{1, kButtonShadow}, {0, label}}) {
            for (int row = 0; row < height; ++row) {
                const std::string_view cells = picture[static_cast<std::size_t>(row)];
                for (int i = 0; i < static_cast<int>(cells.size()); ++i)
                    if (cells[static_cast<std::size_t>(i)] != ' ') c.fill({x - static_cast<int>(cells.size()) / 2 + i + shift, top + row + shift, 1, 1}, color);
            }
            c.text(x - UiCanvas::text_width(name) / 2 + shift, top + (height != 0 ? height + 2 : 0) + shift, name, color);
        }
    };
    static constexpr const char* kUpwards[] = {"     #     ", "    ###    ", "   #####   ", "  #######  ", " ######### ", "    ###    ", "    ###    ", "    ###    "};
    static constexpr const char* kEye[] = {"    #####    ", "  ##     ##  ", " #   ###   # ", "#    ###    #", " #   ###   # ", "  ##     ##  ", "    #####    "};
    button(TouchButton::Jump, touch_.offer().flying ? "UP" : "JUMP");
    button(TouchButton::Bash, "BASH");
    button(TouchButton::BashUp, "BASH", kUpwards);
    button(TouchButton::Look, "LOOK", kEye);
}

void Host::draw_menu_corner(UiCanvas& c, int scale) const {
    const TouchCircle& at = touch_.layout().menu;
    const double k = 1.0 / scale;
    const u32 line = argb(0xFFFFFF, 150), label = argb(0xFFFFFF, 220);
    c.disc(at.x * k, at.y * k, at.r * k, kButtonBody);
    c.ring(at.x * k, at.y * k, at.r * k, 2, line);
    const int x = static_cast<int>(at.x * k), y = static_cast<int>(at.y * k), half = static_cast<int>(at.r * k * 0.45);
    for (const int row : {-4, 0, 4}) {
        c.fill({x - half + 1, y + row, 2 * half, 2}, kButtonShadow);
        c.fill({x - half, y + row - 1, 2 * half, 2}, label);
    }
}

UiLayer Host::ui() {
    const bool menus = paused();
    if (!menus && !options_.touch) return {};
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
                                 menu_picture_, code_entry_, gameplay_, pulse_key_,
                                 touch_.offer(), buttons_held, touch_.stick_active(),
                                 touch_.base_x(), touch_.base_y(), touch_.knob_x(), touch_.knob_y()};
        if (shown_touch_ == touch) return {w, h, shown_ui_, ui_version_};
        shown_touch_ = touch;
    }
    if (canvas_.width() != w || canvas_.height() != h) canvas_.resize(w, h);
    else canvas_.clear();
    if (overlay_.is_open()) overlay_.draw(canvas_, store_.active(), overlay_context());
    else if (levels_.is_open()) levels_.draw(canvas_, options_.touch);
    else if (pause_.is_open()) {
        pause_.draw(canvas_, options_.touch);
        if (options_.touch) draw_menu_corner(canvas_, scale);
    } else draw_touch(canvas_, scale);
    if (canvas_.pixels() != shown_ui_) {
        shown_ui_ = canvas_.pixels();
        ++ui_version_;
    }
    return {w, h, shown_ui_, ui_version_};
}

}  // namespace pre2::app
