// The level select ("CONTINUE"): model and drawing, no SDL. Two columns, BEGINNER and EXPERT, of
// the levels; a level is unlocked once the player has reached it in that mode (app/progress.hpp).
// Beginner has eight cells and Expert ten: a beginner game ends at the CASTLE picture after its
// eighth level, and only an expert game goes on to levels 9 and 10. A pick is started by typing
// into the game's own code screen (app/host.hpp).
//
// Keyboard and gamepad move over the unlocked cells and BACK (Up/Down in a column, Left/Right
// between the columns); a tap acts where it lands. Locked cells are drawn dim and do nothing.
#pragma once

#include <definitive/settings_menu.hpp>
#include "app/progress.hpp"
#include "core/int.hpp"
#include <definitive/ui_canvas.hpp>

namespace pre2::app {

inline constexpr int kLevelRows = kExpertLevels;   // the longer column
bool level_unlocked(const Progress& p, int level, bool expert);

struct LevelResult {
    enum class Kind : u8 { None, Close, PickLevel };
    Kind kind = Kind::None;
    int level = 0;
    bool expert = false;
};

class LevelSelect {
public:
    // What the keyboard and the gamepad have selected: a cell, or BACK.
    struct Focus {
        bool back = true;
        bool expert = false;
        int level = 0;
        bool operator==(const Focus&) const = default;
    };

    void open(const Progress& p);
    void close() { open_ = false; }
    bool is_open() const { return open_; }
    const Progress& progress() const { return progress_; }
    Focus focus() const { return focus_; }

    LevelResult command(def::MenuCommand c);
    // A tap outside the panel closes it. Locked cells and space between controls have no action.
    LevelResult tap(int x, int y);
    void layout(def::Box output, bool touch);
    void draw(def::Canvas8& canvas, bool touch) const;

    def::Box panel() const { return panel_; }
    def::Box cell(int level, bool expert) const;
    def::Box back_button() const { return back_; }

private:
    LevelResult activate() const;
    bool unlocked(int level, bool expert) const { return level_unlocked(progress_, level, expert); }
    void step_column(int d);
    void switch_column(bool expert);

    bool open_ = false;
    Progress progress_;
    Focus focus_;
    def::Box panel_{}, back_{};
};

}  // namespace pre2::app
