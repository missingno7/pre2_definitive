#include "render/pack.hpp"
#include "render/frame.hpp"

namespace pre2::render {
def::PackCatalog level_pack(std::span<const assets::LevelAssets> levels) {
    def::PackCatalog catalog("pre2");
    for (const auto& level : levels) {
        const auto id = unsigned(level.info.id);
        const auto prefix = "level-" + std::to_string(id + 1);
        std::vector<def::Color> palette;
        std::ranges::transform(level.info.palette, std::back_inserter(palette), display_color);
        for (unsigned tile = 0; tile < assets::kTileIdCount; ++tile) {
            if (level.tiles.tile_class[tile] == assets::kTileTransparent) continue;
            const auto& pixels = level.tiles.graphic[tile].pixels;
            std::vector<u8> mask;
            if (level.tiles.tile_class[tile] != assets::kTileOpaque)
                std::ranges::transform(pixels, std::back_inserter(mask), [](u8 pixel) { return pixel == 0; });
            def::PackItem item;
            item.binding = level_tile_key(id, tile);
            item.original_number = tile;
            item.name = prefix + "/terrain/tile-" + std::to_string(tile);
            item.kind = def::PackKind::tile;
            item.where = "Visible level terrain after the native tile animation and clipping";
            item.width = item.height = 16;
            item.frames = {std::make_shared<def::Image>(16, 16, std::vector<u8>(pixels.begin(), pixels.end()),
                                                       palette, std::move(mask))};
            catalog.add(std::move(item));
        }
        const auto& backdrop = level.backdrop;
        if (backdrop.pixels.empty()) continue;
        def::PackItem item;
        item.binding = level_backdrop_key(id);
        item.original_number = level.info.backdrop_id;
        item.name = prefix + "/backdrop";
        item.kind = def::PackKind::layer;
        item.where = "Level backdrop through the original masks, shake and backdrop placement";
        item.width = backdrop.width;
        item.height = backdrop.height;
        item.frames = {std::make_shared<def::Image>(item.width, item.height, backdrop.pixels, palette)};
        catalog.add(std::move(item));
    }
    return catalog;
}
}
