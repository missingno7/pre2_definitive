#include "../gorilla_shown.hpp"
#include "game/tables/boss.hpp"
#include <definitive/composition.hpp>

#include <array>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {
using namespace pre2;
using boss_detail::GorillaPart;

using inspection::roles;

const tables::BossJoint& joint(u16 parent, u16 child) {
    for (const auto& candidate : tables::kBossJointTable)
        if (candidate.parent_frame == parent && candidate.child_frame == child)
            return candidate;
    throw std::runtime_error("authored gorilla frame pair has no joint");
}

bool validate_replacement_plan(const tables::BossOp& authored) {
    GameplayScene page{};
    auto add = [&](unsigned slot) {
        SceneSprite sprite{};
        sprite.slot = static_cast<u16>(slot);
        return page.sprites.push_back(sprite);
    };
    if (!add(kSlotCount - 1)) return false;
    for (unsigned slot = kBossPartSlots; slot-- > 0;) {
        if (!add(kSlotBossPart0 + slot)) return false;
    }
    if (!add(kSlotPlayer)) return false;
    const auto plan = inspection::shown_composite_plan(page, authored.slot_part);
    if (plan.status != def::CompositeStatus::ready || plan.first != 1) return false;
    for (std::size_t order = 0; order < page.sprites.size(); ++order) {
        const auto expected = order == 0 || order > kBossPartSlots ? def::CompositeDraw::original
            : order == 1 ? def::CompositeDraw::replacement : def::CompositeDraw::suppressed;
        if (plan.draw(order, true) != expected || plan.draw(order, false) != def::CompositeDraw::original)
            return false;
    }

    auto fallback = [&](def::CompositeStatus status) {
        const auto result = inspection::shown_composite_plan(page, authored.slot_part);
        if (result.status != status) return false;
        for (std::size_t order = 0; order < page.sprites.size() + page.dots.size(); ++order)
            if (result.draw(order, true) != def::CompositeDraw::original) return false;
        return true;
    };
    SceneDot particle{};
    particle.before_sprite = 3;
    if (!page.dots.push_back(particle) || !fallback(def::CompositeStatus::interleaved)) return false;
    page.dots.clear();
    std::swap(page.sprites[0], page.sprites[3]);
    if (!fallback(def::CompositeStatus::interleaved)) return false;
    std::swap(page.sprites[0], page.sprites[3]);
    page.sprites[3].slot = page.sprites[2].slot;
    if (!fallback(def::CompositeStatus::invalid)) return false;
    page.sprites[3].slot = kSlotPlayer;
    return fallback(def::CompositeStatus::incomplete);
}

bool validate_case(unsigned op, bool mirrored, bool lowered, std::ostream& manifest) {
    constexpr i16 origin_x = 1024;
    constexpr i16 origin_y = 768;
    const auto& authored = tables::kBossOpTable.at(op);
    if (!validate_replacement_plan(authored)) return false;
    std::array<def::CompositePart, kBossPoseCount> draws{};
    std::array<std::size_t, kBossPoseCount> expected{};
    for (std::size_t order = 0; order < draws.size(); ++order) {
        expected[order] = order;
        draws[order] = {authored.slot_part[draws.size() - 1 - order], order};
    }
    const std::array replacement{def::CompositeSlice{{op + 1, {32, 32}, {16, 24}}, expected}};
    const auto plan = def::plan_composite(draws.size(), draws, replacement);
    if (plan.status != def::CompositeStatus::ready || plan.runs.size() != 1 ||
        plan.runs.front().draws.count != 5) return false;
    draws.back().replaceable = false; // A clipped hardware mode requires the five source cels.
    if (def::plan_composite(draws.size(), draws, replacement).status != def::CompositeStatus::incompatible)
        return false;
    const auto normal = boss_detail::compute_gorilla_pose(static_cast<u8>(op), origin_x, origin_y,
                                                          mirrored, false);
    const auto pose = boss_detail::compute_gorilla_pose(static_cast<u8>(op), origin_x, origin_y,
                                                        mirrored, lowered);
    if (pose[static_cast<unsigned>(GorillaPart::Anchor)].x != origin_x ||
        pose[static_cast<unsigned>(GorillaPart::Anchor)].y != origin_y)
        return false;

    for (unsigned part = 0; part < kBossPoseCount; ++part) {
        const int expected_lowering = part == static_cast<unsigned>(GorillaPart::Body) ? 2 :
            part >= static_cast<unsigned>(GorillaPart::Head) ? 1 : 0;
        if (pose[part].x != normal[part].x ||
            pose[part].y != wrap16(normal[part].y + (lowered ? expected_lowering : 0)) ||
            pose[part].frame != normal[part].frame)
            return false;
        if (part != static_cast<unsigned>(GorillaPart::Anchor)) {
            const unsigned parent = part == static_cast<unsigned>(GorillaPart::Body)
                ? static_cast<unsigned>(GorillaPart::Anchor)
                : static_cast<unsigned>(GorillaPart::Body);
            const u16 parent_frame = mirrored ? mirror_flipped(pose[parent].frame) : pose[parent].frame;
            const u16 child_frame = mirrored ? mirror_flipped(pose[part].frame) : pose[part].frame;
            const auto& offset = joint(parent_frame, child_frame);
            const int dx = mirrored ? -offset.dx : offset.dx;
            if (pose[part].x != wrap16(normal[parent].x + dx) ||
                pose[part].y != wrap16(normal[parent].y + offset.dy +
                                       (lowered ? expected_lowering : 0)))
                return false;
        }
    }

    std::array<SceneSprite, kBossPartSlots> shown{};
    inspection::GorillaSlots slots{};
    for (unsigned n = 0; n < kBossPartSlots; ++n) {
        auto& sprite = shown[n];
        const auto& source = pose.at(authored.slot_part[n]);
        sprite.world_x = source.x;
        sprite.world_y = source.y;
        sprite.mirror = frame_mirrored(source.frame);
        sprite.frame = frame_number(source.frame);
        slots[n] = &sprite;
    }
    if (inspection::shown_roles(slots) != authored.slot_part) return false;
    ++shown[0].world_x;
    if (inspection::shown_roles(slots)) return false;
    slots[0] = nullptr;
    if (inspection::shown_roles(slots)) return false;

    std::array<def::PosePart, kBossPoseCount> parts{};
    // The production sprite pass runs slots 115 down through 0. Boss slots 107..103
    // therefore appear in the reverse of BossOp::slot_part painter-slot order.
    for (unsigned draw_order = 0; draw_order < kBossPoseCount; ++draw_order) {
        const unsigned slot_part = authored.slot_part[kBossPoseCount - 1 - draw_order];
        const auto semantic = static_cast<GorillaPart>(slot_part);
        const auto& source = pose[slot_part];
        const std::string_view parent = semantic == GorillaPart::Anchor ? std::string_view{} :
            semantic == GorillaPart::Body ? std::string_view{"anchor"} : std::string_view{"body"};
        parts[draw_order] = {roles[slot_part], parent, frame_number(source.frame),
                             wrap16(source.x - origin_x), wrap16(source.y - origin_y),
                             frame_mirrored(source.frame), false};
    }
    const std::string pose_key = "op" + (op < 10 ? std::string("0") : std::string()) + std::to_string(op);
    const std::string variant = std::string(mirrored ? "mirrored" : "original") + "." +
        (lowered ? "lowered" : "normal");
    def::write_pose(manifest, {"gorilla", pose_key, variant, parts});
    return true;
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 1 && (argc != 3 || std::string_view(argv[1]) != "--manifest"))
        throw std::runtime_error("Usage: pre2-gorilla-pose-test [--manifest path]");
    std::ofstream file;
    std::ostringstream checked;
    std::ostream* manifest = &checked;
    if (argc == 3) {
        file.open(argv[2], std::ios::binary);
        if (!file)
            throw std::runtime_error("Cannot create gorilla pose manifest");
        manifest = &file;
    }
    def::write_pose_header(*manifest);
    for (unsigned op = 0; op < tables::kBossOpTable.size(); ++op)
        for (bool mirrored : {false, true})
            for (bool lowered : {false, true})
                if (!validate_case(op, mirrored, lowered, *manifest))
                    throw std::runtime_error("Production gorilla pose failed cross-product validation at op " +
                                             std::to_string(op));

    if (tables::kBossOpTable[18].slot_part[4] != static_cast<unsigned>(GorillaPart::Anchor) ||
        tables::kBossOpTable[18].slot_part[3] != static_cast<unsigned>(GorillaPart::GuardArm) ||
        tables::kBossOpTable[17].slot_part[4] != static_cast<unsigned>(GorillaPart::GuardArm) ||
        tables::kBossOpTable[17].slot_part[3] != static_cast<unsigned>(GorillaPart::Anchor))
        throw std::runtime_error("op 18 part ordering changed without inspection update");
    if (argc == 3) {
        file.flush();
        if (!file)
            throw std::runtime_error("Could not write complete gorilla pose manifest");
    }
    std::cout << "Validated 76 gorilla table poses and atomic replacement coverage. Gameplay-observed op coverage is separate.\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
