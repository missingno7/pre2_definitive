#include "app/level_select.hpp"

#include <algorithm>
#include <string>

namespace pre2::app {

namespace {

// The colours of the other dialogs, and dim ones for locked cells.
using namespace def::dialog_colour;
constexpr u32 kLockedFill = def::argb(0x242A36);
constexpr u32 kLockedLine = def::argb(0x3A4150);
constexpr u32 kLockedText = def::argb(0x505868);
constexpr int kTop = 36, kNote = 12, kMargin = 6, kGap = 12;

// The furthest unlocked cell of a column, or -1.
int furthest(const Progress& p, bool expert) { return std::min(expert ? p.expert : p.beginner, level_count(expert) - 1); }

}  // namespace

bool level_unlocked(const Progress& p, int level, bool expert) {
    return level >= 0 && level < level_count(expert) && level <= furthest(p, expert);
}

void LevelSelect::open(const Progress& p) {
    open_ = true;
    progress_ = p;
    focus_ = Focus{};
    // The furthest beginner level is the likeliest wish; else the furthest expert one; else BACK.
    for (const bool expert : {false, true}) {
        const int f = furthest(p, expert);
        if (f >= 0) {
            focus_ = Focus{false, expert, f};
            return;
        }
    }
}

void LevelSelect::step_column(int d) {
    const bool expert = focus_.expert;
    const int top = furthest(progress_, expert);
    if (focus_.back) {
        // Back into the grid: the column last used, else the other one.
        for (const bool col : {expert, !expert}) {
            const int f = furthest(progress_, col);
            if (f < 0) continue;
            focus_ = Focus{false, col, d < 0 ? f : 0};   // Up: the column's bottom, Down: its top
            return;
        }
        return;
    }
    const int next = focus_.level + d;
    if (next < 0 || next > top) {
        focus_.back = true;   // the column ends at BACK (both ways round)
        return;
    }
    focus_.level = next;
}

void LevelSelect::switch_column(bool expert) {
    if (focus_.back || focus_.expert == expert) return;
    const int f = furthest(progress_, expert);
    if (f < 0) return;   // nothing unlocked there: stay
    focus_ = Focus{false, expert, std::min(focus_.level, f)};
}

LevelResult LevelSelect::activate() const {
    if (focus_.back) return {LevelResult::Kind::Close};
    if (!unlocked(focus_.level, focus_.expert)) return {};
    LevelResult a{LevelResult::Kind::PickLevel};
    a.level = focus_.level;
    a.expert = focus_.expert;
    return a;
}

LevelResult LevelSelect::command(def::MenuCommand c) {
    if (!open_) return {};
    switch (c) {
        case def::MenuCommand::Up: step_column(-1); return {};
        case def::MenuCommand::Down: step_column(1); return {};
        case def::MenuCommand::Left: switch_column(false); return {};
        case def::MenuCommand::Right: switch_column(true); return {};
        case def::MenuCommand::Activate: return activate();
        case def::MenuCommand::Close: return {LevelResult::Kind::Close};
        default: return {};
    }
}

LevelResult LevelSelect::tap(int x, int y) {
    if (!open_) return {};
    if (!panel_.contains(x, y)) return {LevelResult::Kind::Close};
    if (back_.contains(x, y)) return {LevelResult::Kind::Close};
    for (const bool expert : {false, true}) {
        for (int i = 0; i < level_count(expert); ++i) {
            if (!cell(i, expert).contains(x, y)) continue;
            if (!unlocked(i, expert)) return {};
            focus_ = Focus{false, expert, i};
            return activate();
        }
    }
    return {};
}

void LevelSelect::layout(def::Box output, bool touch) {
    // Rows: title, column heads, ten cell rows, a note, BACK. The row height shrinks to fit.
    const int fixed = kTop + 4 + kNote + kMargin;
    const int rh = std::clamp((output.h - 4 - fixed) / (kLevelRows + 1), 10, touch ? 24 : 15);
    const int pw = std::min(output.w - 4, 280);
    const int ph = std::min(output.h - 4, fixed + (kLevelRows + 1) * rh);
    panel_ = {output.x + (output.w - pw) / 2, output.y + (output.h - ph) / 2, pw, ph};
    const int col_w = std::min(96, (pw - 16 - kGap) / 2);
    back_ = {panel_.x + (pw - col_w) / 2, panel_.y + kTop + kLevelRows * rh + 2 + kNote, col_w, rh};
}

def::Box LevelSelect::cell(int level, bool expert) const {
    if (level >= level_count(expert)) return {};
    const int col_w = back_.w;
    const int gx = panel_.x + (panel_.w - (2 * col_w + kGap)) / 2;
    return {gx + (expert ? col_w + kGap : 0), panel_.y + kTop + level * back_.h, col_w, back_.h - 2};
}

void LevelSelect::draw(def::Canvas8& c, bool touch) const {
    c.fill({0, 0, c.width(), c.height()}, kDim);
    if (!open_) return;
    const int px = panel_.x, py = panel_.y, pw = panel_.w, rh = back_.h, col_w = back_.w;
    c.fill(panel_, kPanel);
    c.frame(panel_, kBorder);
    const auto centred = [&](int centre_x, int y, const std::string& s, u32 color) { c.text(centre_x - def::Canvas8::text_width(s) / 2, y, s, color); };
    centred(px + pw / 2, py + 7, "CONTINUE", kTitle);

    for (const bool expert : {false, true}) {
        const int x = cell(0, expert).x;
        centred(x + col_w / 2, py + 22, expert ? "EXPERT" : "BEGINNER", kValue);
        for (int i = 0; i < level_count(expert); ++i) {
            const def::Box r = cell(i, expert);
            const std::string name = "LEVEL " + std::to_string(i + 1);
            if (!unlocked(i, expert)) {
                c.fill(r, kLockedFill);
                c.frame(r, kLockedLine);
                centred(r.x + r.w / 2, r.y + (r.h - 8) / 2, name, kLockedText);
                continue;
            }
            if (focus_ == Focus{false, expert, i}) c.fill(r, kSelected);
            c.frame(r, kBorder);
            centred(r.x + r.w / 2, r.y + (r.h - 8) / 2, name, kText);
        }
        // Where the beginner column ends: the last two levels belong to an expert game.
        if (!expert) {
            const std::string only = "EXPERT ONLY";
            const int rows = kLevelRows - kBeginnerLevels;
            if (def::Canvas8::text_width(only) <= col_w)
                centred(x + col_w / 2, py + kTop + kBeginnerLevels * rh + (rows * rh - 2 - 8) / 2, only, kLockedText);
        }
    }

    const int ny = back_.y - kNote;
    const bool any = furthest(progress_, false) >= 0 || furthest(progress_, true) >= 0;
    const char* note = !any ? "Levels appear here once reached" : touch ? "Tap a level to start there" : "Enter starts, Esc goes back";
    centred(px + pw / 2, ny, note, any ? kMuted : kText);

    if (focus_.back) c.fill(back_, kSelected);
    c.frame(back_, kBorder);
    centred(back_.x + back_.w / 2, back_.y + (rh - 8) / 2, "BACK", kText);
}

}  // namespace pre2::app
