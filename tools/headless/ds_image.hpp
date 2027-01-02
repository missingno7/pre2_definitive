// The reference's DATA segment, reconstructed from the typed GameState for the trace only.
//
// The trace format (verification/TRACE.md) names everything by the original label and record
// layout. This tool rebuilds the bytes of the traced regions from the native state: every
// labelled scalar, the 116 render slots, the per-life block, the pools, the live level block
// (815Eh..9202h; bytes the native game does not keep come from the level file's state block, which
// is what LoadLevel copied and nothing writes afterwards) and the boss / level-5 / level-9
// workspaces. Typed references become the original DS pointers. Nothing here is game logic: it is
// a byte view of the state at one instant.
#pragma once

#include <array>
#include <string>

#include "assets/level.hpp"
#include "core/int.hpp"
#include "game/rule_observation.hpp"
#include "game/state.hpp"

namespace pre2::headless {

struct DsImage {
    std::array<u8, 0x10000> b{};
    u8 r8(u16 a) const { return b[a]; }
    u16 r16(u16 a) const { return static_cast<u16>(b[a] | b[static_cast<u16>(a + 1)] << 8); }
    void w8(u16 a, u8 v) { b[a] = v; }
    void w16(u16 a, u16 v) {
        b[a] = static_cast<u8>(v);
        b[static_cast<u16>(a + 1)] = static_cast<u8>(v >> 8);
    }
};

// Region bases without a DATA label (RECORDS.INC; ref_dump.c).
inline constexpr u16 kEntityArena = 0x8489;
inline constexpr u16 kSpawnerArenaBytes = 0x0800;
inline constexpr u16 kCaveTriggers = 0x8367;
inline constexpr u16 kProxTriggers = 0x83F3;
inline constexpr u16 kSecretCells = 0x8C8D;
inline constexpr u16 kEffectSources = 0x8F1D;
inline constexpr u16 kTerrain = 0x9107;
inline constexpr u16 kFlies = 0x6EA9;
inline constexpr u16 kRenderSlots = 0x4F0A;
inline constexpr u16 kLevelBlock = 0x815E;   // .. 9202h
inline constexpr u16 kStateBlock = 0x7E5E;   // LoadLevel's copy target (13A5h bytes)

// The comparison remembers values written by DOS but unused by gameplay.
struct TraceHistory {
    u16 last_spawned_child = 0;
    u16 landing_flag = 0;
    u16 landing_depth = 0;
    u16 effect_origin_x = 0;
    u16 effect_origin_y = 0;
    u16 effect_frame = 0;
    u16 script_frame_flags = 0;
    u16 vertical_input_held = 0;
    u16 unused_countdown = 0;
    u16 state_frame_counter = 0;
    u16 bonus_complete = 0;
    u8 tree_branch_a_pose = 0;   // as the tick began: the pose its parts were placed from

    void observe(const RuleObservation& event, const GameState& state);
};

// `level` is the level whose files are loaded (GameState::level.loaded_level), or null before
// the first LoadLevel. `dots` is the chain-dot snapshot (or null): DebrisRecord as
// UpdateEffectParticles found it.
void build_ds_image(const GameState& s, const assets::LevelAssets* level, const TraceHistory& history, DsImage& out);

// A scenario poke (verification/README.md): writes `width` bytes of `value` at the label, through
// the typed field it maps to. Throws std::runtime_error for a label the tool cannot write.
// Returns the width used.
int poke_label(GameState& s, TraceHistory& history, const std::string& label, u32 value, int width);

}  // namespace pre2::headless
