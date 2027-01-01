#pragma once

#include "game/sprite_animation.hpp"
#include "game/tables/boss.hpp"
#include "game/tables/entities.hpp"

namespace pre2::content {

inline constexpr std::uint64_t player = 1ull << 40, gorilla = player + 1,
    tree = player + 2, minotaur = player + 3, creature = player + 4, sprite_role = player + 32;
inline constexpr std::uint32_t gorilla_root_slot = 0x23000;
inline constexpr std::uint32_t minotaur_slot = 0x24000;
inline constexpr std::string_view gorilla_roles[]{"anchor", "body", "head", "guard-arm", "strike-arm"};
inline constexpr std::string_view creatures[]{"dropper", "passive", "rope-bob", "rope-walker",
    "pendulum", "pouncer", "wanderer", "diver", "hopper", "patroller", "charger", "ambusher", "roller"};
static_assert(std::size(creatures) == std::size(tables::kCreatureHandlers));
inline constexpr std::string_view roles[]{"player-overlay", "player", "projectile", "dust", "creature",
    "debris", "pickup", "points", "platform", "leaf", "boss-part", "boss-gauge", "burst-pickup"};
inline constexpr std::string_view creature_states[]{"active", "committed", "dying", "waiting to spawn"};
inline constexpr std::string_view tree_states[]{"foliage", "branch B", "branch A", "defeated"};
constexpr std::uint64_t minotaur_look(u8 glyph) { return 1 + glyph; }

struct GorillaScript { BossAnimRef start; std::string_view name; };
inline constexpr GorillaScript gorilla_scripts[]{
    {tables::kBossAnimDormant, "dormant"}, {tables::kBossAnimWatch, "watch"},
    {tables::kBossAnimApproach, "approach"}, {tables::kBossAnimLeap, "leap"},
    {tables::kBossAnimFallStrong, "fall strong"}, {tables::kBossAnimFallWeak, "fall weak"},
    {tables::kBossAnimAttackFall, "attack falling"}, {tables::kBossAnimAttackMid, "attack mid-range"},
    {tables::kBossAnimAttackClose, "attack close"}, {tables::kBossAnimPound, "pound"},
    {tables::kBossAnimStagger, "stagger"}, {tables::kBossAnimDefeatRise, "defeat rise"},
};

inline std::span<const u8> gorilla_script(unsigned start) {
    const auto& script = tables::kBossAnimScripts;
    if (start >= script.size()) return {};
    const auto first = script.begin() + start;
    return {first, std::find_if(first, script.end(), [](u8 op) { return op >= 0x80; })};
}

constexpr std::uint64_t gorilla_script_key(unsigned start, bool mirror) { return 1 + start * 2 + mirror; }
constexpr std::uint64_t gorilla_facing_key(unsigned start) { return 512 + start; }
constexpr std::uint64_t gorilla_pose_key(unsigned op, bool mirror) { return 256 + op * 2 + mirror; }
constexpr std::uint64_t player_look(unsigned start, bool mirror) {
    return player_clip_key(static_cast<u8>(start)) | (std::uint64_t(mirror) << 16);
}
constexpr std::uint64_t player_facing_key(unsigned start) { return player_look(start, false) | (1ull << 17); }
inline constexpr std::uint64_t player_null_look = 1ull << 24;

} // namespace pre2::content
