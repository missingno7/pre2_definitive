// The light on painted art. Original art is drawn in the live palette. Art with colours of its own
// was painted for the full light of its picture, and follows every other palette (a fade, the dark
// room) by the change of light between the two, so a pack needs no version for the dark.
#pragma once

#include <array>
#include <definitive/color_shift.hpp>
#include <span>

#include "game/scene.hpp"
#include "render/assets.hpp"

namespace pre2::render {

// What a piece of art replaces. The pieces of one kind have their original colours in common.
enum class ArtKind : u8 { Terrain, Sprite, Print };

class PaintedLight {
public:
    // `shown`: the 0xFFRRGGBB of the palette the picture is drawn in. Does nothing while neither
    // the palette nor the picture's own colours change.
    void update(const Scene& scene, const RenderAssets& assets, std::span<const u32, 256> shown);
    const def::ColorShift& operator[](ArtKind kind) const { return shift_[static_cast<std::size_t>(kind)]; }

private:
    static constexpr std::size_t kInks = 16;   // replaceable art uses colours 0..15
    // A sample of the original pixels of one kind, so that a colour counts as much as is seen of it.
    using Sample = std::array<u8, 256>;
    using Count = std::array<std::size_t, kInks>;
    static Sample sample(const Count& pixels);
    void look_at(const Scene& scene, const RenderAssets& assets);

    const void* ground_ = nullptr;   // the level or the world map that Terrain is a sample of
    bool looked_ = false;
    std::array<Sample, 3> samples_{};
    std::array<def::Color, kInks> full_{}, shown_{};
    std::array<def::ColorShift, 3> shift_{};
};

}  // namespace pre2::render
