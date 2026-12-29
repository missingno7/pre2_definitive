// The in-game settings overlay and the pause dialog: models and drawing, no SDL.
//
// The overlay has seven tabs, the last one only where there are touch controls: Display (the picture's shape and the smooth settings), Window,
// Gameplay (the simulation: the one setting that changes the game), Audio, the keys, the gamepad's buttons and the touch controls. Each
// editable row is one setting; a change takes effect at once and is saved alone (the host commits that one field).
// A row that cannot apply here shows why instead of its value and cannot be edited. Keyboard,
// gamepad, mouse and touch all reach it through Command, tap() and drag().
//
// The Keys and Gamepad tabs list the actions (app/controls.hpp) with a primary and a secondary
// binding each. Choosing one waits for the next key or button (capturing()), which the host hands over.
//
// The pause dialog (Android Back, gamepad Start and Guide, the touch pause corner) offers Resume,
// Settings and Quit, and on the game's menu "Continue from a level" (app/level_select.hpp).
#pragma once

#include <definitive/menu.hpp>
#include <span>
#include <string>
#include <vector>

#include "app/controls.hpp"
#include "app/settings.hpp"
#include "app/ui_canvas.hpp"

namespace pre2::app {

enum class OverlayTab : u8 { Display, Window, Gameplay, Audio, Keys, Gamepad, Touch, Count };
inline constexpr int kOverlayTabs = static_cast<int>(OverlayTab::Count);

// What decides whether a row can apply on this machine and run.
struct OverlayContext {
    bool hd_tiles = false;
    bool audio_available = true;
    bool windowed = true;          // false where the program always fills the screen (Android)
    bool vsync_supported = true;
    bool touch = false;            // bigger rows, touch hints
    bool pad = false;              // a gamepad was used last: its hints
    PadStyle pad_style = PadStyle::Xbox;
    KeyChars key_chars{};
    std::string save_problem;      // why edits are not saved ("" when they are)
};

enum class UiCommand : u8 { Up, Down, Left, Right, Activate, Clear, NextTab, PrevTab, Close };

struct UiAction {
    enum class Kind : u8 { None, Changed, ControlsChanged, Close, Resume, OpenSettings, EditTouch, LoseLife, EndGame, Quit, OpenLevelSelect, PickLevel };
    Kind kind = Kind::None;
    SettingId id = SettingId::Mode;   // Changed
    int level = 0;                    // PickLevel: level index 0..9
    bool expert = false;              // PickLevel
};

struct OverlayRow {
    enum class Kind : u8 { Info, Setting, Bind, Reset, EditTouch };
    Kind kind = Kind::Info;
    SettingId id = SettingId::Mode;   // Setting
    const char* text = "";            // Info, Reset, EditTouch
    Action action = Action::Count;    // Bind
    constexpr bool editable() const { return kind != Kind::Info; }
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
    int row() const { return cursor_.row; }   // index into overlay_rows(tab())
    SettingId selected() const;        // Mode when the row is not a setting
    Action selected_action() const;    // Count when the row is not an action
    std::size_t selected_binding() const { return which_; }   // 0 primary, 1 secondary

    // An action waits for the key or button it shall have, for kCaptureTime at most.
    static constexpr LogicalDuration kCaptureTime = LogicalDuration::from_ns(6'000'000'000);
    bool capturing() const { return capture_ != Action::Count; }
    UiAction capture_key(Key k, Settings& s);
    UiAction capture_button(PadSlot b, Settings& s);
    UiAction clear_binding(Settings& s);   // of the selected row
    void cancel_capture() { capture_ = Action::Count; }
    void tick(LogicalDuration wall);   // time passes

    // Navigation and editing. Changes `s` for a Changed action.
    UiAction command(UiCommand c, Settings& s, const OverlayContext& ctx);
    // A click or tap at canvas pixel (x, y), using the layout of the last draw().
    UiAction tap(int x, int y, Settings& s, const OverlayContext& ctx);
    // The finger moved the list by whole rows (down: positive).
    void scroll(int rows);
    int row_height() const { return row_height_; }
    void draw(UiCanvas& canvas, const Settings& s, const OverlayContext& ctx);

private:
    const OverlayRow* current() const;
    void select_first();
    void step_row(int d);
    UiAction change(Settings& s, const OverlayContext& ctx, int direction);
    std::string help(const OverlayContext& ctx, const Settings& settings) const;
    void draw_capture(UiCanvas& c);

    bool open_ = false;
    OverlayTab tab_ = OverlayTab::Display;
    def::MenuCursor cursor_;
    int row_height_ = 12;
    std::size_t which_ = 0;
    Action capture_ = Action::Count;
    LogicalDuration capture_left_{};
    std::string note_;   // why the last key or button was not taken
    // Layout of the last draw, for tap().
    Rect panel_{}, close_{};
    Rect tabs_[kOverlayTabs]{};
    struct RowRect {
        int row;
        Rect r;
        int value_x;   // taps left of the value's centre step back; Bind: where the secondary one begins
    };
    std::vector<RowRect> rows_;
    Rect clear_{};     // in the capture box
};

class PauseMenu {
public:
    // Levels ("Continue from a level") is offered only while the game's menu picture is up, LoseLife
    // and EndGame (the original's F1 and F2) only in a live game, TouchButtons with touch controls.
    enum class Item : u8 { Resume, Levels, Settings, TouchButtons, LoseLife, EndGame, Quit, Count };

    void open(bool offer_levels = false, bool in_game = false, bool touch = false);
    void close() { open_ = false; }
    bool is_open() const { return open_; }
    int item() const { return cursor_.row; }            // index into the items shown
    int item_count() const { return count_; }
    Item item_at(int i) const { return shown_[i]; }

    UiAction command(UiCommand c);
    UiAction tap(int x, int y);
    void draw(UiCanvas& canvas, bool touch);

private:
    static constexpr int kMaxItems = static_cast<int>(Item::Count);
    UiAction activate(int item);

    bool open_ = false;
    def::MenuCursor cursor_;
    int count_ = 0;
    Item shown_[kMaxItems]{};
    Rect items_[kMaxItems]{};
};

}  // namespace pre2::app
