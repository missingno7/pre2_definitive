#pragma once
#include "game/boss_internal.hpp"
#include "game/catalog_content.hpp"
#include "game/state.hpp"
#include "game/tables/boss.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>

namespace pre2::inspection {
// Keep script identity independent of the current pose. Different actions
// reuse the same frames, sometimes for several consecutive updates.
class GorillaCoverage {
    static constexpr auto& actions = content::gorilla_scripts;
    static constexpr auto& ops = tables::kBossAnimScripts;
    unsigned full_flash_{}, partial_flash_{}, hero_black_{}, hero_normal_{};

public:
    void record(const GameState& s, const GameplayScene& shown) {
        const auto& w = s.boss;
        if (s.live.boss.boss_state == assets::kBossInactive || w.boss_head_slot == kBossPartUnset)
            return;
        // A restart clears the slot pool while retaining the last workspace.
        if (std::ranges::all_of(s.slots.boss_parts, [](const auto& p) { return p.is_free(); }))
            return;
        // The published scene can still describe the
        // previous pose even after the simulation has consumed a flash request.
        if (shown.world_valid()) {
            unsigned flash = 0;
            for (const auto& sprite : shown.sprites) {
                if (sprite.margin_only)
                    continue;
                const auto phase = sprite.effect_phase();
                if (sprite.slot == kSlotPlayer && phase && phase->kind == def::EffectKind::Blink) {
                    hero_black_ += sprite.pass == def::SpriteEffect::Black;
                    hero_normal_ += sprite.pass == def::SpriteEffect::Normal;
                }
                if (sprite.slot >= kSlotBossPart0 && sprite.slot < kSlotBossPart0 + kBossPartSlots &&
                    phase && phase->kind == def::EffectKind::Hit)
                    flash |= 1u << (sprite.slot - kSlotBossPart0);
            }
            if (flash == (1u << kBossPartSlots) - 1)
                ++full_flash_;
            else if (flash)
                ++partial_flash_;
        }
        const auto op = unsigned(w.boss_op_byte & ~boss_detail::kLoweredPose);
        const auto& entry = tables::kBossOpTable.at(op);
        const bool lowered = (w.boss_op_byte & boss_detail::kLoweredPose) != 0;
        const auto& anchor = w.boss_pose.front();
        // Facing can change outside the active range without placing new parts.
        const bool mirrored = frame_mirrored(anchor.frame) != frame_mirrored(entry.frames.front());
        const auto expected = boss_detail::compute_gorilla_pose(static_cast<u8>(op), anchor.x, anchor.y,
                                                                mirrored, lowered);
        for (unsigned i = 0; i < kBossPartSlots; ++i) {
            const auto& slot = s.slots.boss_parts[i];
            const auto& part = expected.at(entry.slot_part[i]);
            if (slot.x != part.x || slot.y != part.y || slot.frame_number() != frame_number(part.frame) ||
                frame_mirrored(slot.frame) != frame_mirrored(part.frame))
                throw std::runtime_error("Unresolved gorilla placement at op " + std::to_string(op) +
                                         " slot " + std::to_string(kSlotBossPart0 + i));
        }
        const unsigned pos = unsigned(w.boss_anim_cursor.index) - 1;
        // A close initial spawn can wake the boss without selecting a script.
        // The cursor still advances. Keep those observations separate from named clips.
        if (w.fight.anim_latch == kNoBossAnim && pos < ops.size() && ops[pos] == w.boss_op_byte) return;
        const auto action = std::ranges::find(actions, w.fight.anim_latch, &content::GorillaScript::start);
        if (action == std::end(actions) || pos >= ops.size() || ops[pos] != w.boss_op_byte ||
            pos < action->start.index || (action + 1 != std::end(actions) && pos >= action[1].start.index))
            throw std::runtime_error("Unresolved gorilla animation cursor at level " +
                                     std::to_string(s.game.current_level) + ", latch " +
                                     std::to_string(w.fight.anim_latch.index) + ", step " +
                                     std::to_string(pos) + ", op " + std::to_string(w.boss_op_byte));
    }

    void write(const std::string& path, bool require_effects) const {
        std::printf("Shown-page observations during gorilla ticks: full flash %u, partial flash %u, "
                    "hero blink black %u, normal %u\n", full_flash_, partial_flash_, hero_black_, hero_normal_);
        if (require_effects && (!full_flash_ || !hero_black_ || !hero_normal_))
            throw std::runtime_error("Missing full boss flash or player blink coverage");
        std::ofstream out(path);
        if (!out)
            throw std::runtime_error("Cannot create gorilla coverage file");
        out << "full_flash\tpartial_flash\thero_blink_black\thero_blink_normal\n"
            << full_flash_ << '\t' << partial_flash_ << '\t' << hero_black_ << '\t' << hero_normal_ << '\n';
        unsigned pos = 0;
        for (auto action : actions) {
            if (pos != action.start.index)
                throw std::runtime_error("Unmapped gorilla script");
            while (pos < ops.size() && !(ops[pos] & boss_detail::kAnimJump)) ++pos;
            // All current scripts loop directly to their first op.
            if (pos >= ops.size() || int(pos) + int(ops[pos]) - 256 != action.start.index)
                throw std::runtime_error("Unknown gorilla script loop");
            ++pos;
        }
        if (pos != ops.size() || !out.flush())
            throw std::runtime_error("Incomplete gorilla coverage");
    }
};
} // namespace pre2::inspection
