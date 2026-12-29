#include "app/overlay.hpp"

#include <algorithm>
#include <array>

#include "app/display_layout.hpp"

namespace pre2::app {

namespace {

constexpr OverlayRow edit(SettingId id) { return {true, id, ""}; }
constexpr OverlayRow info(const char* text) { return {false, SettingId::Mode, text}; }
constexpr OverlayRow pad(PadSlot s) {
    return {true, static_cast<SettingId>(static_cast<unsigned>(SettingId::PadFirst) + static_cast<unsigned>(s)), ""};
}

// Display: what the picture shows and how it moves (presentation only; changes apply at once).
constexpr OverlayRow kDisplay[] = {
    edit(SettingId::Mode),       edit(SettingId::Aspect),            edit(SettingId::Interpolate), edit(SettingId::ModernCamera),
    edit(SettingId::SmoothTransitions), edit(SettingId::SmoothFades), edit(SettingId::RunAhead),
    edit(SettingId::Hud),        edit(SettingId::Backdrop),          edit(SettingId::PixelAspect),
};
// Window: how the picture reaches the screen.
constexpr OverlayRow kWindow[] = {
    edit(SettingId::Fullscreen), edit(SettingId::WindowScale), edit(SettingId::Vsync),
    edit(SettingId::FrameCap),   edit(SettingId::IntegerScaling), edit(SettingId::Filter),
};
// The TRUE WIDESCREEN SIMULATION (docs/WIDESCREEN_SIMULATION.md): the one setting here that changes
// the game itself. The responsive controls change the inputs only, skip intro the start-up only.
constexpr OverlayRow kGameplay[] = {
    edit(SettingId::Simulation),
    info("CHANGES THE GAMEPLAY: widescreen lets"),
    info("the game itself see, wake and fight"),
    info("across the wide picture (mode must be"),
    info("widescreen; width from the aspect)."),
    info("Takes effect at the next level start"),
    info("or new game; demos stay classic."),
    edit(SettingId::ResponsiveControls),
    info("Quick taps count, a jump or a blow"),
    info("asked for too early still happens."),
    edit(SettingId::SkipIntro),
    info("Fire ends the two title screens."),
    info("Read when the program starts."),
};
constexpr OverlayRow kAudio[] = {
    edit(SettingId::Volume),        edit(SettingId::Mute),           edit(SettingId::Audio),
    edit(SettingId::MusicVolume),   edit(SettingId::EffectsVolume),  edit(SettingId::SpatialEffects),
};
constexpr OverlayRow kControls[] = {
    info("Keys: arrows move, Up jumps"),
    info("Space/Enter fire, keypad 5 looks"),
    info("P pause, F1 restart, Esc leaves"),
    info("F10 settings, Alt+Enter fullscreen"),
    info("Gamepad: d-pad and stick move,"),
    info("Guide opens the pause menu"),
    pad(PadSlot::South),
    pad(PadSlot::East),
    pad(PadSlot::West),
    pad(PadSlot::North),
    pad(PadSlot::LeftShoulder),
    pad(PadSlot::RightShoulder),
    pad(PadSlot::LeftTrigger),
    pad(PadSlot::RightTrigger),
    pad(PadSlot::Start),
    pad(PadSlot::Back),
    pad(PadSlot::LeftStick),
    pad(PadSlot::RightStick),
    info("Touch: stick on the left half,"),
    info("JUMP and BASH on the right"),
};

constexpr const char* kTabNames[kOverlayTabs] = {"Display", "Window", "Gameplay", "Audio", "Controls"};

// Colours.
using namespace dialog_colour;
constexpr u32 kTabOn = argb(0x4A5A88);
constexpr u32 kWarn = argb(0xFF9070);

// `s` cut to `max_chars` characters.
std::string fit(const std::string& s, int max_chars) {
    if (max_chars <= 0) return {};
    return static_cast<int>(s.size()) <= max_chars ? s : s.substr(0, static_cast<std::size_t>(max_chars));
}

}  // namespace

std::span<const OverlayRow> overlay_rows(OverlayTab tab) {
    switch (tab) {
        case OverlayTab::Display: return kDisplay;
        case OverlayTab::Window: return kWindow;
        case OverlayTab::Gameplay: return kGameplay;
        case OverlayTab::Audio: return kAudio;
        default: return kControls;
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
            return s.mode == Mode::Faithful ? "off in faithful" : "";
        case SettingId::RunAhead: {
            const render::PresenterSettings p = presenter_settings(s, 0, 0);
            return p.interpolation || p.smooth_transitions || p.smooth_fades ? "" : "nothing smooth on";
        }
        case SettingId::Fullscreen:
            return ctx.windowed ? "" : "always on here";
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
        default:
            return "";
    }
}

std::string row_value(SettingId id, const Settings& s) {
    std::string v = setting_text(s, id);
    switch (id) {
        case SettingId::FrameCap: return s.frame_cap == 0 ? "off" : v + "/s";
        case SettingId::WindowScale: return v + "x";
        case SettingId::Volume:
        case SettingId::MusicVolume:
        case SettingId::EffectsVolume: return v + "%";
        default: break;
    }
    if (v == "true") return "on";
    if (v == "false") return "off";
    std::replace(v.begin(), v.end(), '_', ' ');
    return v;
}

// ---- the overlay --------------------------------------------------------------------------------

void Overlay::open() {
    open_ = true;
    if (row_ >= static_cast<int>(overlay_rows(tab_).size()) || !overlay_rows(tab_)[static_cast<std::size_t>(row_)].editable)
        select_first();
}

SettingId Overlay::selected() const {
    const auto rows = overlay_rows(tab_);
    return row_ < static_cast<int>(rows.size()) ? rows[static_cast<std::size_t>(row_)].id : SettingId::Mode;
}

void Overlay::select_first() {
    const auto rows = overlay_rows(tab_);
    row_ = 0;
    first_ = 0;
    while (row_ < static_cast<int>(rows.size()) && !rows[static_cast<std::size_t>(row_)].editable) ++row_;
}

void Overlay::step_row(int d) {
    const auto rows = overlay_rows(tab_);
    const int n = static_cast<int>(rows.size());
    for (int k = 0, r = row_; k < n; ++k) {
        r = (r + d + n) % n;
        if (rows[static_cast<std::size_t>(r)].editable) {
            row_ = r;
            return;
        }
    }
}

UiAction Overlay::change(Settings& s, const OverlayContext& ctx, int direction) {
    const auto rows = overlay_rows(tab_);
    if (row_ >= static_cast<int>(rows.size()) || !rows[static_cast<std::size_t>(row_)].editable) return {};
    const SettingId id = rows[static_cast<std::size_t>(row_)].id;
    if (!row_unavailable(id, s, ctx).empty()) return {};
    adjust_setting(s, id, direction);
    return {UiAction::Kind::Changed, id};
}

UiAction Overlay::command(UiCommand c, Settings& s, const OverlayContext& ctx) {
    if (!open_) return {};
    switch (c) {
        case UiCommand::Up: step_row(-1); return {};
        case UiCommand::Down: step_row(1); return {};
        case UiCommand::Left: return change(s, ctx, -1);
        case UiCommand::Right:
        case UiCommand::Activate: return change(s, ctx, 1);
        case UiCommand::NextTab:
        case UiCommand::PrevTab: {
            const int d = c == UiCommand::NextTab ? 1 : -1;
            tab_ = static_cast<OverlayTab>((static_cast<int>(tab_) + d + kOverlayTabs) % kOverlayTabs);
            select_first();
            return {};
        }
        case UiCommand::Close: return {UiAction::Kind::Close};
    }
    return {};
}

UiAction Overlay::tap(int x, int y, Settings& s, const OverlayContext& ctx) {
    if (!open_) return {};
    if (!panel_.contains(x, y) || close_.contains(x, y)) return {UiAction::Kind::Close};
    for (int t = 0; t < kOverlayTabs; ++t) {
        if (tabs_[t].contains(x, y)) {
            if (static_cast<int>(tab_) != t) {
                tab_ = static_cast<OverlayTab>(t);
                select_first();
            }
            return {};
        }
    }
    for (const RowRect& r : rows_) {
        if (!r.r.contains(x, y)) continue;
        if (!overlay_rows(tab_)[static_cast<std::size_t>(r.row)].editable) return {};
        row_ = r.row;
        return change(s, ctx, x < r.value_x ? -1 : 1);
    }
    return {};
}

void Overlay::draw(UiCanvas& c, const Settings& s, const OverlayContext& ctx) {
    rows_.clear();
    c.fill({0, 0, c.width(), c.height()}, kDim);
    if (!open_) return;
    const auto rows = overlay_rows(tab_);
    const int rh = ctx.touch ? 18 : 12;   // row height
    const int ty = (rh - 8) / 2;          // text offset in a row
    std::size_t most = 0;
    for (int t = 0; t < kOverlayTabs; ++t) most = std::max(most, overlay_rows(static_cast<OverlayTab>(t)).size());
    const int header = 2 * rh + 6, footer = 2 * rh + 4;
    const int pw = std::min(c.width() - 4, 360);
    const int ph = std::min(c.height() - 4, header + static_cast<int>(most) * rh + footer);
    panel_ = {(c.width() - pw) / 2, (c.height() - ph) / 2, pw, ph};
    const int px = panel_.x, py = panel_.y;
    c.fill(panel_, kPanel);
    c.frame(panel_, kBorder);

    // Title and the close button.
    c.text(px + 8, py + ty + 2, "SETTINGS", kTitle);
    close_ = {px + pw - 8 * 7 - 6, py + 2, 8 * 7, rh};
    c.frame(close_, kBorder);
    c.text(close_.x + 4, close_.y + ty, "Close", kText);
    // Tabs.
    const int tw = (pw - 8) / kOverlayTabs;
    for (int t = 0; t < kOverlayTabs; ++t) {
        tabs_[t] = {px + 4 + t * tw, py + rh + 4, tw - 2, rh};
        const bool on = t == static_cast<int>(tab_);
        if (on) c.fill(tabs_[t], kTabOn);
        c.frame(tabs_[t], kBorder);
        const std::string name = fit(kTabNames[t], (tw - 4) / 8);
        c.text(tabs_[t].x + (tabs_[t].w - UiCanvas::text_width(name)) / 2, tabs_[t].y + ty, name, on ? kTitle : kText);
    }

    // Rows, scrolled so the selection is visible.
    const int top = py + header, visible = std::max(1, (ph - header - footer) / rh);
    if (row_ < first_) first_ = row_;
    if (row_ >= first_ + visible) first_ = row_ - visible + 1;
    first_ = std::clamp(first_, 0, std::max(0, static_cast<int>(rows.size()) - visible));
    const int chars = (pw - 16) / 8;
    for (int i = first_; i < static_cast<int>(rows.size()) && i < first_ + visible; ++i) {
        const OverlayRow& row = rows[static_cast<std::size_t>(i)];
        const Rect r{px + 4, top + (i - first_) * rh, pw - 8, rh};
        if (!row.editable) {
            c.text(r.x + 4, r.y + ty, fit(row.text, chars), kMuted);
            rows_.push_back({i, r, r.x + r.w});
            continue;
        }
        if (i == row_) c.fill(r, kSelected);
        const std::string why = row_unavailable(row.id, s, ctx);
        const std::string value = why.empty() ? std::string("\x11 ") + row_value(row.id, s) + " \x10" : why;
        const int vw = UiCanvas::text_width(value);
        const int label_chars = std::max(0, chars - static_cast<int>(value.size()) - 1);
        c.text(r.x + 4, r.y + ty, fit(setting_label(row.id), label_chars), why.empty() ? kText : kMuted);
        const int vx = r.x + r.w - 4 - vw;
        c.text(vx, r.y + ty, value, why.empty() ? kValue : kMuted);
        rows_.push_back({i, r, vx + vw / 2});
    }
    if (first_ > 0) c.text(px + pw - 14, top - 9, "\x1E", kMuted);
    if (first_ + visible < static_cast<int>(rows.size())) c.text(px + pw - 14, top + visible * rh, "\x1F", kMuted);

    // Footer: hints, and why edits are not saved.
    const int fy = py + ph - footer + 2;
    if (ctx.touch) {
        c.text(px + 8, fy + ty, fit("Tap a value to change it", chars), kMuted);
    } else {
        c.text(px + 8, fy + ty, fit("Arrows select/change, Tab: next tab", chars), kMuted);
    }
    if (!ctx.save_problem.empty()) c.text(px + 8, fy + rh + ty, fit(ctx.save_problem, chars), kWarn);
    else if (!ctx.touch) c.text(px + 8, fy + rh + ty, fit("F10/Esc close; pad A, B, LB/RB", chars), kMuted);
}

// ---- the pause dialog ---------------------------------------------------------------------------

void PauseMenu::open(bool offer_levels, bool in_game) {
    open_ = true;
    item_ = 0;
    count_ = 0;
    for (int i = 0; i < kMaxItems; ++i) {
        const auto it = static_cast<Item>(i);
        const bool offered = it == Item::Levels ? offer_levels : it == Item::LoseLife || it == Item::EndGame ? in_game : true;
        if (offered) shown_[count_++] = it;
    }
}

UiAction PauseMenu::activate(int item) {
    if (item < 0 || item >= count_) return {};
    switch (shown_[item]) {
        case Item::Resume: return {UiAction::Kind::Resume};
        case Item::Levels: return {UiAction::Kind::OpenLevelSelect};
        case Item::Settings: return {UiAction::Kind::OpenSettings};
        case Item::LoseLife: return {UiAction::Kind::LoseLife};
        case Item::EndGame: return {UiAction::Kind::EndGame};
        case Item::Quit: return {UiAction::Kind::Quit};
        default: return {};
    }
}

UiAction PauseMenu::command(UiCommand c) {
    if (!open_) return {};
    const int n = count_;
    switch (c) {
        case UiCommand::Up: item_ = (item_ + n - 1) % n; return {};
        case UiCommand::Down: item_ = (item_ + 1) % n; return {};
        case UiCommand::Activate: return activate(item_);
        case UiCommand::Close: return {UiAction::Kind::Resume};
        default: return {};
    }
}

UiAction PauseMenu::tap(int x, int y) {
    if (!open_) return {};
    for (int i = 0; i < count_; ++i) {
        if (items_[i].contains(x, y)) {
            item_ = i;
            return activate(i);
        }
    }
    return {};   // a tap beside the buttons keeps the dialog open
}

void PauseMenu::draw(UiCanvas& c, bool touch) {
    c.fill({0, 0, c.width(), c.height()}, kDim);
    if (!open_) return;
    static constexpr const char* kNames[kMaxItems] = {"Resume", "Continue from a level", "Settings", "Give up this life", "End this game", "Quit"};
    int bw = 8 * 12;
    for (int i = 0; i < count_; ++i) bw = std::max(bw, UiCanvas::text_width(kNames[static_cast<int>(shown_[i])]) + 16);
    const int button_h = touch ? 26 : 16, gap = touch ? 8 : 4;
    const int ph = 20 + count_ * (button_h + gap) + 6, pw = bw + 32;
    const Rect panel{(c.width() - pw) / 2, (c.height() - ph) / 2, pw, ph};
    c.fill(panel, kPanel);
    c.frame(panel, kBorder);
    c.text(panel.x + (pw - UiCanvas::text_width("PAUSED")) / 2, panel.y + 6, "PAUSED", kTitle);
    for (int i = 0; i < count_; ++i) {
        const char* name = kNames[static_cast<int>(shown_[i])];
        items_[i] = {panel.x + 16, panel.y + 20 + i * (button_h + gap), bw, button_h};
        if (i == item_) c.fill(items_[i], kSelected);
        c.frame(items_[i], kBorder);
        c.text(items_[i].x + (bw - UiCanvas::text_width(name)) / 2, items_[i].y + (button_h - 8) / 2, name, kText);
    }
}

}  // namespace pre2::app
