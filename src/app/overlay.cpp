#include "app/overlay.hpp"
#include <definitive/sound_settings.hpp>

#include <algorithm>
#include <array>

#include "app/display_layout.hpp"

namespace pre2::app {

namespace {

constexpr OverlayRow edit(SettingId id) { return {OverlayRow::Kind::Setting, id, "", Action::Count}; }
constexpr OverlayRow info(const char* text) { return {OverlayRow::Kind::Info, SettingId::Mode, text, Action::Count}; }
constexpr OverlayRow bind(Action a) { return {OverlayRow::Kind::Bind, SettingId::Mode, "", a}; }
constexpr OverlayRow reset(const char* text) { return {OverlayRow::Kind::Reset, SettingId::Mode, text, Action::Count}; }
// Display: what the picture shows and how it moves (presentation only; changes apply at once).
constexpr OverlayRow kDisplay[] = {
    edit(SettingId::Mode),       edit(SettingId::Aspect),            edit(SettingId::Interpolate), edit(SettingId::ModernCamera),
    edit(SettingId::SmoothTransitions), edit(SettingId::SmoothFades), edit(SettingId::RunAhead),
    edit(SettingId::Hud),        edit(SettingId::Backdrop),          edit(SettingId::PixelAspect),
};
// Window: how the picture reaches the screen.
constexpr OverlayRow kWindow[] = {
    edit(SettingId::Fullscreen), edit(SettingId::WindowScale), edit(SettingId::Vsync),
    edit(SettingId::FrameCap),   edit(SettingId::ScaleMode), edit(SettingId::Filter), edit(SettingId::HdTiles),
};
// The TRUE WIDESCREEN SIMULATION (docs/WIDESCREEN_SIMULATION.md): the one setting here that changes
// the game itself. The responsive controls change the inputs only, skip intro the start-up only.
constexpr OverlayRow kGameplay[] = {
    edit(SettingId::Simulation),
    info("Classic uses the original view."),
    info("Widescreen can wake enemies earlier."),
    edit(SettingId::ResponsiveControls),
    edit(SettingId::SkipIntro),
};
constexpr OverlayRow kAudio[] = {
    edit(SettingId::Volume),        edit(SettingId::Mute),           edit(SettingId::Audio),
    edit(SettingId::MusicVolume),   edit(SettingId::EffectsVolume),  edit(SettingId::SpatialEffects),
};
constexpr OverlayRow kKeys[] = {
    info("Action"),
    bind(Action::Left),
    bind(Action::Right),
    bind(Action::Down),
    bind(Action::Jump),
    bind(Action::Strike),
    bind(Action::StrikeUp),
    bind(Action::Look),
    bind(Action::Pause),
    reset("Reset key bindings"),
    info("F10 Settings    F1 Lose a life"),
    info("F2 End game    F3 Sound    Esc Quit"),
};
constexpr OverlayRow kGamepad[] = {
    info("Action"),
    bind(Action::Jump),
    bind(Action::Strike),
    bind(Action::StrikeUp),
    bind(Action::Look),
    bind(Action::Pause),
    bind(Action::Menu),
    edit(SettingId::StickJumps),
    reset("Reset gamepad bindings"),
    info("Move with the D-pad or left stick."),
};
constexpr OverlayRow kTouch[] = {
    {OverlayRow::Kind::EditTouch, SettingId::Mode, "Edit touch layout", Action::Count},
    edit(SettingId::TouchOpacity),
    edit(SettingId::TouchLeftHanded),
    edit(SettingId::TouchFixedStick),
    edit(SettingId::TouchLookAlways),
    reset("Reset touch controls"),
    info("After using a keyboard or gamepad,"),
    info("tap once to show the controls."),
};
// Columns of the action rows, in characters.
constexpr int kPrimaryColumn = 15, kSecondaryColumn = 29;

constexpr const char* kTabNames[kOverlayTabs] = {"Display", "Window", "Game", "Audio", "Keys", "Gamepad", "Touch"};

// Colours.
using namespace dialog_colour;
constexpr u32 kField = argb(0x465270);   // the frame of a key or button that can be chosen

// The Touch tab is the last one, and only there with touch controls.
int tab_count(const OverlayContext& ctx) { return ctx.touch ? kOverlayTabs : kOverlayTabs - 1; }

using def::fit_menu_text;

}  // namespace

std::span<const OverlayRow> overlay_rows(OverlayTab tab) {
    switch (tab) {
        case OverlayTab::Display: return kDisplay;
        case OverlayTab::Window: return kWindow;
        case OverlayTab::Gameplay: return kGameplay;
        case OverlayTab::Audio: return kAudio;
        case OverlayTab::Keys: return kKeys;
        case OverlayTab::Gamepad: return kGamepad;
        default: return kTouch;
    }
}

std::string row_unavailable(SettingId id, const Settings& s, const OverlayContext& ctx) {
    switch (id) {
        case SettingId::Aspect:
        case SettingId::Backdrop:
            return s.mode == Mode::Widescreen ? "" : "widescreen only";
        case SettingId::Interpolate:
        case SettingId::SmoothTransitions:
        case SettingId::SmoothFades:
        case SettingId::Hud:
            return s.mode == Mode::Faithful ? "enhanced or wide" : "";
        case SettingId::RunAhead: {
            const render::PresenterSettings p = presenter_settings(s, 0, 0);
            return p.interpolation || p.smooth_transitions || p.smooth_fades ? "" : "smoothing off";
        }
        case SettingId::Fullscreen:
            return ctx.windowed ? "" : "always on here";
        case SettingId::HdTiles:
            return ctx.hd_tiles ? "" : "no pack installed";
        case SettingId::WindowScale:
            if (!ctx.windowed) return "no window here";
            return s.fullscreen ? "windowed only" : "";
        case SettingId::Vsync:
            return ctx.vsync_supported ? "" : "unsupported";
        case SettingId::Volume:
        case SettingId::Mute:
            return ctx.audio_available ? "" : "no audio device";
        case SettingId::Audio:
            return ctx.audio_available ? "" : "no audio device";
        case SettingId::MusicVolume:
        case SettingId::EffectsVolume:
        case SettingId::SpatialEffects:
            if (!ctx.audio_available) return "no audio device";
            return s.audio == AudioMode::Enhanced ? "" : "enhanced only";
        default: break;
    }
    return "";
}

std::string row_value(SettingId id, const Settings& s) {
    const def::SoundSettings sound{
        {.music = static_cast<float>(s.music_volume) / 100.f,
         .effects = static_cast<float>(s.effects_volume) / 100.f, .mute = s.mute},
        s.spatial_effects};
    std::string v = setting_text(s, id);
    switch (id) {
        case SettingId::FrameCap: return s.frame_cap == 0 ? "off" : v + " fps";
        case SettingId::Filter: return std::string(def::scaler(s.filter).name);
        case SettingId::TouchOpacity: return v + "%";
        case SettingId::WindowScale: return v + "x";
        case SettingId::Volume: return v + "%";
        case SettingId::MusicVolume: return def::sound_setting_row(def::SoundSetting::music, sound).value;
        case SettingId::EffectsVolume: return def::sound_setting_row(def::SoundSetting::effects, sound).value;
        case SettingId::Mute:
            return def::sound_setting_row(def::SoundSetting::mute, sound).value == "On" ? "on" : "off";
        case SettingId::SpatialEffects:
            return def::sound_setting_row(def::SoundSetting::spatial, sound).value == "On" ? "on" : "off";
        default: break;
    }
    if (v == "true") return "on";
    if (v == "false") return "off";
    std::replace(v.begin(), v.end(), '_', ' ');
    return v;
}

// ---- the overlay --------------------------------------------------------------------------------

const OverlayRow* Overlay::current() const {
    const auto rows = overlay_rows(tab_);
    return cursor_.row >= 0 && cursor_.row < static_cast<int>(rows.size()) ? &rows[static_cast<std::size_t>(cursor_.row)] : nullptr;
}

void Overlay::open() {
    open_ = true;
    cancel_capture();
    note_.clear();
    if (const OverlayRow* r = current(); r == nullptr || !r->editable()) select_first();
}

SettingId Overlay::selected() const {
    const OverlayRow* r = current();
    return r != nullptr && r->kind == OverlayRow::Kind::Setting ? r->id : SettingId::Mode;
}

Action Overlay::selected_action() const {
    const OverlayRow* r = current();
    return r != nullptr ? r->action : Action::Count;
}

void Overlay::select_first() {
    const auto rows = overlay_rows(tab_);
    cursor_.home(static_cast<int>(rows.size()), [&](int i) { return rows[i].editable(); });
}

void Overlay::step_row(int d) {
    const auto rows = overlay_rows(tab_);
    cursor_.step(static_cast<int>(rows.size()), d, [&](int i) { return rows[static_cast<std::size_t>(i)].editable(); });
}

void Overlay::scroll(int by) {
    const auto rows = overlay_rows(tab_);
    cursor_.scroll(static_cast<int>(rows.size()), by, [&](int i) { return rows[static_cast<std::size_t>(i)].editable(); });
}

UiAction Overlay::change(Settings& s, const OverlayContext& ctx, int direction) {
    note_.clear();
    const OverlayRow* r = current();
    if (r == nullptr) return {};
    switch (r->kind) {
        case OverlayRow::Kind::Setting:
            if (!row_unavailable(r->id, s, ctx).empty()) return {};
            adjust_setting(s, r->id, direction);
            // A step may not take the menu's last button away; that row says so.
            return {UiAction::Kind::Changed, r->id};
        case OverlayRow::Kind::Bind:
            capture_ = r->action;
            capture_left_ = kCaptureTime;
            return {};
        case OverlayRow::Kind::Reset:
            if (tab_ == OverlayTab::Keys) s.keys = Settings{}.keys;
            else if (tab_ == OverlayTab::Gamepad) s.buttons = Settings{}.buttons;
            else {
                s.touch = {};
                s.touch_opacity = Settings{}.touch_opacity;
                note_ = "Defaults restored";
                return {UiAction::Kind::ControlsChanged};
            }
            note_ = "Defaults restored";
            return {UiAction::Kind::ControlsChanged};
        case OverlayRow::Kind::EditTouch: return {UiAction::Kind::EditTouch};
        case OverlayRow::Kind::Info: break;
    }
    return {};
}

UiAction Overlay::capture_key(Key k, Settings& s) {
    const Action a = capture_;
    cancel_capture();
    note_.clear();
    if (a == Action::Count || k == Key::Esc) return {};
    if (tab_ != OverlayTab::Keys) note_ = "This page is for the gamepad's buttons";
    else if (!bind_key(s, a, which_, k)) note_ = "This key always opens the settings";
    return {note_.empty() ? UiAction::Kind::ControlsChanged : UiAction::Kind::None};
}

UiAction Overlay::capture_button(PadSlot b, Settings& s) {
    const Action a = capture_;
    cancel_capture();
    note_.clear();
    if (a == Action::Count) return {};
    if (tab_ != OverlayTab::Gamepad) note_ = "This page is for the keyboard";
    else if (!bind_button(s, a, which_, b)) note_ = "Bind another menu button first.";
    return {note_.empty() ? UiAction::Kind::ControlsChanged : UiAction::Kind::None};
}

UiAction Overlay::clear_binding(Settings& s) {
    const Action a = selected_action();
    cancel_capture();
    note_.clear();
    if (a == Action::Count) return {};
    if (tab_ == OverlayTab::Keys) bind_key(s, a, which_, Key::None);
    else if (!bind_button(s, a, which_, PadSlot::Count)) note_ = "Keep one button bound to Menu.";
    return {note_.empty() ? UiAction::Kind::ControlsChanged : UiAction::Kind::None};
}

void Overlay::tick(LogicalDuration wall) {
    if (!capturing()) return;
    if (capture_left_ > wall) capture_left_ = capture_left_ - wall;
    else cancel_capture();
}

UiAction Overlay::command(UiCommand c, Settings& s, const OverlayContext& ctx) {
    if (!open_) return {};
    const auto is_value = [&] { return current() != nullptr && current()->kind == OverlayRow::Kind::Setting; };
    switch (c) {
        case UiCommand::Up: note_.clear(); step_row(-1); return {};
        case UiCommand::Down: note_.clear(); step_row(1); return {};
        case UiCommand::Left:
        case UiCommand::Right:
            if (is_value()) return change(s, ctx, c == UiCommand::Left ? -1 : 1);
            which_ = c == UiCommand::Left ? 0 : 1;
            return {};
        case UiCommand::Activate: return change(s, ctx, 1);
        case UiCommand::Clear: return clear_binding(s);
        case UiCommand::NextTab:
        case UiCommand::PrevTab: {
            const int d = c == UiCommand::NextTab ? 1 : -1;
            note_.clear();
            const int n = tab_count(ctx);
            tab_ = static_cast<OverlayTab>(def::step_tab(static_cast<int>(tab_), n, d));
            select_first();
            return {};
        }
        case UiCommand::Close: return {UiAction::Kind::Close};
    }
    return {};
}

UiAction Overlay::tap(int x, int y, Settings& s, const OverlayContext& ctx) {
    if (!open_) return {};
    if (capturing()) {
        if (clear_.contains(x, y)) return clear_binding(s);
        cancel_capture();
        return {};
    }
    if (!panel_.bounds.contains(x, y) || panel_.close.contains(x, y)) return {UiAction::Kind::Close};
    if (const auto tab = panel_.tab_at(x, y, tab_count(ctx))) {
        note_.clear();
        if (static_cast<int>(tab_) != *tab) {
            tab_ = static_cast<OverlayTab>(*tab);
            select_first();
        }
        return {};
    }
    if (auto hit = def::first_hit(rows_.size(), x, y, [&](auto i) { return rows_[i].r; })) {
        const auto& r = rows_[*hit];
        const auto rows = overlay_rows(tab_);
        if (!cursor_.select(r.row, static_cast<int>(rows.size()), [&](int i) { return rows[i].editable(); })) return {};
        if (current()->kind == OverlayRow::Kind::Bind) which_ = x < r.value_x ? 0 : 1;
        return change(s, ctx, x < r.value_x ? -1 : 1);
    }
    return {};
}

// One line about the selected row.
std::string Overlay::help(const OverlayContext& ctx, const Settings& settings) const {
    if (!note_.empty()) return note_;
    const OverlayRow* r = current();
    if (r == nullptr) return {};
    if (r->kind == OverlayRow::Kind::EditTouch) return "Move, resize or hide controls.";
    if (r->kind == OverlayRow::Kind::Reset) return tab_ == OverlayTab::Touch ? "Resets layout and opacity." : "Restores the default bindings.";
    if (r->kind == OverlayRow::Kind::Bind) {
        const auto name = [&](PadSlot b) { return std::string(button_name(b, ctx.pad_style)); };
        if (ctx.pad) return name(ctx.pad_style == PadStyle::Nintendo ? PadSlot::East : PadSlot::South) + ": change, " + name(PadSlot::West) + ": clear";
        return ctx.touch ? "Tap a field to change it" : "Enter: change, Del: clear";
    }
    if (r->id == SettingId::HdTiles && !ctx.hd_tiles) return "Level 0 needs gamedata/tiles-00.bmp.";
    if (r->id == SettingId::Filter) {
        if (settings.hd_tiles && ctx.hd_tiles) return "HD tiles skip pixel enlargement.";
        return std::string(def::scaler(settings.filter).description);
    }
    if (r->id == SettingId::Simulation && settings.mode != Mode::Widescreen)
        return "Select Widescreen in Display first.";
    return setting_help(r->id);
}

void Overlay::draw_capture(UiCanvas& c) {
    const std::string left = std::to_string((capture_left_.to_ns() + 999'999'999) / 1'000'000'000);
    const std::string title = std::string(action_label(capture_)) + (which_ == 0 ? ", primary" : ", secondary");
    const std::string lines[] = {title, tab_ == OverlayTab::Keys ? "Press the new key" : "Press the new gamepad button",
                                 (tab_ == OverlayTab::Keys ? "Esc or " : "Wait ") + left + " s: leave it as it is"};
    const int w = std::min(c.width() - 4, 8 * 34), h = 86;
    const Rect box{(c.width() - w) / 2, (c.height() - h) / 2, w, h};
    c.fill(box, kPanel | 0xFF000000u);
    c.frame(box, kTitle);
    const u32 colours[] = {kTitle, kText, kMuted};
    for (int i = 0; i < 3; ++i) c.text(box.x + (w - UiCanvas::text_width(lines[i])) / 2, box.y + 10 + 16 * i, lines[i], colours[i]);
    clear_ = {box.x + w / 2 - 36, box.y + h - 26, 72, 20};
    c.frame(clear_, kBorder);
    c.text(clear_.x + (clear_.w - UiCanvas::text_width("Clear")) / 2, clear_.y + 6, "Clear", kText);
}

void Overlay::draw(UiCanvas& c, const Settings& s, const OverlayContext& ctx) {
    rows_.clear();
    c.fill({0, 0, c.width(), c.height()}, kDim);
    if (!open_) return;
    const auto rows = overlay_rows(tab_);
    const int rh = ctx.touch ? 18 : 12;   // row height
    row_height_ = rh;
    const int ty = (rh - 8) / 2;          // text offset in a row
    std::size_t most = 0;
    for (int t = 0; t < kOverlayTabs; ++t) most = std::max(most, overlay_rows(static_cast<OverlayTab>(t)).size());
    panel_.draw(c, std::span(kTabNames, tab_count(ctx)), static_cast<int>(tab_), int(most),
                rh, ctx.touch ? 464 : 400, ctx.touch ? 2 : 3, def::UiDraw::Align::left);
    const int px = panel_.bounds.x;
    const int visible = panel_.visible, chars = panel_.chars;
    cursor_.reveal(static_cast<int>(rows.size()), visible);
    for (int i = cursor_.first; i < static_cast<int>(rows.size()) && i < cursor_.first + visible; ++i) {
        const OverlayRow& row = rows[static_cast<std::size_t>(i)];
        const Rect r = panel_.row(i - cursor_.first);
        if (i == 0 && (tab_ == OverlayTab::Keys || tab_ == OverlayTab::Gamepad)) {
            c.text(r.x + 4 + 8 * kPrimaryColumn, r.y + ty, "Primary", kMuted, 1, def::UiDraw::Align::left);
            c.text(r.x + 4 + 8 * kSecondaryColumn, r.y + ty, "Secondary", kMuted, 1, def::UiDraw::Align::left);
        }
        if (!row.editable()) {
            c.text(r.x + 4, r.y + ty, fit_menu_text(row.text, chars), kMuted, 1, def::UiDraw::Align::left);
            rows_.push_back({i, r, r.x + r.w});
            continue;
        }
        if (i == cursor_.row) c.fill(r, kSelected);
        if (row.kind == OverlayRow::Kind::Reset || row.kind == OverlayRow::Kind::EditTouch) {
            c.text(r.x + 4, r.y + ty, fit_menu_text(row.text, chars), kValue, 1, def::UiDraw::Align::left);
            rows_.push_back({i, r, r.x});
            continue;
        }
        if (row.kind == OverlayRow::Kind::Bind) {
            c.text(r.x + 4, r.y + ty, action_label(row.action), kText, 1, def::UiDraw::Align::left);
            const int second = r.x + 4 + 8 * kSecondaryColumn - 4;
            for (std::size_t which = 0; which < kBindings; ++which) {
                const std::string name = tab_ == OverlayTab::Keys ? key_label(bound_key(s, row.action, which), ctx.key_chars)
                                                                  : button_name(bound_button(s, row.action, which), ctx.pad_style);
                const int at = r.x + 4 + 8 * (which == 0 ? kPrimaryColumn : kSecondaryColumn), w = 8 * (kSecondaryColumn - kPrimaryColumn) - 6;
                const Rect cell{at - 4, r.y + 1, std::min(w, r.x + r.w - at), rh - 2};
                if (i == cursor_.row && which == which_) c.fill(cell, kTabOn);
                c.frame(cell, i == cursor_.row && which == which_ ? kTitle : kField);
                c.text(at, r.y + ty, fit_menu_text(name, (cell.w - 6) / 8), name == "-" ? kMuted : kValue);
            }
            rows_.push_back({i, r, second});
            continue;
        }
        const std::string why = row_unavailable(row.id, s, ctx);
        const def::SettingRow item{setting_label(row.id),
            why.empty() ? std::string("\x11 ") + row_value(row.id, s) + " \x10" : why, why.empty()};
        const int value_x = c.setting_row(r, item, item.enabled ? kText : kMuted, item.enabled ? kValue : kMuted);
        rows_.push_back({i, r, value_x});
    }
    panel_.scroll_indicators(c, cursor_.first, int(rows.size()));

    // Footer: about the selected row, how to go on, and why edits are not saved.
    const int fy = panel_.footer;
    const std::string about = help(ctx, s);
    c.text(px + 8, fy + ty, fit_menu_text(about, chars), note_.empty() ? kText : kTitle, 1, def::UiDraw::Align::left);
    std::string keys = "Arrows: choose and change", more = "Tab: next page, Esc: close";
    if (ctx.pad) {
        const bool swapped = ctx.pad_style == PadStyle::Nintendo;
        const auto name = [&](PadSlot b) { return std::string(button_name(b, ctx.pad_style)); };
        keys = "D-pad or stick: choose and change";
        more = name(PadSlot::LeftShoulder) + "/" + name(PadSlot::RightShoulder) + ": page, " + name(swapped ? PadSlot::South : PadSlot::East) + ": close";
    } else if (ctx.touch) {
        keys = more = "Tap to change. Drag to scroll.";
    }
    if (!ctx.touch) c.text(px + 8, fy + rh + ty, fit_menu_text(keys, chars), kMuted, 1, def::UiDraw::Align::left);
    const int last = fy + (ctx.touch ? 1 : 2) * rh + ty;
    if (!ctx.save_problem.empty()) c.text(px + 8, last, fit_menu_text(ctx.save_problem, chars), kWarn);
    else c.text(px + 8, last, fit_menu_text(more, chars), kMuted, 1, def::UiDraw::Align::left);
    if (capturing()) draw_capture(c);
}

// ---- the pause dialog ---------------------------------------------------------------------------

void PauseMenu::open(bool offer_levels, bool in_game, bool touch) {
    menu_.open();
    count_ = 0;
    for (int i = 0; i < kMaxItems; ++i) {
        const auto it = static_cast<Item>(i);
        const bool offered = it == Item::Levels ? offer_levels : it == Item::TouchButtons ? touch : it == Item::LoseLife || it == Item::EndGame ? in_game : true;
        if (offered) shown_[count_++] = it;
    }
}

UiAction PauseMenu::activate(int item) {
    if (item < 0 || item >= count_) return {};
    switch (shown_[item]) {
        case Item::Resume: return {UiAction::Kind::Resume};
        case Item::Levels: return {UiAction::Kind::OpenLevelSelect};
        case Item::Settings: return {UiAction::Kind::OpenSettings};
        case Item::TouchButtons: return {UiAction::Kind::EditTouch};
        case Item::LoseLife: return {UiAction::Kind::LoseLife};
        case Item::EndGame: return {UiAction::Kind::EndGame};
        case Item::Quit: return {UiAction::Kind::Quit};
        default: return {};
    }
}

UiAction PauseMenu::command(UiCommand c) {
    if (!is_open()) return {};
    const int n = count_;
    switch (c) {
        case UiCommand::Up: menu_.step(n, -1); return {};
        case UiCommand::Down: menu_.step(n, 1); return {};
        case UiCommand::Activate: return activate(menu_.item());
        case UiCommand::Close: return {UiAction::Kind::Resume};
        default: return {};
    }
}

UiAction PauseMenu::tap(int x, int y) {
    if (const auto hit = menu_.tap(x, y)) return activate(*hit);
    return {};
}

void PauseMenu::draw(UiCanvas& c, bool touch) {
    constexpr std::string_view names[]{"Resume", "Select level", "Settings", "Edit touch layout",
                                       "Lose a life", "End game", "Quit"};
    std::array<std::string_view, kMaxItems> shown;
    for (int i = 0; i < count_; ++i) shown[i] = names[static_cast<int>(shown_[i])];
    menu_.draw(c, std::span(shown.data(), count_), touch);
}

}  // namespace pre2::app
