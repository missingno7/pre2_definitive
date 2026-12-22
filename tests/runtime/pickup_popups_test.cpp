// Taking a pickup while all sixteen score-popup records are in use (no reference scenario fills
// them: sixteen popups within 44 frames).
//
// The popup is what retires most pickups (SpawnDebrisElement marks the source's owner record), so
// without a free record a score item gives its points and stays in the level. The skull and the
// grenade are retired by their own code first (cs:864F and cs:86B7 in the original): they go
// either way.
//
//   (a) every score item, skull and grenade of level 2 (index 1), popups free: gone when touched;
//   (b) popups all in use: the skull and the grenade are gone, the score items are still there,
//       and the items counted say that they were touched.
//
// Usage: pre2-pickup-popups-test [game-data-folder] (default: $PRE2_GAME_DATA). Exit 0 = pass,
// 1 = failure, 2 = no data.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

#include "assets/source.hpp"
#include "assets/store.hpp"
#include "core/logical_time.hpp"
#include "game/pickups.hpp"
#include "game/state.hpp"
#include "runtime/game.hpp"

namespace {

using namespace pre2;

constexpr u8 kLevel = 1;
constexpr int kLastTick = 12;
constexpr u16 kNonScoringFrame = 0xE2;   // the heart popup: no points

int failures = 0;
void check(bool ok, const char* what, unsigned k, unsigned type) {
    if (!ok && ++failures <= 20) std::printf("FAIL pickup %u (type %02Xh): %s\n", k, type, what);
}

struct Outcome {
    unsigned type = 0;
    bool there = false, touched = false, gone = false;
};

// A life that starts on pickup `k`: is it taken, and is it gone?
Outcome touch(const assets::AssetStore& store, unsigned k, bool popups_in_use) {
    Outcome o;
    int tick = 0;
    bool started = false;
    unsigned items = 0;
    Game* game = nullptr;
    Game::Options go;
    go.direct_start = Game::DirectStart{kLevel, false};
    go.observer = [&](const FlowEvent& e, const Game&) {
        if (e.kind == FlowEventKind::LevelStart) started = true;
        if (e.kind != FlowEventKind::TickBegin || !started) return;
        GameState& s = game->debug_state();
        const assets::Pickup& pickup = s.live.pickups[k];
        ++tick;
        if (tick == 1) {
            o.there = !pickup.is_unused();
            if (!o.there) return;
            o.type = static_cast<unsigned>(pickup.frame) - pickup::kTypeBase;
            items = s.game.item_total;
            s.game.lives = 9;
            s.level.checkpoint_x = pickup.x;
            s.level.checkpoint_y = pickup.y;
            s.per_life.outcome.respawn.start();
            return;
        }
        if (!o.there) return;
        if (popups_in_use)
            for (PopupSlot& p : s.slots.popups) {
                p.frame = kNonScoringFrame;
                p.life = 40;
            }
        // A score item is counted; the skull and the grenade shake the picture.
        o.touched = o.touched || s.game.item_total != items || (o.type >= pickup::kSkull && s.per_life.shake.magnitude != 0);
        o.gone = pickup.is_unused();
    };
    Game g(store, GameConfig{}, go);
    game = &g;
    while (tick < kLastTick && g.now() < LogicalDuration::from_ns(60'000'000'000LL)) {
        const Scheduler& sc = g.scheduler();
        const LogicalTime next = sc.next_timer_tick < sc.next_retrace ? sc.next_timer_tick : sc.next_retrace;
        g.advance(next - g.now());
        g.take_audio();
    }
    return o;
}

}  // namespace

int main(int argc, char** argv) {
    const char* env = std::getenv("PRE2_GAME_DATA");
    const std::string dir = argc > 1 ? argv[1] : env ? env : "";
    if (dir.empty() || !std::filesystem::exists(dir)) {
        std::printf("no game data (pass a folder or set PRE2_GAME_DATA)\n");
        return 2;
    }
    assets::FolderSource source(dir);
    assets::AssetStore store(source);
    unsigned scoring = 0, skulls = 0, grenades = 0;
    for (unsigned k = 0; k < assets::kPickupCount; ++k) {
        const Outcome free = touch(store, k, false);
        const bool scores = free.type > pickup::kLastGlider && free.type <= pickup::kLastTallyItem;
        const bool skull = free.type == pickup::kSkull, grenade = free.type == pickup::kGrenade;
        if (!free.there || !(scores || skull || grenade) || !free.touched) continue;
        check(free.gone, "(a) taken, popups free: gone", k, free.type);
        const Outcome full = touch(store, k, true);
        check(full.touched, "(b) popups in use: touched all the same", k, full.type);
        if (scores) check(!full.gone, "(b) popups in use: a score item stays", k, full.type);
        else check(full.gone, "(b) popups in use: a skull or a grenade is gone", k, full.type);
        scoring += scores, skulls += skull, grenades += grenade;
    }
    std::printf("%u score items, %u skulls, %u grenades\n", scoring, skulls, grenades);
    if (scoring == 0 || skulls == 0 || grenades == 0) {
        std::printf("FAIL not every kind was reached\n");
        return 1;
    }
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("pickup popup tests passed\n");
    return 0;
}
