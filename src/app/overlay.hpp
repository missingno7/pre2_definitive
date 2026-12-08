// The in-game settings overlay and the pause dialog: models and drawing, no SDL.
//
// The overlay has four tabs (Display, Enhancements, Audio, Controls). Each editable row is one
// setting; a change takes effect at once and is saved alone (the host commits that one field).
// A row that cannot apply here shows why instead of its value and cannot be edited. Keyboard,
// gamepad, mouse and touch all reach it through Command and tap().
//
// The pause dialog (Android Back, gamepad Guide, the touch pause corner) offers Resume,
// Settings and Quit.
#pragma once

#include <span>
#include <string>
#include <vector>

#include "app/settings.hpp"
#include "app/ui_canvas.hpp"

namespace pre2::app {

enum class OverlayTab : u8 { Display, Enhancements, Audio, Controls, Count };
inline constexpr int kOverlayTabs = static_cast<int>(OverlayTab::Count);

// What decides whether a row can apply on this machine and run.
struct OverlayContext {
    bool audio_available = true;
    bool windowed = true;          // false where the program always fills the screen (Android)
    bool vsync_supported = true;
    bool touch = false;            // bigger rows, touch hints
    std::string save_problem;      // why edits are not saved ("" when they are)
};

enum class UiCommand : u8 { Up, Down, Left, Right, Activate, NextTab, PrevTab, Close };

struct UiAction {
    enum class Kind : u8 { None, Changed, Close, Resume, OpenSettings, Quit };
    Kind kind = Kind::None;
    SettingId id = SettingId::Mode;   // Changed
};

struct OverlayRow {
    bool editable = false;
    SettingId id = SettingId::Mode;   // editable rows
    const char* text = "";            // information rows
};

// The rows of a tab, in order.
std::span<const OverlayRow> overlay_rows(OverlayTab tab);
// Why row `id` cannot apply ("" when it can).
std::string row_unavailable(SettingId id, const Settings& s, const OverlayContext& ctx);
// The value as the overlay shows it.
std::string row_value(SettingId id, const Settings& s);

class Overlay {
public:
    void open();
    void close() { open_ = false; }
    bool is_open() const { return open_; }
    OverlayTab tab() const { return tab_; }
    int row() const { return row_; }   // index into overlay_rows(tab())
    SettingId selected() const;

    // Navigation and editing. Changes `s` for a Changed action.
    UiAction command(UiCommand c, Settings& s, const OverlayContext& ctx);
    // A click or tap at canvas pixel (x, y), using the layout of the last draw().
    UiAction tap(int x, int y, Settings& s, const OverlayContext& ctx);
    void draw(UiCanvas& canvas, const Settings& s, const OverlayContext& ctx);

private:
    void select_first();
    void step_row(int d);
    UiAction change(Settings& s, const OverlayContext& ctx, int direction);

    bool open_ = false;
    OverlayTab tab_ = OverlayTab::Display;
    int row_ = 0;
    int first_ = 0;   // first visible row (scrolling)
    // Layout of the last draw, for tap().
    Rect panel_{}, close_{};
    Rect tabs_[kOverlayTabs]{};
    struct RowRect {
        int row;
        Rect r;
        int value_x;   // taps left of the value's centre step back
    };
    std::vector<RowRect> rows_;
};

class PauseMenu {
public:
    enum class Item : u8 { Resume, Settings, Quit, Count };

    void open() {
        open_ = true;
        item_ = 0;
    }
    void close() { open_ = false; }
    bool is_open() const { return open_; }
    int item() const { return item_; }

    UiAction command(UiCommand c);
    UiAction tap(int x, int y);
    void draw(UiCanvas& canvas, bool touch);

private:
    UiAction activate(int item);

    bool open_ = false;
    int item_ = 0;
    Rect items_[static_cast<int>(Item::Count)]{};
};

}  // namespace pre2::app
