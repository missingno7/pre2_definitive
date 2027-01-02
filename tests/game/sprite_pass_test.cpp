#include <cstdio>
#include <memory>

#include "game/effects.hpp"
#include "game/present.hpp"
#include "game/sim.hpp"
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

    // The empty entry that ends the sprite tables: in view, but of no size, so it touches nothing.
    set_slot_frame(sim, kSlotProjectile0, tables::kFrameCount);
    state->slots.player.x = shot.x + 1;
    state->slots.player.y = shot.y;
    set_slot_frame(sim, kSlotPlayer, 0);
    advance_sprite_pass(sim);
    if (!shot.view_eligible() || test_hitbox_overlap(sim, kSlotProjectile0, kSlotPlayer, Reach::Weapon)) {
        std::puts("A frame of no size is in view and touches nothing.");
        return 1;
    }
}
