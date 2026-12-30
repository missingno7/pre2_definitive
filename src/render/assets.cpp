#include "render/assets.hpp"

namespace pre2::render {

namespace {
constexpr u16 kSegmentStep = 0x1000;
constexpr std::size_t kFrameBlocks = 5;   // the mask and the four colour planes
}  // namespace

// LoadSpriteSheet / ExpandSpriteFrames / BuildFrameOffsets (c/sprites.c).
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
        p.linear = segment + offset == memory_.size() && offset + block * kFrameBlocks <= 65536;
        frames_.push_back(p);
        // An offset of 4 KiB or more moves on to the next segment window, 4 KiB further.
        // quirk (c/sprites.c BuildFrameOffsets): at most once per frame.
        if (offset >= kSegmentStep) {
            offset = static_cast<u16>(offset - kSegmentStep);
            segment += kSegmentStep;
        }
        offset = static_cast<u16>(offset + block * kFrameBlocks);

        const std::size_t start = memory_.size();
        memory_.resize(start + block * kFrameBlocks, 0);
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
