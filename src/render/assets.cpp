#include "render/assets.hpp"

namespace pre2::render {

// LoadSpriteSheet / ExpandSpriteFrames / BuildFrameOffsets (MODULE2 cs:2DFA; c/sprites.c).
SpriteSource::SpriteSource(const assets::SpriteSheet& sheet) {
    std::size_t segment = 0;   // linear address of the current segment (paragraphs * 16)
    u16 offset = 0;
    for (const assets::SpriteFrame& f : sheet.frames) {
        if (f.width == 0) break;   // a zero width ends the frame table
        const std::size_t row = f.row_bytes();
        const std::size_t block = row * f.height;
        Placement p;
        p.window = segment;
        p.offset = offset;
        p.width = f.width;
        p.height = f.height;
        frames_.push_back(p);
        // quirk (c/sprites.c BuildFrameOffsets): 1000h is subtracted at most once per frame.
        if (offset >= 0x1000) {
            offset = static_cast<u16>(offset - 0x1000);
            segment += 0x1000;
        }
        offset = static_cast<u16>(offset + block * 5);

        const std::size_t start = memory_.size();
        memory_.resize(start + block * 5, 0);
        u8* mask = memory_.data() + start;
        for (std::size_t y = 0; y < f.height; ++y) {
            for (std::size_t x = 0; x < f.width; ++x) {
                const u8 c = f.pixels[y * f.width + x];
                const std::size_t at = y * row + x / 8;
                const u8 bit = static_cast<u8>(0x80u >> (x % 8));
                if (c) mask[at] |= bit;
                for (std::size_t p2 = 0; p2 < 4; ++p2)
                    if (c & (1u << p2)) mask[(p2 + 1) * block + at] |= bit;
            }
        }
    }
}

}  // namespace pre2::render
