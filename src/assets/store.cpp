#include "assets/store.hpp"

#include <algorithm>
#include <stdexcept>

#include "assets/codec.hpp"
#include "assets/error.hpp"
#include "assets/music.hpp"

namespace pre2::assets {

namespace {

// The resource table ResourceNameAt reads (assets.md section 9).
constexpr const char* kResourceFile[18] = {
    "PRES.TRK",  "CODE.TRK",    "CARTE.TRK",   "PRESENTA.TRK", "GLACE.TRK",   "MAP.SQZ",
    "MOTIF.SQZ", "UNION.SQZ",   "MENU.SQZ",    "MINES.TRK",    "MYSTERY.TRK", "GAMEOVER.SQZ",
    "MENU2.SQZ", "MONSTER.TRK", "FINAL.TRK",   "BRAVO.TRK",    "KOOL.TRK",    "BOULA.TRK",
};

std::vector<u8> load(const AssetSource& src, const char* name) {
    const std::vector<u8> file = src.read(name);
    return decode_sqz(file, name);
}

}  // namespace

const char* resource_slot_file(int slot) {
    if (slot < 0 || slot >= 18) throw std::out_of_range("resource slot out of range");
    return kResourceFile[slot];
}

AssetStore::AssetStore(const AssetSource& source) : source_(source) {
    GameAssets& a = assets_;
    const std::vector<u8> seed = load(source, "KEYB.SQZ");
    if (seed.size() != a.input_log_seed.size()) {
        throw AssetError(AssetError::Kind::Corrupt, "KEYB.SQZ", "expected 2048 decoded bytes");
    }
    std::ranges::copy(seed, a.input_log_seed.begin());
    a.font = decode_font_sheet(load(source, "ALLFONTS.SQZ"));
    a.sprites = decode_sprite_sheet(load(source, "SPRITES.SQZ"));
    a.shared_tiles = decode_tile_sheet(load(source, "UNION.SQZ"), "UNION.SQZ");
    a.front_tiles = decode_tile_sheet(load(source, "FRONT.SQZ"), "FRONT.SQZ");
    for (int i = 0; i < 6; ++i) {
        const std::string name = "BACK" + std::to_string(i) + ".SQZ";
        std::vector<u8>& bytes = a.backdrop_bytes[static_cast<std::size_t>(i)];
        bytes = load(source, name.c_str());
        a.backdrops[static_cast<std::size_t>(i)] = decode_planar_picture(bytes).image;
    }
    a.titus = decode_mode13_picture(load(source, "TITUS.SQZ"));
    a.present = decode_present_screen(load(source, "PRESENT.SQZ"));
    a.menu = decode_mode13_picture(load(source, "MENU.SQZ"));
    a.menu2 = decode_planar_picture_with_palette(load(source, "MENU2.SQZ"));
    a.castle = decode_mode13_picture(load(source, "CASTLE.SQZ"));
    a.theend = decode_mode13_picture(load(source, "THEEND.SQZ"));
    a.game_over = decode_planar_picture(load(source, "GAMEOVER.SQZ"));
    a.game_over.palette = game_over_palette();
    a.motif = decode_planar_picture(load(source, "MOTIF.SQZ"));
    a.world_map = decode_world_map(load(source, "MAP.SQZ"));
    a.intro = decode_intro_picture(load(source, "LEVELH.SQZ"), load(source, "LEVELI.SQZ"));
    a.sound_bank = load(source, "SAMPLE.SQZ");
    for (int slot = 0; slot < 18; ++slot) {
        const std::string name = kResourceFile[slot];
        if (name.size() > 4 && name.compare(name.size() - 4, 4, ".TRK") == 0) {
            a.music.push_back(MusicTrack{slot, name, decode_music(source.read(name), name).module});
        }
    }
}

const MusicTrack* AssetStore::music_for_slot(int slot) const {
    for (const MusicTrack& t : assets_.music) {
        if (t.slot == slot) return &t;
    }
    return nullptr;
}

LevelAssets AssetStore::load_level(int level) const {
    LevelAssets l;
    l.info = level_info(level);   // throws std::out_of_range
    const auto backdrop = static_cast<std::size_t>(l.info.backdrop_id);
    const std::vector<u8> level_bytes = load(source_, l.info.file_name.c_str());
    l.file = decode_level_file(level_bytes, l.info.map_rows, l.info.file_name);
    l.cells = level_cells(level_bytes, assets_.backdrop_bytes[backdrop], l.info.map_rows);
    l.tiles = build_level_tiles(l.file, assets_.shared_tiles, &assets_.sprites);
    l.state = parse_level_state(l.file);
    l.backdrop = assets_.backdrops[backdrop];
    return l;
}

}  // namespace pre2::assets
