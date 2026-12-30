#pragma once
#include "game/boss_internal.hpp"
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
    struct Action {
        BossAnimRef script;
        const char* name;
    };
    static constexpr Action actions[]{
        {tables::kBossAnimDormant, "dormant"}, {tables::kBossAnimWatch, "watch"},
        {tables::kBossAnimApproach, "approach"}, {tables::kBossAnimLeap, "leap"},
        {tables::kBossAnimFallStrong, "fall_strong"}, {tables::kBossAnimFallWeak, "fall_weak"},
        {tables::kBossAnimAttackFall, "attack_fall"}, {tables::kBossAnimAttackMid, "attack_mid"},
        {tables::kBossAnimAttackClose, "attack_close"}, {tables::kBossAnimPound, "pound"},
        {tables::kBossAnimStagger, "stagger"}, {tables::kBossAnimDefeatRise, "defeat_rise"}};
    static constexpr auto& ops = tables::kBossAnimScripts;
    std::array<std::array<unsigned, 2>, ops.size()> samples_{};
    decltype(samples_) unlatched_{};
    unsigned full_flash_{}, partial_flash_{}, hero_black_{}, hero_normal_{};

public:
    void record(const GameState& s) {
        const auto& w = s.boss;
        if (s.live.boss.boss_state == assets::kBossInactive || w.boss_head_slot == kBossPartUnset)
            return;
        // A restart clears the slot pool while retaining the last workspace.
        if (std::ranges::all_of(s.slots.boss_parts, [](const auto& p) { return p.is_free(); }))
            return;
        // Inspect the shown page separately. Its slots can still describe the
        // previous pose even after the simulation has consumed a flash request.
        const auto& shown = s.present.images[s.present.composing ^ 1u].game;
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
        if (w.fight.anim_latch == kNoBossAnim && pos < ops.size() && ops[pos] == w.boss_op_byte) {
            ++unlatched_[pos][mirrored];
            return;
        }
        const auto action = std::ranges::find(actions, w.fight.anim_latch, &Action::script);
        if (action == std::end(actions) || pos >= ops.size() || ops[pos] != w.boss_op_byte ||
            pos < action->script.index || (action + 1 != std::end(actions) && pos >= action[1].script.index))
            throw std::runtime_error("Unresolved gorilla animation cursor at level " +
                                     std::to_string(s.game.current_level) + ", latch " +
                                     std::to_string(w.fight.anim_latch.index) + ", step " +
                                     std::to_string(pos) + ", op " + std::to_string(w.boss_op_byte));
        ++samples_[pos][mirrored];
    }

    void write(const std::string& path, bool require_effects) const {
        std::printf("Shown-page observations during gorilla ticks: full flash %u, partial flash %u, "
                    "hero blink black %u, normal %u\n", full_flash_, partial_flash_, hero_black_, hero_normal_);
        if (require_effects && (!full_flash_ || !hero_black_ || !hero_normal_))
            throw std::runtime_error("Missing full boss flash or player blink coverage");
        std::ofstream out(path);
        if (!out)
            throw std::runtime_error("Cannot create gorilla coverage file");
        out << "object\tclip\tstep\tpose\tvariant\tobserved_ticks\n";
        auto row = [&](const char* clip, unsigned step, unsigned index, bool mirrored, unsigned count) {
            const auto op = unsigned(ops[index] & ~boss_detail::kLoweredPose);
            const bool lowered = (ops[index] & boss_detail::kLoweredPose) != 0;
            out << "gorilla\t" << clip << '\t' << step << "\top" << (op < 10 ? "0" : "") << op
                << '\t' << (mirrored ? "mirrored" : "original") << (lowered ? ".lowered" : ".normal")
                << '\t' << count << '\n';
        };
        unsigned pos = 0;
        for (auto action : actions) {
            if (pos != action.script.index)
                throw std::runtime_error("Unmapped gorilla script");
            for (; pos < ops.size() && !(ops[pos] & boss_detail::kAnimJump); ++pos)
                for (bool mirrored : {false, true})
                    row(action.name, pos - action.script.index, pos, mirrored, samples_[pos][mirrored]);
            // All current scripts loop directly to their first op.
            if (pos >= ops.size() || int(pos) + int(ops[pos]) - 256 != action.script.index)
                throw std::runtime_error("Unknown gorilla script loop");
            ++pos;
        }
        for (unsigned index = 0; index < ops.size(); ++index)
            for (bool mirrored : {false, true})
                if (const auto count = unlatched_[index][mirrored])
                    row("unlatched", index, index, mirrored, count);
        if (pos != ops.size() || !out.flush())
            throw std::runtime_error("Incomplete gorilla coverage");
    }
};
} // namespace pre2::inspection
