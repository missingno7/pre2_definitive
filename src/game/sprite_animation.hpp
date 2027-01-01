#pragma once

#include "game/records.hpp"
#include "game/tables/player.hpp"
#include <definitive/animation.hpp>
#include <span>
#include <string_view>

namespace pre2 {
struct PlayerClip {
    PlayerAnim action;
    std::string_view name;
};

inline constexpr std::array player_clips{
    PlayerClip{PlayerAnim::Run, "run"}, PlayerClip{PlayerAnim::Jump, "jump"},
    PlayerClip{PlayerAnim::Attack, "attack"}, PlayerClip{PlayerAnim::CrouchWalk, "crouch-walk"},
    PlayerClip{PlayerAnim::Crouch, "crouch"}, PlayerClip{PlayerAnim::JumpAttack, "jump-attack"},
    PlayerClip{PlayerAnim::CrouchAttack, "crouch-attack"}, PlayerClip{PlayerAnim::OutOfBreath, "out-of-breath"},
    PlayerClip{PlayerAnim::IdleFidget, "fidget"}, PlayerClip{PlayerAnim::Skid, "skid"},
    PlayerClip{PlayerAnim::LookAround, "look-around"},
    PlayerClip{glider_script(PlayerAnim::Run), "glider-run"},
};

inline constexpr std::span<const u16> player_clip_frames(u8 start) {
    const auto& script = tables::kPlayerAnimScripts;
    if (start >= script.size()) return {};
    const auto first = script.begin() + start;
    const auto end = std::find_if(first, script.end(), [](u16 word) { return static_cast<i16>(word) < 0; });
    return {first, end};
}

constexpr std::uint64_t player_clip_key(u8 start) { return (std::uint64_t{7} << 32) | start; }

inline std::optional<def::AnimationPhase> player_clip_phase(u8 start, u8 frame) {
    const auto frames = player_clip_frames(start);
    if (frame >= frames.size()) return {};
    return def::AnimationPhase{player_clip_key(start), (frame + 0.5) / double(frames.size()), 0, 0, def::Playback::Hold};
}
}
