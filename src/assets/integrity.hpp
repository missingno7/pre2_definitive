// The condition of the user's game files, for the log and for error messages.
//
// The sizes stored in the files catch only some damage: most single changed bits leave the
// decoded size as it was. So every file is first compared with the files of the known releases
// (known_files.inc: the GOG release and the floppy release as cracked by Hybrid). A file that
// matches is intact. One that does not is not rejected for that, since it may be from another
// release; it is named, so that a wrong picture or sound can be traced to it.
#pragma once

#include <array>
#include <string>
#include <vector>

#include "assets/source.hpp"

namespace pre2::assets {

// The files the program reads: 39 SQZ and 12 TRK.
inline constexpr std::array<const char*, 51> kGameFiles = {
    "ALLFONTS.SQZ", "BACK0.SQZ",   "BACK1.SQZ",   "BACK2.SQZ",    "BACK3.SQZ",  "BACK4.SQZ",   "BACK5.SQZ",
    "CASTLE.SQZ",   "FRONT.SQZ",   "GAMEOVER.SQZ", "KEYB.SQZ",    "LEVEL1.SQZ", "LEVEL2.SQZ",  "LEVEL3.SQZ",
    "LEVEL4.SQZ",   "LEVEL5.SQZ",  "LEVEL6.SQZ",  "LEVEL7.SQZ",   "LEVEL8.SQZ", "LEVEL9.SQZ",  "LEVELA.SQZ",
    "LEVELB.SQZ",   "LEVELC.SQZ",  "LEVELD.SQZ",  "LEVELE.SQZ",   "LEVELF.SQZ", "LEVELG.SQZ",  "LEVELH.SQZ",
    "LEVELI.SQZ",   "MAP.SQZ",     "MENU.SQZ",    "MENU2.SQZ",    "MOTIF.SQZ",  "PRESENT.SQZ", "SAMPLE.SQZ",
    "SPRITES.SQZ",  "THEEND.SQZ",  "TITUS.SQZ",   "UNION.SQZ",    "BOULA.TRK",  "BRAVO.TRK",   "CARTE.TRK",
    "CODE.TRK",     "FINAL.TRK",   "GLACE.TRK",   "KOOL.TRK",     "MINES.TRK",  "MONSTER.TRK", "MYSTERY.TRK",
    "PRES.TRK",     "PRESENTA.TRK"};

enum class FileFinding {
    Missing,
    Unreadable,
    Damaged,        // does not decode to what its header declares; the game cannot start
    DamagedMusic,   // the same for a music file; the game starts (music.hpp)
    Unknown,        // decodes, but is not the file of a known release
};

struct FileReport {
    std::string name;
    FileFinding finding;
    std::string detail;   // one sentence fragment for the user: "GLACE.TRK: <detail>"
};

// Every file of kGameFiles that is not a known intact one, in that order.
std::vector<FileReport> check_game_files(const AssetSource& source);

}  // namespace pre2::assets
