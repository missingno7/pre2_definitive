// AssetStore: loads everything the game needs from an AssetSource.
#pragma once

#include <array>
#include <string>
#include <vector>

#include "assets/font.hpp"
#include "assets/level.hpp"
#include "assets/pictures.hpp"
#include "assets/source.hpp"
#include "assets/sprites.hpp"
#include "assets/tiles.hpp"

namespace pre2::assets {

// A tracker module (.TRK, LZSS-decoded) for the audio engine, as raw bytes (audio.md). A damaged
// file does not stop the load (music.hpp).
struct MusicTrack {
    int slot = 0;             // resource slot 0..17 (LevelMusicSlot values index this)
    std::string file_name;    // "MINES.TRK"
    std::vector<u8> bytes;
};

// Everything that does not depend on the level being played. A plain value: replacement assets can
// be assembled by filling the fields without any file.
struct GameAssets {
    // KEYB.SQZ: input/count pairs, followed by the demo difficulty and stage.
    std::array<u8, 2048> input_log_seed{};
    FontSheet font;                   // ALLFONTS.SQZ
    SpriteSheet sprites;              // SPRITES.SQZ + frame table
    TileSheet shared_tiles;           // UNION.SQZ, 544 graphics (TileIndexTable values 100h..)
    TileSheet front_tiles;            // FRONT.SQZ, 163 foreground overlay graphics
    std::array<IndexedImage, 6> backdrops;   // BACK0..BACK5, 320x200 (palette: the level's)
    std::array<std::vector<u8>, 6> backdrop_bytes;   // the same as stored (level_cells)
    Picture titus;                    // TITUS.SQZ
    PresentScreen present;            // PRESENT.SQZ
    Picture menu;                     // MENU.SQZ (the front end picture)
    Picture menu2;                    // MENU2.SQZ (picture shown before the level intro, with palette)
    Picture castle;                   // CASTLE.SQZ
    Picture theend;                   // THEEND.SQZ
    Picture game_over;                // GAMEOVER.SQZ (palette: game_over_palette())
    Picture motif;                    // MOTIF.SQZ (palette: whatever is current when shown)
    Picture world_map;                // MAP.SQZ (palette: world_map_palette())
    Picture intro;                    // LEVELH.SQZ + LEVELI.SQZ, 640x415 grey picture
    std::vector<u8> sound_bank;       // SAMPLE.SQZ decoded (60769 bytes: the 60768-byte bank + the decoder's extra byte)
    std::vector<MusicTrack> music;    // the 12 .TRK files, ordered by slot
};

// Names of the 18 resource slots (assets.md section 9): files loaded on demand by the original.
const char* resource_slot_file(int slot);

class AssetStore {
public:
    // Reads and decodes every shared file now. Throws AssetError on a missing or corrupt file.
    // `source` must outlive the store (it is used again by load_level).
    explicit AssetStore(const AssetSource& source);

    const GameAssets& assets() const { return assets_; }

    // The tracker module of a resource slot, or nullptr when the slot is not a .TRK.
    const MusicTrack* music_for_slot(int slot) const;

    // Loads and derives one level (id 0..15) on demand. Throws AssetError / std::out_of_range.
    LevelAssets load_level(int level) const;

private:
    const AssetSource& source_;
    GameAssets assets_;
};

}  // namespace pre2::assets
