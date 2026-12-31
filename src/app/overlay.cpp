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
constexpr const char* kTabNames[kOverlayTabs] = {"Display", "Window", "Game", "Audio", "Keys", "Gamepad", "Touch"};
constexpr const char* kShortTabs[kOverlayTabs] = {"View", "Win", "Game", "Audio", "Keys", "Pad", "Touch"};

using def::BindingDevice;

// The Touch tab is the last one, and only there with touch controls.
int tab_count(const OverlayContext& ctx) { return ctx.touch ? kOverlayTabs : kOverlayTabs - 1; }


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

const OverlayRow* Overlay::current() const {
    const auto rows = overlay_rows(tab());
    return menu_.row() < int(rows.size()) ? &rows[menu_.row()] : nullptr;
}

void Overlay::open() {
    menu_.open();
    note_.clear();
}

SettingId Overlay::selected() const {
    const auto* r = current();
    return r && r->kind == OverlayRow::Kind::Setting ? r->id : SettingId::Mode;
}

Action Overlay::selected_action() const {
    const auto* r = current();
    return r ? r->action : Action::Count;
}

void Overlay::pages(const Settings& s, const OverlayContext& ctx) {
    using enum def::MenuRowKind;
    std::vector<def::MenuPage> pages;
    for (int i = 0; i < tab_count(ctx); ++i) {
        const auto tab = static_cast<OverlayTab>(i);
        def::MenuPage page{kTabNames[i], {}, kShortTabs[i]};
        for (const auto& r : overlay_rows(tab)) {
            if (r.kind == OverlayRow::Kind::Bind) {
                const bool keys = tab == OverlayTab::Keys;
                const auto name = [&](int slot) -> std::string {
                    if (keys) return key_label(bound_key(s, r.action, slot), ctx.key_chars);
                    return std::string(button_name(bound_button(s, r.action, slot), ctx.pad_style));
                };
                page.rows.push_back({binding, action_label(r.action), name(0), {}, name(1), 2,
                                     keys ? BindingDevice::keyboard : BindingDevice::gamepad, kCaptureTime.to_ns()});
            } else if (r.kind == OverlayRow::Kind::Setting) {
                page.rows.push_back({value, setting_label(r.id), row_value(r.id, s), row_unavailable(r.id, s, ctx)});
            } else if (r.kind == OverlayRow::Kind::Info && page.rows.empty() &&
                       (tab == OverlayTab::Keys || tab == OverlayTab::Gamepad)) {
                page.rows.push_back({binding_header, r.text, "Primary", {}, "Secondary"});
            } else {
                page.rows.push_back({r.editable() ? action : text, r.text});
            }
        }
        pages.push_back(std::move(page));
    }
    menu_.pages(std::move(pages));
}

UiAction Overlay::change(Settings& s, def::Menu::Result result) {
    using enum def::Menu::Kind;
    if (result.kind == close) return {UiAction::Kind::Close};
    if (result.kind == clear) return clear_binding(s);
    const auto* r = current();
    if (!r) return {};
    if (result.kind == adjust) {
        adjust_setting(s, r->id, result.direction);
        return {UiAction::Kind::Changed, r->id};
    }
    if (result.kind != activate) return {};
    if (r->kind == OverlayRow::Kind::EditTouch) return {UiAction::Kind::EditTouch};
    if (tab() == OverlayTab::Keys) s.keys = Settings{}.keys;
    else if (tab() == OverlayTab::Gamepad) s.buttons = Settings{}.buttons;
    else {
        s.touch = {};
        s.touch_opacity = Settings{}.touch_opacity;
    }
    note_ = "Defaults restored";
    return {UiAction::Kind::ControlsChanged};
}

UiAction Overlay::capture_key(Key k, Settings& s) {
    if (k == Key::Esc) {
        cancel_capture();
        return {};
    }
    const auto changed = menu_.capture.input(BindingDevice::keyboard, [&](int row, std::size_t slot) {
        return bind_key(s, overlay_rows(tab())[row].action, slot, k) ? "" : "This key always opens the settings";
    });
    return {changed ? UiAction::Kind::ControlsChanged : UiAction::Kind::None};
}

UiAction Overlay::capture_button(PadSlot b, Settings& s) {
    const auto changed = menu_.capture.input(BindingDevice::gamepad, [&](int row, std::size_t slot) {
        return bind_button(s, overlay_rows(tab())[row].action, slot, b) ? "" : "Bind another menu button first.";
    });
    return {changed ? UiAction::Kind::ControlsChanged : UiAction::Kind::None};
}

UiAction Overlay::clear_binding(Settings& s) {
    const Action a = selected_action();
    cancel_capture();
    note_.clear();
    if (a == Action::Count) return {};
    if (tab() == OverlayTab::Keys) bind_key(s, a, menu_.capture.slot, Key::None);
    else if (!bind_button(s, a, menu_.capture.slot, PadSlot::Count)) note_ = "Keep one button bound to Menu.";
    return {note_.empty() ? UiAction::Kind::ControlsChanged : UiAction::Kind::None};
}

void Overlay::tick(LogicalDuration wall) { menu_.capture.tick(wall.to_ns()); }
void Overlay::scroll(int by) { menu_.scroll(by); }

UiAction Overlay::command(UiCommand c, Settings& s, const OverlayContext& ctx) {
    pages(s, ctx);
    note_.clear();
    return change(s, menu_.command(c));
}

UiAction Overlay::tap(int x, int y, Settings& s, const OverlayContext& ctx) {
    pages(s, ctx);
    note_.clear();
    return change(s, menu_.tap(x, y));
}
std::string Overlay::help(const OverlayContext& ctx, const Settings& settings) const {
    if (!note_.empty()) return note_;
    const OverlayRow* r = current();
    if (r == nullptr) return {};
    if (r->kind == OverlayRow::Kind::EditTouch) return "Move, resize or hide controls.";
    if (r->kind == OverlayRow::Kind::Reset) return tab() == OverlayTab::Touch ? "Resets layout and opacity." : "Restores the default bindings.";
    if (r->kind == OverlayRow::Kind::Bind) {
        const auto name = [&](PadSlot b) { return std::string(button_name(b, ctx.pad_style)); };
        if (ctx.pad) return name(ctx.pad_style == PadStyle::Nintendo ? PadSlot::East : PadSlot::South) + ": change, " + name(PadSlot::West) + ": clear";
        return ctx.touch ? "Tap a field to change it" : "Enter: change, Del: clear";
    }
    if (r->id == SettingId::HdTiles && !ctx.hd_tiles) return "Load a named level art pack with --pack.";
    if (r->id == SettingId::Filter) {
        if (settings.hd_tiles && ctx.hd_tiles) return "HD tiles skip pixel enlargement.";
        return std::string(def::scaler(settings.filter).description);
    }
    if (r->id == SettingId::Simulation && settings.mode != Mode::Widescreen)
        return "Select Widescreen in Display first.";
    return setting_help(r->id);
}

void Overlay::draw(UiCanvas& c, const Settings& s, const OverlayContext& ctx) {
    pages(s, ctx);
    const Rect output{0, 0, c.width(), c.height()};
    menu_.layout(output, {ctx.touch ? 18 : 12, ctx.touch ? 464 : 400, ctx.touch ? 2 : 3});
    def::MenuHints hints{help(ctx, s), "Arrows: choose and change", "Tab: next page, Esc: close", ctx.save_problem};
    if (ctx.pad) {
        const auto name = [&](PadSlot b) { return std::string(button_name(b, ctx.pad_style)); };
        hints.navigation = "D-pad or stick: choose and change";
        hints.pages = name(PadSlot::LeftShoulder) + "/" + name(PadSlot::RightShoulder) + ": page, "
            + name(ctx.pad_style == PadStyle::Nintendo ? PadSlot::South : PadSlot::East) + ": close";
    } else if (ctx.touch) {
        hints.pages = "Tap to change. Drag to scroll.";
    }
    c.paint(menu_.draw(output, "SETTINGS", hints));
}
void PauseMenu::open(bool offer_levels, bool in_game, bool touch) {
    count_ = 0;
    for (int i = 0; i < kMaxItems; ++i) {
        const auto it = static_cast<Item>(i);
        const bool offered = it == Item::Levels ? offer_levels : it == Item::TouchButtons ? touch : it == Item::LoseLife || it == Item::EndGame ? in_game : true;
        if (offered) shown_[count_++] = it;
    }
    constexpr std::string_view names[]{"Resume", "Select level", "Settings", "Edit touch layout",
                                       "Lose a life", "End game", "Quit"};
    def::MenuPage page{"", {}};
    for (int i = 0; i < count_; ++i)
        page.rows.push_back({def::MenuRowKind::action, std::string(names[static_cast<int>(shown_[i])])});
    menu_.pages({std::move(page)});
    menu_.open(0);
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
    const auto result = menu_.command(c);
    if (result.kind == def::Menu::Kind::close) return {UiAction::Kind::Resume};
    return result.kind == def::Menu::Kind::activate ? activate(menu_.row()) : UiAction{};
}

UiAction PauseMenu::tap(int x, int y) {
    return menu_.tap(x, y).kind == def::Menu::Kind::activate ? activate(menu_.row()) : UiAction{};
}

void PauseMenu::draw(UiCanvas& c, bool touch, double pixels_per_mm) {
    const Rect output{0, 0, c.width(), c.height()};
    menu_.layout(output, {.row_height = touch ? 26 : 16, .max_width = 184, .footer_rows = 0,
                          .list = true, .outside_closes = false, .row_gap = touch ? 8 : 4,
                          .list_margin = 16, .pixels_per_mm = pixels_per_mm, .touch = touch});
    c.paint(menu_.draw(output, "PAUSED"));
}

} // namespace pre2::app
