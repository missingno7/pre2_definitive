#include <cstdio>
#include <memory>

#include "game/present.hpp"
#include "game/sim.hpp"
#include "game/tables/boss.hpp"
#include "game/tables/sprites.hpp"

int main() {
    using namespace pre2;
    auto state = std::make_unique<GameState>();
    auto output = std::make_unique<StepOutput>();
    GameConfig config;
    config.margin_sources = GameConfig::MarginSources::None;
    const SimAssets assets;
    Sim sim{*state, assets, config, *output};
    reset_render_slots(*state);
    auto& shot = state->slots.projectiles[0];
    auto& clock = state->per_life.clock.sprite_pass_counter;
    const auto& sprites = state->present.frame.sprites;
    constexpr u16 cel = 7;
    constexpr auto metrics = tables::kFrameMetrics[cel];
    const i16 left_edge = static_cast<i8>(metrics.hot_x) - metrics.width;
    shot.y = 48;
    shot.x = left_edge - 1;
    shot.blink = 5;
    set_slot_frame(sim, kSlotProjectile0, cel | kFrameViewEligible | kFrameFlash);
    advance_sprite_pass(sim);
    if (clock != 1 || shot.view_eligible() || !shot.flashing() || shot.blink != 4 || !sprites.empty()) {
        std::puts("A culled slot must age and keep its flash, even with eligibility previously set.");
        return 1;
    }

    shot.x = left_edge;   // right edge exactly zero still passes the original window check
    advance_sprite_pass(sim);
    if (clock != 2 || !shot.view_eligible() || shot.flashing() || shot.blink != 3 ||
        sprites.size() != 1 || sprites[0].pass != SpritePass::Black) {
        std::puts("The left boundary and black blink pass must accept the slot and consume its flash.");
        return 1;
    }

    shot.x = 80;
    advance_sprite_pass(sim);
    shot.request_flash();
    advance_sprite_pass(sim);
    if (clock != 4 || shot.blink != 1 || !shot.view_eligible() || shot.flashing() ||
        sprites.size() != 1 || sprites[0].pass != SpritePass::Flash) {
        std::puts("A flash is published on a normal blink phase while the countdown is still active.");
        return 1;
    }

    advance_sprite_pass(sim);
    if (shot.blink != 0 || !shot.view_eligible() || sprites.size() != 1 ||
        sprites[0].pass != SpritePass::Normal) {
        std::puts("A slot whose countdown reached zero must have its normal style.");
        return 1;
    }

    set_slot_frame(sim, kSlotProjectile0, kSlotFree);
    state->view.geo = view_geometry(kWideViewMaxWidth);
    state->camera.camera_col = 236;
    for (const auto& branch : {tables::kTreeBranchAPoseRowFF, tables::kTreeBranchAPoseRowFE}) {
        for (const auto& pose : branch) {
            const auto part = kSlotBossPart0;
            SlotHeader& slot = state->slots.header(part);
            slot.x = pose.x;
            slot.y = pose.y;
            slot.blink = 2;
            set_slot_frame(sim, part, pose.frame | kFrameViewEligible | kFrameFlash);
            advance_sprite_pass(sim);
            if (slot.view_eligible() || !slot.flashing() || slot.blink != 1 || !sprites.empty()) {
                std::puts("A wrapped tree branch stays outside the widest view and still ages.");
                return 1;
            }
        }
    }
}
