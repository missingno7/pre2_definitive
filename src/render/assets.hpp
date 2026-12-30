// The immutable asset bundle the renderer draws from.
#pragma once

#include <cstddef>
#include <vector>

#include "assets/level.hpp"
#include "assets/sprites.hpp"
#include "assets/store.hpp"
#include "core/int.hpp"

namespace pre2::render {

// The sprite sheet as the blitter reads it: LoadSpriteSheet's expanded frames (block 0 = the OR
// of the four planes, blocks 1..4 = the planes, rows of ceil(width / 8) bytes) laid out one after
// the other, addressed per frame by BuildFrameOffsets' segment:offset with 16-bit offsets.
// The blitter's unchecked source arithmetic (clipped flash passes, mirrored clipped rows, the
// HUD sprite glyphs) reads past a frame into its neighbours inside that 64 KiB window, so the
// renderer reads every sprite byte through byte(frame, offset). Bytes beyond the expanded sheet
// (other memory in the original) read as 0.
class SpriteSource {
public:
    SpriteSource() = default;
    explicit SpriteSource(const assets::SpriteSheet& sheet);

    std::size_t frame_count() const { return frames_.size(); }
    int width(std::size_t frame) const { return frames_[frame].width; }
    int height(std::size_t frame) const { return frames_[frame].height; }
    int row_bytes(std::size_t frame) const { return (frames_[frame].width + 7) / 8; }

    bool linear(std::size_t frame) const { return frames_[frame].linear; }

    // The byte at `offset` (wrapping at 64 KiB) of the frame's source window.
    u8 byte(std::size_t frame, u16 offset) const {
        const Placement& p = frames_[frame];
        const std::size_t at = p.window + static_cast<u16>(p.offset + offset);
        return at < memory_.size() ? memory_[at] : 0;
    }

private:
    struct Placement {
        std::size_t window = 0;   // linear address of the frame's segment (relative to the sheet)
        u16 offset = 0;           // FrameDataOffsets entry
        u8 width = 0, height = 0;
        bool linear = false;  // The byte blitter reads only the original pixels of this frame.
    };
    std::vector<u8> memory_;
    std::vector<Placement> frames_;
};

// What render_faithful needs, resolved by the caller from Scene::level_epoch / Scene::level.
// All referenced objects must outlive the call; none is modified.
struct RenderAssets {
    const assets::GameAssets* game = nullptr;     // font (HUD art), FRONT.SQZ
    const assets::LevelAssets* level = nullptr;   // tiles, classes, animation, backdrop, tile flags
    const SpriteSource* sprites = nullptr;        // built once from game->sprites
};

}  // namespace pre2::render
