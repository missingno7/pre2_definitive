#pragma once
#include "game/boss_internal.hpp"
#include "game/tables/boss.hpp"
#include <definitive/composition.hpp>
#include <algorithm>
#include <array>
#include <optional>
#include <string_view>

namespace pre2::inspection {
using GorillaSlots = std::array<const SceneSprite*, kBossPartSlots>;
using GorillaRoles = std::array<u8, kBossPartSlots>;
inline constexpr std::array<std::string_view, kBossPoseCount> roles{
    "anchor", "body", "head", "guard_arm", "strike_arm"};

// Use the regular sprite pass in faithful.cpp. Margin sources have their
// own rear pass. Even a single dot can separate two draws in the regular pass.
inline def::CompositePlan shown_composite_plan(const GameplayScene& page, const GorillaRoles& mapping) {
    std::array<def::CompositePart, kBossPartSlots> parts{};
    std::size_t count = 0, order = 0;
    for (std::size_t i = 0; i < page.sprites.size(); ++i) {
        const auto& sprite = page.sprites[i];
        if (sprite.margin_only) continue;
        for (const auto& dot : page.dots)
            if (dot.before_sprite == i) ++order;
        if (sprite.slot >= kSlotBossPart0 && sprite.slot < kSlotBossPart0 + kBossPartSlots) {
            if (count == parts.size()) return {def::CompositeStatus::invalid};
            parts[count++] = {mapping[sprite.slot - kSlotBossPart0], order};
        }
        ++order;
    }
    return def::plan_composite(kBossPoseCount, std::span(parts).first(count));
}

// The published page can lag the boss workspace. Recover roles only if
// every matching placement agrees. Ops 6 and 15 share a pose, while op 18
// exchanges the draw slots of the anchor and guard arm.
inline std::optional<GorillaRoles> shown_roles(const GorillaSlots& slots) {
    if (std::ranges::find(slots, nullptr) != slots.end()) return {};
    std::optional<GorillaRoles> result;
    for (unsigned op = 0; op < tables::kBossOpTable.size(); ++op) {
        const auto& mapping = tables::kBossOpTable[op].slot_part;
        const auto anchor = std::ranges::find(mapping, static_cast<u8>(boss_detail::GorillaPart::Anchor));
        const auto& root = *slots.at(static_cast<std::size_t>(anchor - mapping.begin()));
        for (bool mirror : {false, true}) for (bool lowered : {false, true}) {
            const auto pose = boss_detail::compute_gorilla_pose(static_cast<u8>(op), root.world_x, root.world_y,
                                                               mirror, lowered);
            bool matches = true;
            for (unsigned n = 0; n < slots.size(); ++n) {
                const auto& part = pose.at(mapping[n]);
                const auto& sprite = *slots[n];
                if (sprite.world_x != part.x || sprite.world_y != part.y ||
                    sprite.mirror != frame_mirrored(part.frame) || sprite.frame != frame_number(part.frame)) {
                    matches = false;
                    break;
                }
            }
            if (!matches) continue;
            if (result && *result != mapping) return {};
            result = mapping;
        }
    }
    return result;
}
} // namespace pre2::inspection
