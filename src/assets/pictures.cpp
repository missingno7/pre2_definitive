#include "assets/pictures.hpp"

#include <string>

#include "assets/error.hpp"
#include "assets/exe_tables.hpp"

namespace pre2::assets {

namespace {

void need(std::span<const u8> d, std::size_t n, const char* what) {
    if (d.size() < n) {
        throw AssetError(AssetError::Kind::Corrupt, what,
                         "decoded size " + std::to_string(d.size()) + " is shorter than " + std::to_string(n));
    }
}

IndexedImage planar(std::span<const u8> d, std::size_t plane_bytes, int width, int height) {
    IndexedImage img;
    img.width = width;
    img.height = height;
    img.pixels.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    const u8* planes[4] = {d.data(), d.data() + plane_bytes, d.data() + 2 * plane_bytes, d.data() + 3 * plane_bytes};
    planar_to_indexed(planes, width, height, width / 8, img.pixels.data());
    return img;
}

}  // namespace

Picture decode_planar_picture(std::span<const u8> d) {
    need(d, 32000, "planar picture");
    return Picture{planar(d, 8000, 320, 200), {}};
}

Picture decode_planar_picture_with_palette(std::span<const u8> d) {
    need(d, 32048, "planar picture with palette");
    return Picture{planar(d, 8000, 320, 200), palette_from_dac(d.subspan(32000, 48), 16)};
}

Picture decode_mode13_picture(std::span<const u8> d) {
    need(d, 768 + 64000, "mode 13h picture");
    Picture p;
    p.palette = palette_from_dac(d.first(768), 256);
    p.image.width = 320;
    p.image.height = 200;
    p.image.pixels.assign(d.begin() + 768, d.begin() + 768 + 64000);
    return p;
}

PresentScreen decode_present_screen(std::span<const u8> d) {
    need(d, 66304 + 29760, "PRESENT picture");
    PresentScreen s;
    s.picture = decode_mode13_picture(d.first(66304));
    s.logo.width = 320;
    s.logo.height = 93;
    s.logo.pixels.assign(d.begin() + 66304, d.begin() + 66304 + 29760);
    s.morph_palette = palette_from_dac(std::span<const u8>(exe::kPresentMorphPalette, 768), 256);
    return s;
}

Picture decode_world_map(std::span<const u8> d) {
    need(d, 64000, "world map");
    return Picture{planar(d, 16000, 640, 200), world_map_palette()};
}

Picture decode_intro_picture(std::span<const u8> h, std::span<const u8> i) {
    need(h, 66400, "LEVELH");
    need(i, 66400, "LEVELI");
    constexpr std::size_t kPlane = 33200;
    const u8* planes[4] = {h.data(), h.data() + kPlane, i.data(), i.data() + kPlane};
    Picture p;
    p.image.width = 640;
    p.image.height = 415;
    p.image.pixels.resize(640u * 415u);
    planar_to_indexed(planes, 640, 415, 80, p.image.pixels.data());
    p.palette.resize(16);
    for (u8 n = 0; n < 16; ++n) p.palette[n] = Rgb6{static_cast<u8>(4 * n), static_cast<u8>(4 * n), static_cast<u8>(4 * n)};
    return p;
}

Palette level_palette(int level) {
    if (level < 0 || level > 15) {
        throw AssetError(AssetError::Kind::Corrupt, "level palette", "level id out of range");
    }
    return palette_from_dac(std::span<const u8>(exe::kLevelPalettes + 48 * level, 48), 16);
}
Palette startup_palette() { return palette_from_dac(std::span<const u8>(exe::kStartupPalette, 48), 16); }
Palette game_over_palette() { return palette_from_dac(std::span<const u8>(exe::kGameOverPalette, 48), 16); }
Palette world_map_palette() { return palette_from_dac(std::span<const u8>(exe::kWorldMapPalette, 48), 16); }
Palette map_screen_palette() { return palette_from_dac(std::span<const u8>(exe::kMapScreenPalette, 48), 16); }
Palette fade_target_palette() { return palette_from_dac(std::span<const u8>(exe::kFadeTargetPalette, 48), 16); }

}  // namespace pre2::assets
