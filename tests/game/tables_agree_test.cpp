// The asset layer keeps the few program tables its decoders need (assets/exe_tables.hpp); the
// game's typed tables (game/tables/) hold the same data in the game's terms. Both are generated
// from the reconstruction, by different scripts. This checks that they agree.
//
// Exit 0 = pass. Needs no game files.
#include <cstddef>
#include <cstdio>

#include "assets/exe_tables.hpp"
#include "game/levels.hpp"
#include "game/records.hpp"
#include "game/tables/frontend.hpp"
#include "game/tables/level.hpp"
#include "game/tables/palettes.hpp"
#include "game/tables/player.hpp"
#include "game/tables/sprites.hpp"

using namespace pre2;
namespace exe = pre2::assets::exe;

namespace {

int failures = 0;
void check(bool ok, const char* what, std::size_t index) {
    if (!ok && ++failures <= 20) std::printf("FAIL %s [%zu]\n", what, index);
}

template <std::size_t N>
void same_palette(const std::array<tables::Rgb6, N>& game, const unsigned char* raw, const char* what) {
    for (std::size_t i = 0; i < N; ++i)
        check(game[i].r == raw[3 * i] && game[i].g == raw[3 * i + 1] && game[i].b == raw[3 * i + 2], what, i);
}

}  // namespace

int main() {
    // Frame metrics: the asset layer has the raw hot Y, the game the value after
    // LoadSpriteSheet's transform (height - raw, 8-bit).
    check(tables::kFrameMetrics.size() * 2 == sizeof(exe::kFrameSize), "frame count", 0);
    for (std::size_t f = 0; f < tables::kFrameMetrics.size(); ++f) {
        const tables::FrameMetrics& m = tables::kFrameMetrics[f];
        check(m.width == exe::kFrameSize[2 * f] && m.height == exe::kFrameSize[2 * f + 1], "frame size", f);
        check(m.hot_x == exe::kFrameHot[2 * f] && m.hot_y == static_cast<u8>(m.height - exe::kFrameHot[2 * f + 1]), "frame hot spot", f);
    }

    same_palette(tables::kStartupDacTable, exe::kStartupPalette, "start-up palette");
    same_palette(tables::kGameOverPalette, exe::kGameOverPalette, "game-over palette");
    same_palette(tables::kWorldMapPalette, exe::kWorldMapPalette, "world-map palette");
    same_palette(tables::kMapScreenPalette, exe::kMapScreenPalette, "map-screen palette");
    same_palette(tables::kDarkPalette, exe::kFadeTargetPalette, "fade-target palette");
    same_palette(tables::kPresentMorphPalette, exe::kPresentMorphPalette, "PRESENT morph palette");
    // The asset layer has one palette per level; the game has the blocks and the level's index.
    for (std::size_t level = 0; level < tables::kLevelPaletteIndex.size(); ++level)
        same_palette(tables::kLevelPaletteBank[tables::kLevelPaletteIndex[level]], exe::kLevelPalettes + 48 * level, "level palette");

    for (std::size_t i = 0; i < 16; ++i) {
        check(tables::kLevelMusicSlot[i] == exe::kLevelMusicSlot[i], "level music slot", i);
        check(tables::kLevelMapRowsTable[i] == exe::kLevelMapRows[i], "level map rows", i);
        check(static_cast<unsigned char>(tables::kBackFileChar[i]) == exe::kBackFileChar[i], "backdrop file letter", i);
    }
    for (unsigned stage = 0; stage < kWorldMapLevels; ++stage) {
        check(warp_destination(stage) == exe::kWarpLevel[stage], "warp level", stage);
    }
    for (unsigned room = kWorldMapLevels; room <= kLevelCount; ++room) {
        unsigned stage = 0;
        while (stage < kWorldMapLevels && exe::kWarpLevel[stage] != room) ++stage;
        const unsigned expected = stage < kWorldMapLevels ? stage : kNoWarpEntry;
        check(warp_return_level(room) == expected, "warp return", room);
    }
    check(warp_return_level(kNoWarpEntry) == kNoWarpEntry, "warp return ignores no-entry marker", 0);
    for (std::size_t i = 0; i < tables::kMapNodes.size(); ++i)
        check(tables::kMapNodes[i].x == exe::kMapNode[2 * i] && tables::kMapNodes[i].y == exe::kMapNode[2 * i + 1], "map node", i);

    // A thrown axe starts where the swing last showed the weapon. Every weapon is shown on the first
    // frames of each attack and on the three that end with the release, so the position always
    // belongs to this swing (player_weapons.cpp).
    for (const PlayerAnim attack : {PlayerAnim::Attack, PlayerAnim::JumpAttack, PlayerAnim::CrouchAttack}) {
        const unsigned first = tables::kAnimSeqPtrTable[index_of(attack)].index;
        unsigned release = first;
        while ((tables::kPlayerAnimScripts[release] & 0x4000) == 0) ++release;
        for (const tables::WeaponRecord& weapon : tables::kWeapons) {
            const auto shown = [&](unsigned word) {
                const unsigned body = tables::kPlayerAnimScripts[word] & 0x1FFF;
                for (unsigned row = weapon.first_row; row < unsigned{weapon.first_row} + weapon.row_count; ++row)
                    if (tables::kWeaponOverlayRows[row].body_key == body) return true;
                return false;
            };
            check(shown(first) && shown(first + 1) && shown(release - 2) && shown(release - 1) && shown(release),
                  "weapon shown before the throw", index_of(attack));
        }
    }

    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("the asset layer's tables agree with the game's\n");
    return 0;
}
