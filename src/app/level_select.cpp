#include "app/level_select.hpp"

#include <algorithm>
#include <string>

namespace pre2::app {

namespace {

// The colours of the other dialogs (app/overlay.cpp), and dim ones for locked cells.
constexpr u32 kDim = argb(0x000000, 150);
constexpr u32 kPanel = argb(0x1C2230, 240);
constexpr u32 kBorder = argb(0x8090B0);
constexpr u32 kTitle = argb(0xFFE080);
constexpr u32 kText = argb(0xE8E8E8);
constexpr u32 kMuted = argb(0x8890A0);
constexpr u32 kValue = argb(0x90D0FF);
constexpr u32 kSelected = argb(0x3A4A70);
constexpr u32 kLockedFill = argb(0x242A36);
constexpr u32 kLockedLine = argb(0x3A4150);
constexpr u32 kLockedText = argb(0x505868);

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

UiAction LevelSelect::activate() const {
    if (focus_.back) return {UiAction::Kind::Close};
    if (!unlocked(focus_.level, focus_.expert)) return {};
    UiAction a{UiAction::Kind::PickLevel};
    a.level = focus_.level;
    a.expert = focus_.expert;
    return a;
}

UiAction LevelSelect::command(UiCommand c) {
    if (!open_) return {};
    switch (c) {
        case UiCommand::Up: step_column(-1); return {};
        case UiCommand::Down: step_column(1); return {};
        case UiCommand::Left: switch_column(false); return {};
        case UiCommand::Right: switch_column(true); return {};
        case UiCommand::Activate: return activate();
        case UiCommand::Close: return {UiAction::Kind::Close};
        default: return {};
    }
}

UiAction LevelSelect::tap(int x, int y) {
    if (!open_) return {};
    if (!panel_.contains(x, y)) return {UiAction::Kind::Close};
    if (back_.contains(x, y)) return {UiAction::Kind::Close};
    for (const bool expert : {false, true}) {
        for (int i = 0; i < level_count(expert); ++i) {
            if (!cells_[expert ? 1 : 0][i].contains(x, y)) continue;
            if (!unlocked(i, expert)) return {};
            focus_ = Focus{false, expert, i};
            return activate();
        }
    }
    return {};
}

void LevelSelect::draw(UiCanvas& c, bool touch) {
    c.fill({0, 0, c.width(), c.height()}, kDim);
    if (!open_) return;
    // Rows: title, column heads, ten cell rows, a note, BACK. The row height shrinks to fit.
    constexpr int kTop = 36, kNote = 12, kMargin = 6;
    const int fixed = kTop + 4 + kNote + kMargin;
    const int rh = std::clamp((c.height() - 4 - fixed) / (kLevelRows + 1), 10, touch ? 24 : 15);
    const int pw = std::min(c.width() - 4, 280);
    const int ph = std::min(c.height() - 4, fixed + (kLevelRows + 1) * rh);
    panel_ = {(c.width() - pw) / 2, (c.height() - ph) / 2, pw, ph};
    const int px = panel_.x, py = panel_.y;
    c.fill(panel_, kPanel);
    c.frame(panel_, kBorder);
    const auto centred = [&](int cx, int y, const std::string& s, u32 color) { c.text(cx - UiCanvas::text_width(s) / 2, y, s, color); };
    centred(px + pw / 2, py + 7, "CONTINUE", kTitle);

    const int gap = 12;
    const int col_w = std::min(96, (pw - 16 - gap) / 2);
    const int gx = px + (pw - (2 * col_w + gap)) / 2;
    for (const bool expert : {false, true}) {
        const int x = gx + (expert ? col_w + gap : 0);
        centred(x + col_w / 2, py + 22, expert ? "EXPERT" : "BEGINNER", kValue);
        for (int i = 0; i < kLevelRows; ++i) {
            Rect& r = cells_[expert ? 1 : 0][i];
            if (i >= level_count(expert)) {
                r = {};
                continue;
            }
            r = {x, py + kTop + i * rh, col_w, rh - 2};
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
            if (UiCanvas::text_width(only) <= col_w)
                centred(x + col_w / 2, py + kTop + kBeginnerLevels * rh + (rows * rh - 2 - 8) / 2, only, kLockedText);
        }
    }

    const int ny = py + kTop + kLevelRows * rh + 2;
    const bool any = furthest(progress_, false) >= 0 || furthest(progress_, true) >= 0;
    const char* note = !any ? "Levels appear here once reached" : touch ? "Tap a level to start there" : "Enter starts, Esc goes back";
    centred(px + pw / 2, ny, note, any ? kMuted : kText);

    back_ = {px + (pw - col_w) / 2, ny + kNote, col_w, rh};
    if (focus_.back) c.fill(back_, kSelected);
    c.frame(back_, kBorder);
    centred(back_.x + back_.w / 2, back_.y + (rh - 8) / 2, "BACK", kText);
}

}  // namespace pre2::app
