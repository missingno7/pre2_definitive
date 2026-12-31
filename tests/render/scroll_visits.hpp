#pragma once

// Full visits captured from 30838a3 before changing either renderer.
// Every published picture contributes all RGB pixels and the wait kind.
#include "assets/store.hpp"
#include "core/keys.hpp"
#include "game/input.hpp"
#include "game/sim.hpp"
#include "render/screens.hpp"
#include "runtime/screens.hpp"

#include <span>
#include <array>
#include <cstdio>
#include <memory>
#include <vector>

namespace {

using namespace pre2;
using namespace pre2::screens_detail;

struct TimedKey {
    unsigned frame;
    Key key;
};

struct Visit {
    const char* name;
    MapScreenCallback callback;
    u8 cpu;
    std::span<const TimedKey> keys;
    bool map;
    unsigned pictures;
    u64 digest;
};

constexpr auto kModeKeys = std::to_array<TimedKey>({
    {4, Key::Left}, {129, Key::Up}, {264, Key::Right}, {389, Key::Down}, {505, Key::G}, {733, Key::Enter},
});
constexpr auto kModeFlatKeys = std::to_array<TimedKey>({{9, Key::Down}, {35, Key::Space}});
constexpr auto kCodeKeys = std::to_array<TimedKey>({
    {3, Key::G}, {8, Key::N0}, {12, Key::N1}, {16, Key::N2}, {20, Key::N3},
    {164, Key::N4}, {168, Key::N5}, {172, Key::N6}, {176, Key::N7},
    {320, Key::N8}, {324, Key::N9}, {328, Key::A}, {332, Key::B},
    {476, Key::C}, {480, Key::D}, {484, Key::E}, {488, Key::F},
    {632, Key::A}, {636, Key::N6}, {640, Key::N0}, {644, Key::N5},
});
constexpr auto kCodeSpace = std::to_array<TimedKey>({{10, Key::D}, {19, Key::Space}});
constexpr auto kCodeEnter = std::to_array<TimedKey>({{10, Key::F}, {20, Key::Enter}});
constexpr auto kSkipScroll = std::to_array<TimedKey>({{109, Key::Space}});
constexpr auto kSkipHold = std::to_array<TimedKey>({{649, Key::Enter}});

constexpr Visit kVisits[] = {
    {"mode", MapScreenCallback::ModeSelect, 3, kModeKeys, false, 821, 0x7f324431d749abd5ULL},
    {"mode without wave", MapScreenCallback::ModeSelect, 0, kModeFlatKeys, false, 123, 0xdab6880c551b98f1ULL},
    {"code accepted", MapScreenCallback::CodeEntry, 3, kCodeKeys, false, 733, 0x948268b5175760caULL},
    {"code cancelled with Space", MapScreenCallback::CodeEntry, 3, kCodeSpace, false, 107, 0xf562d6fb9d2f0ff3ULL},
    {"code cancelled with Enter", MapScreenCallback::CodeEntry, 3, kCodeEnter, false, 108, 0x5c4c3adc65efeabeULL},
    {"map", MapScreenCallback::ModeSelect, 3, {}, true, 790, 0x965aa9dcee9ba62dULL},
    {"map interrupted during scroll", MapScreenCallback::ModeSelect, 3, kSkipScroll, true, 198, 0x48e0725061cdf176ULL},
    {"map interrupted during hold", MapScreenCallback::ModeSelect, 3, kSkipHold, true, 737, 0x7d9c6847f2c91be5ULL},
};

bool compare_scroll_visit(const assets::GameAssets& assets, const Visit& visit) {
    auto state = std::make_unique<GameState>();
    auto output = std::make_unique<StepOutput>();
    GameConfig config;
    config.cpu_class = visit.cpu;
    config.sound = false;
    SimAssets sources{&assets};
    Sim sim{*state, sources, config, *output};
    state->game.current_level = 5;
    state->frontend.fade_entry_count = 160;
    render::RenderAssets art;
    art.game = &assets;
    auto picture = std::make_unique<render::IndexedFrame>();
    std::vector<u32> pixels;
    unsigned count = 0;
    bool classic_rules = true;
    u64 digest = 0xcbf29ce484222325ULL;
    auto hash_byte = [&](u8 byte) { digest = (digest ^ byte) * 0x100000001b3ULL; };
    auto capture = [&](Pace pace) {
        ++count;
        render::render_screen(output->scene, art, *picture);
        for (int row = 0; row < picture->height; ++row)
            for (int x = kClassicScrollWidth; x < picture->width; ++x)
                classic_rules &= picture->at(x, row) == 0;
        if (!visit.map && visit.callback == MapScreenCallback::ModeSelect && visit.cpu != 0) {
            // The tail of the same glyph is visible, clipped for one picture, then visible again.
            if (count == 49 || count == 51) classic_rules &= (picture->at(125, 123) & 12) == 12;
            if (count == 50) classic_rules &= (picture->at(125, 123) & 12) == 0;
            // At the crest the bottom sample differs from the repeating top row.
            if (count == 118) classic_rules &= picture->at(72, 0) == 1 && picture->at(72, 199) == 0;
        }
        pixels.resize(picture->pixels.size());
        render::to_xrgb(*picture, pixels);
        hash_byte(static_cast<u8>(pace));
        for (u32 pixel : pixels) {
            hash_byte(static_cast<u8>(pixel >> 16));
            hash_byte(static_cast<u8>(pixel >> 8));
            hash_byte(static_cast<u8>(pixel));
        }
    };

    reset_level_screen(sim);
    publish_screen(sim);
    capture(Pace::Retrace);
    if (visit.map) begin_show_world_map_scroll_in(sim);
    else begin_run_callback_map_screen(sim, visit.callback);
    for (unsigned frame = 0; frame < 1000; ++frame) {
        for (const TimedKey& key : visit.keys) {
            if (frame == key.frame) keyboard_byte(sim, static_cast<u8>(key.key));
            if (frame == key.frame + 1) keyboard_byte(sim, static_cast<u8>(key.key) | 0x80);
        }
        const u64 before = output->scene_serial;
        const Pace pace = visit.map ? step_show_world_map_scroll_in(sim) : step_run_callback_map_screen(sim);
        if (output->scene_serial != before) capture(pace);
        if (pace != Pace::Done) continue;
        reset_level_screen(sim);
        publish_screen(sim);
        capture(Pace::Done);
        break;
    }
    if (count != visit.pictures || digest != visit.digest)
        std::printf("%s: %u pictures, 0x%016llx (expected %u, 0x%016llx)\n", visit.name, count,
                    static_cast<unsigned long long>(digest), visit.pictures, static_cast<unsigned long long>(visit.digest));
    if (!classic_rules) std::printf("%s: classic border, glyph clipping or crest row changed\n", visit.name);
    return classic_rules && count == visit.pictures && digest == visit.digest;
}

}  // namespace


