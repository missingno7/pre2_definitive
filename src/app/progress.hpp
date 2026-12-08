// The player's progress for the level select: the furthest level reached in each mode, stored as
// JSON beside the settings file. Presentation-side only: the game never reads it; a level is
// started by typing its code into the game's own ENTER CODE screen (app/host.hpp).
//
// Only the stages count; higher level numbers are bonus rooms entered from a level. A beginner
// game has eight (0..7): after the eighth the original shows the CASTLE picture and returns to
// the menu (LevelRestart's beginner gate). An expert game has all ten (0..9). A missing or
// damaged file means nothing reached; values outside a mode's range are clamped.
#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <utility>

namespace pre2::app {

inline constexpr int kBeginnerLevels = 8;
inline constexpr int kExpertLevels = 10;
inline constexpr int level_count(bool expert) { return expert ? kExpertLevels : kBeginnerLevels; }
inline constexpr int kProgressVersion = 1;

struct Progress {
    int beginner = -1;   // furthest level index reached (-1: none)
    int expert = -1;
    bool operator==(const Progress&) const = default;
};

// Notes that `level` was reached in that mode (a level outside the mode's stages is ignored).
// True when the furthest level grew.
bool record_reached(Progress& p, int level, bool expert);

std::string serialize_progress(const Progress& p);
// False when the text is not a well-formed progress object (`out` is then nothing reached).
bool parse_progress(std::string_view json, Progress& out);

class ProgressStore {
public:
    // An empty path keeps the progress in memory only.
    explicit ProgressStore(std::filesystem::path path = {}) : path_(std::move(path)) {}

    // Reads the file (if a path is set); a missing or damaged file is nothing reached.
    void load();
    // record_reached, and a save when it grew. True when it grew.
    bool record(int level, bool expert);
    // Writes the file atomically (a sibling temporary, then a rename). False (and `error`) on
    // failure; the old file is then intact. True without a path.
    bool save(std::string& error) const;

    const Progress& progress() const { return progress_; }
    void set(const Progress& p) { progress_ = p; }
    const std::filesystem::path& path() const { return path_; }
    // Why the last save failed ("" when it did not).
    const std::string& save_problem() const { return save_problem_; }

private:
    std::filesystem::path path_;
    Progress progress_;
    std::string save_problem_;
};

}  // namespace pre2::app
