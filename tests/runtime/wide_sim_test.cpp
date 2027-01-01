// The TRUE WIDESCREEN SIMULATION (docs/WIDESCREEN_SIMULATION.md "Verification"): ports of
// pre2_recon tools/nativetest.py's wide_sim, wide_pools, wide_geometry and wide_regions suites on
// the typed simulation, and progression runs (level finish, death and respawn, game over, the
// boss arenas, the level-9 sequence, the ending) at a wide width.
//
// Usage: pre2-wide-sim-test DATA sim WIDTH | pools | geometry | regions | progression WIDTH
// Exit 0 = pass, 1 = a check failed, 2 = usage / no data.
#include <algorithm>
#include <array>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "assets/source.hpp"
#include "assets/store.hpp"
#include "core/keys.hpp"
#include "core/trap.hpp"
#include "game/effects.hpp"
#include "game/effects_internal.hpp"
#include "game/objects.hpp"
#include "game/objects_internal.hpp"
#include "game/pools.hpp"
#include "game/present.hpp"
#include "game/present_internal.hpp"
#include "game/tables/sprites.hpp"
#include "game/view.hpp"
#include "runtime/game.hpp"

namespace {

using namespace pre2;

int g_failures = 0;

void fail(const char* fmt, ...) {
    ++g_failures;
    std::va_list ap;
    va_start(ap, fmt);
    std::fputs("FAIL: ", stdout);
    std::vprintf(fmt, ap);
    std::fputs("\n", stdout);
    va_end(ap);
}

void check(bool ok, const char* fmt, ...) {
    if (ok) return;
    ++g_failures;
    std::va_list ap;
    va_start(ap, fmt);
    std::fputs("FAIL: ", stdout);
    std::vprintf(fmt, ap);
    std::fputs("\n", stdout);
    va_end(ap);
}

constexpr u8 kKeyRight = 0x4D, kKeyUp = 0x48, kKeyDown = 0x50, kKeyFire = 0x39, kKeyF1 = 0x3B;
constexpr std::array<const char*, kPoolKindCount> kPoolNames = {"children", "bursts", "source projections", "debris sprites",
                                                                 "point effects", "terrain"};

struct Fnv {
    u64 h = 1469598103934665603ULL;
    template <class T>
    void put(const T& v) {
        const auto* p = reinterpret_cast<const u8*>(&v);
        for (std::size_t i = 0; i < sizeof v; ++i) h = (h ^ p[i]) * 1099511628211ULL;
    }
};

// ---- one scripted run ------------------------------------------------------------------------------

struct Poke {
    int seg = 0;
    int tick = 0;
    std::function<void(GameState&)> apply;
};

struct RunSpec {
    std::string name;
    std::optional<Game::DirectStart> start;
    u16 width = kClassicViewWidth;
    int max_ticks = 600;      // TickBegin events in all
    int max_segments = 1;     // stop at the first tick of segment max_segments
    bool play = true;         // right always, up 0-3 of every 24 ticks, fire 8-9 of every 16
    std::vector<Poke> pokes;
    std::vector<std::pair<int, int>> f1;   // (segment, tick) F1 taps
    int down_from = -1;                    // hold Down (crouch) from this tick of segment 0
    bool keep_lives = false;               // Lives back to 9 whenever they drop below 3 (no game over)
    bool tap_return = false;               // RETURN taps at button waits
    bool stop_at_front_end = false;        // stop at the first front-end entry
    double max_seconds = 900;
    // Called at every TickBegin after the pokes (the run's own observations).
    std::function<void(const GameState&, int seg, int tick)> on_tick;
};

struct RunResult {
    u64 hash = 0;
    bool trapped = false;
    std::string trap;
    int ticks = 0;
    int wide_ticks = 0;
    int segments = 0;
    int respawns = 0;
    int front_ends = 0;
    int publications = 0;
    int wide_publications = 0;
    std::vector<u8> levels;            // the level of every LevelStart
    std::array<u16, kPoolKindCount> highwater{};
};

// The per-picture checks: identities unique, every regular sprite inside the view.
void check_publication(const RunSpec& spec, const Scene& sc, int tick) {
    if (sc.kind != SceneKind::Gameplay || !sc.game.world_valid()) return;
    const GameplayScene& g = sc.game;
    if (g.view_width > kClassicViewWidth && g.view_width != spec.width)
        fail("%s tick %d: published view width %u, latched %u", spec.name.c_str(), tick, g.view_width, spec.width);
    std::set<u32> ids;
    for (const SceneSprite& sp : g.sprites) {
        if (sp.margin_only) continue;
        if (!ids.insert(sp.id).second) fail("%s tick %d: duplicate sprite id %08X (slot %u)", spec.name.c_str(), tick, sp.id, sp.slot);
        if (sp.screen_space || sp.frame >= tables::kFrameMetrics.size()) continue;
        const tables::FrameMetrics& m = tables::kFrameMetrics[sp.frame];
        const int vw = std::max<int>(g.view_width, kViewWidth);
        if (!(sp.screen_x < vw && sp.screen_x + m.width >= 0 && sp.screen_y < kViewHeight && sp.screen_y + m.height > 0))
            fail("%s tick %d: sprite slot %u frame %u at %d,%d outside the %d-wide view", spec.name.c_str(), tick, sp.slot, sp.frame,
                 sp.screen_x, sp.screen_y, vw);
    }
}

// The per-tick checks of the variant: latched width, camera inside the region, player sane, pools.
void check_tick(const RunSpec& spec, const GameState& s, int seg, int tick) {
    const ViewState& v = s.view;
    if (!v.variant) return;
    const char* n = spec.name.c_str();
    check(v.latched_width == spec.width, "%s %d:%d: latched %u, requested %u", n, seg, tick, v.latched_width, spec.width);
    check(s.input_log.demo_playback == 0, "%s %d:%d: variant during a demo", n, seg, tick);
    const unsigned left = static_cast<unsigned>(s.camera.camera_col) * 16u;
    check(s.camera.camera_col >= v.camera_min_col && s.camera.camera_col <= v.camera_max_col, "%s %d:%d: camera column %u outside %u..%u",
          n, seg, tick, s.camera.camera_col, v.camera_min_col, v.camera_max_col);
    check(left + v.geo.width_px <= v.logical_right_px, "%s %d:%d: view %u..%u beyond the world edge %u", n, seg, tick, left,
          left + v.geo.width_px, v.logical_right_px);
    check(left + v.geo.width_px <= 256u * 16u, "%s %d:%d: view beyond the map", n, seg, tick);
    const i16 px = static_cast<i16>(s.slots.player.x);
    check(px >= 0 && px < static_cast<i16>(v.logical_right_px), "%s %d:%d: player X %d outside 0..%u", n, seg, tick, px, v.logical_right_px);
    for (unsigned k = 0; k < kPoolKindCount; ++k) {
        const auto kind = static_cast<PoolKind>(k);
        check(pool_count(s, kind) <= pool_max_count(kind) && v.pool_highwater[k] <= pool_count(s, kind),
              "%s %d:%d: pool %s high-water %u, count %u, max %u", n, seg, tick, kPoolNames[k], v.pool_highwater[k], pool_count(s, kind),
              pool_max_count(kind));
    }
}

class Runner {
public:
    Runner(const assets::AssetStore& store, const RunSpec& spec) : store_(store), spec_(spec) {}

    RunResult run() {
        Game::Options go;
        go.check_slot_identities = true;
        go.direct_start = spec_.start;
        go.collect_scenes = true;
        go.wide_simulation_width = spec_.width;
        go.observer = [this](const FlowEvent& e, const Game&) { on_event(e); };
        try {
            game_ = std::make_unique<Game>(store_, GameConfig{}, std::move(go));
            const LogicalDuration step = LogicalDuration::from_ns(5'000'000);
            const auto limit = static_cast<std::int64_t>(spec_.max_seconds * 1e9);
            std::int64_t last_return = 0;
            bool return_down = false;
            while (!done_ && game_->now().to_ns() < limit) {
                // Button waits (pictures, the front end): RETURN taps once no tick ran for 0.5 s,
                // as the headless driver's after-front-end assist (docs/VERIFICATION.md).
                const std::int64_t now = game_->now().to_ns();
                if (spec_.tap_return) {
                    if (return_down) {
                        game_->key_event(Key::Enter, false);
                        return_down = false;
                    } else if (now - std::max(last_tick_ns_, last_return) > 500'000'000) {
                        game_->key_event(Key::Enter, true);
                        return_down = true;
                        last_return = now;
                    }
                }
                game_->advance(step);
                for (const ScenePublication& p : game_->take_scenes()) {
                    ++r_.publications;
                    if (p.scene.kind == SceneKind::Gameplay && p.scene.game.view_width > kClassicViewWidth) ++r_.wide_publications;
                    check_publication(spec_, p.scene, r_.ticks);
                    for (const SceneSprite& sp : p.scene.game.sprites) {
                        h_.put(sp.id);
                        h_.put(sp.screen_x);
                        h_.put(sp.screen_y);
                        h_.put(sp.frame);
                    }
                }
            }
        } catch (const UnreachableQuirk& q) {
            r_.trapped = true;
            r_.trap = q.what();
            fail("%s: TRAP at %d:%d: %s", spec_.name.c_str(), seg_, tick_, q.what());
        }
        r_.hash = h_.h;
        r_.segments = seg_ + 1;
        return r_;
    }

private:
    void on_event(const FlowEvent& e) {
        if (done_) return;
        const GameState& s = game_->state();
        for (unsigned k = 0; k < kPoolKindCount; ++k) r_.highwater[k] = std::max(r_.highwater[k], s.view.pool_highwater[k]);
        switch (e.kind) {
        case FlowEventKind::LevelStart:
            if (started_) {
                ++seg_;
                tick_ = 0;
            }
            started_ = true;
            latch_pending_ = true;
            r_.levels.push_back(s.game.current_level);
            break;
        case FlowEventKind::Respawn: ++r_.respawns; break;
        case FlowEventKind::FrontEndEntry:
            ++r_.front_ends;
            if (spec_.stop_at_front_end) done_ = true;
            break;
        case FlowEventKind::TickBegin: tick_begin(); break;
        default: break;
        }
    }

    void tick_begin() {
        GameState& s = game_->debug_state();
        last_tick_ns_ = game_->now().to_ns();
        if (seg_ >= spec_.max_segments || r_.ticks >= spec_.max_ticks) {
            done_ = true;
            return;
        }
        if (latch_pending_) {
            latch_pending_ = false;
            const bool want = spec_.width > kClassicViewWidth && s.input_log.demo_playback == 0;
            check(s.view.variant == want && s.view.latched_width == spec_.width, "%s seg %d: latched %u variant %d, requested %u",
                  spec_.name.c_str(), seg_, s.view.latched_width, s.view.variant ? 1 : 0, spec_.width);
        }
        for (const Poke& p : spec_.pokes)
            if (p.seg == seg_ && p.tick == tick_) p.apply(s);
        if (spec_.keep_lives && s.game.lives < 3) s.game.lives = 9;
        std::array<bool, 128> want{};
        if (spec_.play) {
            want[kKeyRight] = true;
            want[kKeyUp] = tick_ % 24 <= 3;
            want[kKeyFire] = tick_ % 16 >= 8 && tick_ % 16 <= 9;
        }
        for (const auto& [sg, tk] : spec_.f1)
            if (sg == seg_ && tk == tick_) want[kKeyF1] = true;
        if (spec_.down_from >= 0 && seg_ == 0 && tick_ >= spec_.down_from) want[kKeyDown] = true;
        for (const u8 c : {kKeyRight, kKeyUp, kKeyDown, kKeyFire, kKeyF1})
            if (!want[c] && game_->state().input.key_down_table[c]) game_->debug_keyboard_byte(static_cast<u8>(c | 0x80));
        for (const u8 c : {kKeyRight, kKeyUp, kKeyDown, kKeyFire, kKeyF1})
            if (want[c] && !game_->state().input.key_down_table[c]) game_->debug_keyboard_byte(c);
        const GameState& cs = game_->state();
        check_tick(spec_, cs, seg_, tick_);
        if (cs.view.variant) ++r_.wide_ticks;
        if (spec_.on_tick) spec_.on_tick(cs, seg_, tick_);
        h_.put(cs.slots.player.x);
        h_.put(cs.slots.player.y);
        h_.put(cs.camera.camera_col);
        h_.put(cs.camera.camera_row);
        h_.put(cs.rng.random_seed);
        h_.put(static_cast<u16>(cs.game.score));
        h_.put(cs.game.lives);
        h_.put(cs.game.current_level);
        h_.put(cs.view.pool_count);
        ++tick_;
        ++r_.ticks;
    }

    const assets::AssetStore& store_;
    const RunSpec& spec_;
    std::unique_ptr<Game> game_;
    RunResult r_;
    Fnv h_;
    int seg_ = 0, tick_ = 0;
    std::int64_t last_tick_ns_ = 0;
    bool started_ = false, latch_pending_ = false, done_ = false;
};

RunResult run_spec(const assets::AssetStore& store, const RunSpec& spec) { return Runner(store, spec).run(); }

void merge_highwater(std::array<u16, kPoolKindCount>& into, const RunResult& r) {
    for (unsigned k = 0; k < kPoolKindCount; ++k) into[k] = std::max(into[k], r.highwater[k]);
}

void print_highwater(const char* what, const std::array<u16, kPoolKindCount>& hw) {
    std::printf("%s pool high-water:", what);
    for (unsigned k = 0; k < kPoolKindCount; ++k)
        std::printf(" %s %u/%u%s", kPoolNames[k], hw[k], pool_max_count(static_cast<PoolKind>(k)), k + 1 < kPoolKindCount ? "," : "\n");
}

// ---- wide_sim ------------------------------------------------------------------------------------

int suite_sim(const assets::AssetStore& store, u16 width) {
    std::array<u16, kPoolKindCount> hw{};
    for (u8 level = 0; level < kLevelCount; ++level) {
        for (const bool expert : {false, true}) {
            RunSpec spec;
            char name[64];
            std::snprintf(name, sizeof name, "wide_sim L%u%s@%u", level, expert ? "x" : "", width);
            spec.name = name;
            spec.start = Game::DirectStart{level, expert};
            spec.width = width;
            spec.max_ticks = 3000;
            spec.max_segments = 99;
            spec.keep_lives = true;
            const RunResult a = run_spec(store, spec);
            const RunResult b = run_spec(store, spec);
            check(a.hash == b.hash, "%s: two runs differ (%016llx / %016llx)", name, static_cast<unsigned long long>(a.hash),
                  static_cast<unsigned long long>(b.hash));
            if (!expert && (level == 8 || level == 9)) {
                // Beginner mode ends before levels 8 and 9: LevelRestart shows the CASTLE picture
                // and waits for a key (runtime/screens.hpp). No level, so no widescreen.
                check(a.wide_ticks == 0 && a.wide_publications == 0, "%s: widescreen without a level", name);
                std::printf("%s: beginner mode ends here (CASTLE picture), %d pictures, none wide\n", name, a.publications);
                continue;
            }
            // Levels 5, 9 and 14 keep a 320 aperture in the variant (c/view.c pre2_view_region_policy).
            const bool fixed = level == 5 || level == 9 || level == 14;
            check(a.wide_ticks > 0, "%s: the widescreen simulation never ran", name);
            check(fixed ? a.wide_publications == 0 : a.wide_publications > 0, "%s: %d wide pictures (fixed aperture %d)", name,
                  a.wide_publications, fixed ? 1 : 0);
            merge_highwater(hw, a);
            std::printf("%s: %d ticks (%d wide), %d pictures (%d wide), segments %d, hash %016llx\n", name, a.ticks, a.wide_ticks,
                        a.publications, a.wide_publications, a.segments, static_cast<unsigned long long>(a.hash));
        }
    }
    print_highwater("wide_sim", hw);
    return 0;
}

// ---- wide_pools ----------------------------------------------------------------------------------

struct Fixture {
    std::vector<assets::LevelAssets> levels;
    SimAssets sa;
    GameConfig cfg;
    std::unique_ptr<GameState> st;
    std::unique_ptr<StepOutput> out;
    SlotIdentityCheck slot_identity_check;

    Fixture(const assets::AssetStore& store, const GameState& from) {
        levels.reserve(kLevelCount);
        for (unsigned i = 0; i < kLevelCount; ++i) levels.push_back(store.load_level(static_cast<int>(i)));
        sa.game = &store.assets();
        for (unsigned i = 0; i < kLevelCount; ++i) sa.levels[i] = &levels[i];
        st = std::make_unique<GameState>(from);
        out = std::make_unique<StepOutput>();
    }
    Sim sim() { return Sim{*st, sa, cfg, *out, &slot_identity_check}; }
};

// A running game at `width`, 100 gameplay ticks into level 0.
std::unique_ptr<GameState> running_state(const assets::AssetStore& store, u16 width) {
    Game::Options go;
    go.check_slot_identities = true;
    go.direct_start = Game::DirectStart{0, false};
    go.wide_simulation_width = width;
    bool started = false;
    int ticks = 0;
    go.observer = [&](const FlowEvent& e, const Game&) {
        if (e.kind == FlowEventKind::LevelStart) started = true;
        if (e.kind == FlowEventKind::TickBegin && started) ++ticks;
    };
    Game game(store, GameConfig{}, std::move(go));
    while (ticks < 100) game.advance(LogicalDuration::from_ns(5'000'000));
    return std::make_unique<GameState>(game.state());
}

unsigned occupied_creatures(GameState& s) {
    unsigned n = 0;
    for (unsigned c = 0; c < pool_count(s, PoolKind::Creature); ++c) n += !creature_at(s, c).is_free();
    return n;
}

void pools_case(const assets::AssetStore& store, u16 width) {
    const bool wide = width > kClassicViewWidth;
    const char* tag = wide ? "wide" : "classic";
    const auto start = running_state(store, width);
    Fixture fx(store, *start);
    Sim g = fx.sim();
    GameState& s = *fx.st;
    check(s.view.variant == wide, "%s: variant %d", tag, s.view.variant ? 1 : 0);
    auto expect_count = [&](PoolKind k, unsigned n, const char* when) {
        check(pool_count(s, k) == n, "%s %s: pool %s count %u, expected %u", tag, when, kPoolNames[static_cast<unsigned>(k)], pool_count(s, k), n);
    };

    // Render order: a bijection onto the slot numbers.
    std::set<unsigned> slots;
    for (unsigned n = 0; n < render_count(s); ++n) slots.insert(render_slot(s, n));
    check(slots.size() == render_count(s), "%s: render order repeats a slot", tag);

    // Children: the lowest free record until the pool is exhausted (growth in the variant).
    unsigned got = 0;
    for (int i = 0; i < 300; ++i) {
        const std::optional<unsigned> c = objects_detail::alloc_creature(g);
        if (!c) break;
        CreatureSlot& ch = creature_at(s, *c);
        ch.frame = 0x10;
        ch.x = s.slots.player.x;
        ch.y = s.slots.player.y;
        ++got;
    }
    expect_count(PoolKind::Creature, wide ? kWideCreatureMax : kCreatureSlots, "children full");
    check(occupied_creatures(s) == (wide ? kWideCreatureMax : kCreatureSlots), "%s: %u children occupied", tag, occupied_creatures(s));

    // Particles: a burst of count 0 takes every free record (growing to the maximum).
    const Burst bones{s.slots.player.x, s.slots.player.y, kFrameViewEligible | kBonesFrame};
    spawn_effect_burst(g, bones, 0x30, -0x80, 0);
    expect_count(PoolKind::Particle, wide ? kWideParticleMax : kParticleSlots, "bursts full");
    unsigned busy = 0;
    for (unsigned n = 0; n < pool_count(s, PoolKind::Particle); ++n) busy += !particle_at(s, n).is_free();
    check(busy == pool_count(s, PoolKind::Particle), "%s: %u of the particles taken", tag, busy);
    check(spawn_effect_burst(g, bones, 0x30, -0x80, 5) == 0, "%s: a burst into an exhausted pool placed particles", tag);
    spawn_drifting_rock(g);

    // Only a pickup projection retires a level pickup when a pop-up is allocated.
    assets::Pickup& pickup = s.live.pickups[0];
    pickup.frame = kBonesFrame;
    const unsigned particle = wide ? kParticleSlots : 0;
    check(spawn_score_popup(g, kBonesFrame, particle_slot_number(particle)).has_value() && !pickup.is_unused(),
          "%s: a particle pop-up leaves the level pickup alone", tag);
    const unsigned projection = wide ? kDrawListSlots : 0;
    PoolSlot& projected = draw_list_at(s, projection);
    projected.frame = pickup.frame;
    projected.link = PickupRef{0};
    check(spawn_score_popup(g, kBonesFrame, draw_list_slot_number(projection)).has_value() && pickup.is_unused(),
          "%s: a projected pickup pop-up retires its level pickup", tag);

    // Pop-ups: exhaustion leaves LastDebrisSlot unset in the variant (no stale pop-up).
    for (int i = 0; i < 200; ++i) spawn_score_popup(g, 0x50, kSlotPlayer);
    expect_count(PoolKind::Popup, wide ? kWidePopupMax : kPopupSlots, "pop-ups full");
    busy = 0;
    for (unsigned n = 0; n < pool_count(s, PoolKind::Popup); ++n) busy += !popup_at(s, n).is_free();
    check(busy == pool_count(s, PoolKind::Popup), "%s: %u of the pop-ups taken", tag, busy);
    if (wide) check(s.scratch.last_popup_slot == Scratch::kLastPopupUnset, "wide: LastDebrisSlot after exhaustion %u", s.scratch.last_popup_slot);

    // Points: AllocDebrisRecord until nullptr; SpawnDebrisLine on an exhausted pool.
    unsigned points = 0;
    for (int i = 0; i < 400; ++i) {
        RopeDot* d = objects_detail::alloc_rope_dot(g);
        if (!d) break;
        d->x = s.slots.player.x;
        d->y = s.slots.player.y;
        d->angle = 0;
        d->distance = 0;
        ++points;
    }
    expect_count(PoolKind::Point, wide ? kWidePointMax : kRopeDotCount, "points full");
    for (unsigned n = 0; n < pool_count(s, PoolKind::Point); ++n)
        check(point_at(s, n).x != kRopeDotFree, "%s: point %u free after exhaustion", tag, n);
    objects_detail::spawn_rope_dots(g, s.live.spawners.records[0], 0, 0x20);

    // The fixed roles do not grow.
    check(!pool_grow(s, PoolKind::DrawList) && !pool_grow(s, PoolKind::Terrain), "%s: a fixed pool grew", tag);
    if (!wide) {
        for (unsigned k = 0; k < kPoolKindCount; ++k)
            check(!pool_grow(s, static_cast<PoolKind>(k)) && pool_count(s, static_cast<PoolKind>(k)) == pool_original_count(static_cast<PoolKind>(k)),
                  "classic: pool %s not at its original capacity", kPoolNames[k]);
        check(render_count(s) == kSlotCount, "classic: render count %u", render_count(s));
    } else {
        check(render_count(s) == kWideSlotCount, "wide: render count %u at the maxima, expected %u", render_count(s), kWideSlotCount);
    }

    // Everything full: the per-frame passes run without a trap and the sprite pass fits the Scene.
    update_burst_particles(g);
    tick_score_popups(g);
    advance_sprite_pass(g);
    const GameplayScene& gs = g.st.present.frame;
    std::set<u32> ids;
    for (const SceneSprite& sp : gs.sprites) check(ids.insert(sp.id).second, "%s: duplicate id in the full pass", tag);
    step_rope_dots(g);
    std::printf("%s pools: %u children, %u points allocated; render count %u; %zu sprites drawn with every pool full\n", tag, got, points,
                render_count(s), gs.sprites.size());
}

int suite_pools(const assets::AssetStore& store) {
    // The growth steps of one role (c/pools.c: initial, doubling, maximum).
    {
        auto st = std::make_unique<GameState>();
        st->view.variant = true;
        pools_reset(*st);
        std::vector<unsigned> steps{pool_count(*st, PoolKind::Creature)};
        while (pool_grow(*st, PoolKind::Creature)) steps.push_back(pool_count(*st, PoolKind::Creature));
        check(steps == std::vector<unsigned>{24, 48, 96, 128}, "child growth steps");
        std::vector<unsigned> bursts{pool_count(*st, PoolKind::Particle)};
        while (pool_grow(*st, PoolKind::Particle)) bursts.push_back(pool_count(*st, PoolKind::Particle));
        check(bursts == std::vector<unsigned>{64, 128, 256}, "burst growth steps");
    }
    pools_case(store, kClassicViewWidth);
    pools_case(store, 640);
    return 0;
}

// ---- wide_geometry ----------------------------------------------------------------------------------

u16 header_camera(const assets::AssetStore& store, unsigned level) {
    return store.load_level(static_cast<int>(level)).file.header.camera_right_limit_col;
}

int suite_geometry(const assets::AssetStore& store) {
    // The classic geometry is the original's constants; the wide ones centre the original window.
    {
        const ViewGeometry c = view_geometry(kClassicViewWidth);
        const ViewGeometry d{};
        check(c.width_px == d.width_px && c.cols == d.cols && c.follow_center == d.follow_center && c.follow_start_left == d.follow_start_left &&
                  c.follow_start_right == d.follow_start_right && c.follow_stop_left == d.follow_stop_left &&
                  c.follow_stop_right == d.follow_stop_right && c.idle_look_left == d.idle_look_left && c.idle_look_right == d.idle_look_right &&
                  c.entry_pan_threshold == d.entry_pan_threshold && c.entry_pan_tiles == d.entry_pan_tiles,
              "classic view geometry differs from the original constants");
        const ViewGeometry w = view_geometry(640);
        check(w.cols == 40 && w.follow_center == 20 && w.follow_start_left == 14 && w.follow_start_right == 26 && w.idle_look_right == 27 &&
                  w.entry_pan_threshold == 22 && w.entry_pan_tiles == 20,
              "640 geometry");
    }

    // Demos stay classic: boot with a 640 request and watch the attract demo.
    {
        RunSpec spec;
        spec.name = "wide_geometry demo";
        spec.width = 640;
        spec.play = false;
        spec.max_ticks = 400;
        spec.max_segments = 99;
        spec.max_seconds = 400;
        int demo_ticks = 0;
        spec.on_tick = [&](const GameState& s, int, int) {
            if (s.input_log.demo_playback == 0) return;
            ++demo_ticks;
            check(!s.view.variant && s.view.geo.width_px == kClassicViewWidth, "demo tick in the variant");
        };
        const RunResult r = run_spec(store, spec);
        check(demo_ticks > 100, "the attract demo did not run (%d demo ticks)", demo_ticks);
        check(r.wide_publications == 0, "%d wide pictures during the attract demo", r.wide_publications);
        std::printf("demo at a 640 request: %d demo ticks, %d pictures, none wide\n", demo_ticks, r.publications);
    }

    for (const u16 width : {u16{480}, u16{640}}) {
        const u16 cols = static_cast<u16>(width / 16);
        int caves = 0, exits = 0;
        for (unsigned level = 0; level < kLevelCount; ++level) {
            const assets::LevelAssets la = store.load_level(static_cast<int>(level));
            const u16 hdr = la.file.header.camera_right_limit_col;
            // Camera edges of the main region.
            const RegionPolicy p = region_policy(level, hdr, RegionKind::Main, width, 0);
            const bool fixed = level == 5 || level == 9 || level == 14;
            check(p.effective_width_px == (fixed ? kClassicViewWidth : width), "L%u@%u: main width %u", level, width, p.effective_width_px);
            check(p.camera_min_col <= p.camera_max_col, "L%u@%u: camera interval", level, width);
            check(static_cast<unsigned>(p.camera_max_col) + p.effective_width_px / 16u <= p.world_right_column,
                  "L%u@%u: the view at the camera maximum passes the world edge", level, width);
            check(p.world_right_column <= 256, "L%u@%u: world edge %u past the map", level, width, p.world_right_column);
            if (!fixed) check(p.world_right_column == hdr + 20u, "L%u@%u: world edge %u, header %u", level, width, p.world_right_column, hdr);

            // Cave arrivals: region, clamped column inside its interval, the destination on screen.
            for (const assets::CaveTrigger& rec : la.state.block.cave_triggers) {
                if (rec.source_tile == assets::kCaveTriggerUnused) continue;
                Fixture fx(store, GameState{});
                Sim g = fx.sim();
                fx.st->game.current_level = static_cast<u8>(level);
                fx.st->view.variant = true;
                fx.st->view.latched_width = width;
                const u16 t = view_cave(g, rec.gate, lo8(rec.camera));
                const ViewState& v = fx.st->view;
                const RegionKind want = level == 5 ? RegionKind::TowerLower : rec.gate != 0 ? RegionKind::CaveLocked : RegionKind::CaveFree;
                check(v.region == want, "L%u@%u cave %04X: region", level, width, rec.source_tile);
                check(t >= v.camera_min_col && t <= v.camera_max_col, "L%u@%u cave %04X: column %u outside %u..%u", level, width,
                      rec.source_tile, t, v.camera_min_col, v.camera_max_col);
                const bool narrow = want != RegionKind::CaveFree || fixed;
                check(v.geo.width_px == (narrow ? kClassicViewWidth : width), "L%u@%u cave %04X: width %u", level, width, rec.source_tile,
                      v.geo.width_px);
                const unsigned dest = lo8(rec.dest);
                const unsigned first = t, end = static_cast<unsigned>(t) + v.geo.cols;
                check(dest >= first && dest < end, "L%u@%u cave %04X: destination column %u not in view %u..%u", level, width,
                      rec.source_tile, dest, first, end);
                ++caves;
            }
            // Exit contacts: every exit source can be projected and reached in the variant.
            for (const assets::Pickup& src : la.state.block.pickups) {
                const u16 f = frame_number(src.frame);
                if (src.frame == assets::kPickupUnused || (f != 0x116 && f != 0x117)) continue;
                const u16 col = static_cast<u16>(as_unsigned(src.x) / 16);
                const RegionKind kind = level == 5 && col >= 35 ? RegionKind::TowerLower : RegionKind::Main;
                RegionPolicy q = region_policy(level, hdr, kind, width, col >= 35 ? 35 : 0);
                const u16 qcols = static_cast<u16>(q.effective_width_px / 16);
                const u16 cam = static_cast<u16>(std::clamp<int>(col - qcols / 2, q.camera_min_col, q.camera_max_col));
                q = region_policy(level, hdr, kind, width, cam);
                check(col >= q.first_column && col < q.end_column && col < q.world_right_column, "L%u@%u: exit at column %u not a candidate",
                      level, width, col);
                check(static_cast<int>(col) - cam >= -2 && static_cast<int>(col) - cam <= qcols + 2, "L%u@%u: exit column %u off the view at %u",
                      level, width, col, cam);
                ++exits;
            }
        }
        std::printf("geometry @%u (%u columns): main regions of 16 levels, %d cave arrivals, %d exit sources checked\n", width, cols, caves,
                    exits);
    }
    return 0;
}

// ---- wide_regions ----------------------------------------------------------------------------------

int suite_regions(const assets::AssetStore& store) {
    const u16 h5 = header_camera(store, 5), h9 = header_camera(store, 9), h14 = header_camera(store, 14);
    // Level 5: the tower room (columns 0..19) and the lower band (camera 35..46).
    RegionPolicy p = region_policy(5, h5, RegionKind::Main, 640, 0);
    check(p.effective_width_px == 320 && p.end_column == 20 && p.camera_max_col == 0 && p.world_right_column == 20, "L5 tower");
    p = region_policy(5, h5, RegionKind::Main, 640, 40);
    check(p.effective_width_px == 320 && p.camera_min_col == 35 && p.camera_max_col == 46 && p.world_right_column == 66, "L5 lower (main)");
    p = region_policy(5, h5, RegionKind::TowerLower, 640, 35);
    check(p.effective_width_px == 320 && p.first_column == 35 && p.end_column == 66 && p.camera_min_col == 35 && p.camera_max_col == 46,
          "L5 lower band");
    // Levels 9 and 14: one 20-column band whatever the region.
    for (const auto& [level, hdr] : {std::pair<unsigned, u16>{9, h9}, std::pair<unsigned, u16>{14, h14}}) {
        for (const RegionKind k : {RegionKind::Main, RegionKind::CaveFree, RegionKind::CaveLocked}) {
            p = region_policy(level, hdr, k, 640, 0);
            check(p.effective_width_px == 320 && p.end_column == 20 && p.camera_max_col == 0, "L%u region %u: one 20-column band", level,
                  static_cast<unsigned>(k));
        }
        Fixture fx(store, GameState{});
        Sim g = fx.sim();
        fx.st->game.current_level = static_cast<u8>(level);
        fx.st->view.variant = true;
        fx.st->view.latched_width = 640;
        check(view_candidate(g, 19 * 16, 0) && !view_candidate(g, 20 * 16, 0) && !view_candidate(g, 40 * 16, 0),
              "L%u: columns from 20 on are not world", level);
    }
    // Locked rooms: a stationary 320 screen at the arrival column (capped at ECh).
    p = region_policy(0, header_camera(store, 0), RegionKind::CaveLocked, 640, 100);
    check(p.effective_width_px == 320 && p.first_column == 100 && p.end_column == 120 && p.camera_min_col == 100 && p.camera_max_col == 100,
          "locked room");
    p = region_policy(0, header_camera(store, 0), RegionKind::CaveLocked, 640, 250);
    check(p.camera_min_col == 236 && p.end_column == 256, "locked room capped at ECh");

    // Real arrivals: the player put on each level's first locked and first free cave source.
    int arrivals = 0, locked = 0;
    for (u8 level = 0; level < kLevelCount; ++level) {
        const assets::LevelAssets la = store.load_level(level);
        std::vector<assets::CaveTrigger> picks;
        bool have_locked = false, have_free = false;
        for (const assets::CaveTrigger& rec : la.state.block.cave_triggers) {
            if (rec.source_tile == assets::kCaveTriggerUnused) continue;
            if (rec.gate != 0 && !have_locked) {
                have_locked = true;
                picks.push_back(rec);
            } else if (rec.gate == 0 && !have_free) {
                have_free = true;
                picks.push_back(rec);
            }
        }
        for (const assets::CaveTrigger& rec : picks) {
            RunSpec spec;
            char name[64];
            std::snprintf(name, sizeof name, "wide_regions L%u cave %04X", level, rec.source_tile);
            spec.name = name;
            spec.start = Game::DirectStart{level, false};
            spec.width = 640;
            spec.play = false;
            spec.max_ticks = 400;
            // The player restarts (F1) at a checkpoint on the source tile: the respawn places the
            // camera as the game does, and crouching there (Down) arms the trigger
            // (UpdatePlayerStateCrouch sets LandingBlockTimer).
            spec.pokes.push_back({0, 1, [rec](GameState& s) {
                                      s.game.lives = 9;
                                      s.level.checkpoint_x = static_cast<u16>((lo8(rec.source_tile) << 4) + 8);
                                      s.level.checkpoint_y = static_cast<u16>((hi8(rec.source_tile) << 4) + 8);
                                  }});
            spec.f1.push_back({0, 2});
            spec.down_from = 100;
            bool arrived = false;
            RegionKind region = RegionKind::Main;
            u16 width = 0, cam = 0;
            spec.on_tick = [&](const GameState& s, int, int) {
                if (arrived || s.view.region == RegionKind::Main || !s.view.variant) return;
                arrived = true;
                region = s.view.region;
                width = s.view.geo.width_px;
                cam = s.camera.camera_col;
            };
            run_spec(store, spec);
            if (!arrived) {
                std::printf("%s: no arrival within %d ticks (not counted)\n", name, spec.max_ticks);
                continue;
            }
            ++arrivals;
            const RegionKind want = level == 5 ? RegionKind::TowerLower : rec.gate != 0 ? RegionKind::CaveLocked : RegionKind::CaveFree;
            check(region == want, "%s: region %u", name, static_cast<unsigned>(region));
            const bool narrow = want != RegionKind::CaveFree || level == 9 || level == 14;
            check(width == (narrow ? 320 : 640), "%s: width %u", name, width);
            if (want == RegionKind::CaveLocked) {
                ++locked;
                check(cam == std::min<u16>(lo8(rec.camera), 236), "%s: locked camera %u, record %u", name, cam, lo8(rec.camera));
            }
            std::printf("%s: arrival region %u, width %u, camera column %u\n", name, static_cast<unsigned>(region), width, cam);
        }
    }
    check(arrivals > 0 && locked > 0, "no real cave arrival (%d) or no locked room (%d)", arrivals, locked);
    std::printf("regions: %d real cave arrivals (%d locked rooms)\n", arrivals, locked);
    return 0;
}

// ---- progression ------------------------------------------------------------------------------------

// What touching the open exit writes (c/effects.c loc_882A): the level remaps, LevelEndMode 1.
void touch_exit(GameState& s) {
    const u8 al = s.game.current_level;
    if (al == 2) s.game.current_level = 0x0C;
    else if (al == 0x0D) s.game.current_level = 2;
    if (al == 6) s.game.current_level = 0x0E;
    if (al == 0x0F) s.game.current_level = 6;
    s.per_life.outcome.level_end = LevelEnd::Exit;
}

int suite_progression(const assets::AssetStore& store, u16 width) {
    std::array<u16, kPoolKindCount> hw{};
    char name[96];
    // Level finish -> the next level starts (latched again).
    for (u8 level = 0; level < kLevelCount; ++level) {
        RunSpec spec;
        std::snprintf(name, sizeof name, "finish L%u@%u", level, width);
        spec.name = name;
        // Expert from level 7 on: beginner mode ends before levels 8 and 9 (the CASTLE picture).
        spec.start = Game::DirectStart{level, level >= 7 && level <= 9};
        spec.width = width;
        spec.max_ticks = 2000;
        spec.max_segments = 2;
        spec.max_seconds = 300;
        spec.pokes.push_back({0, 0, [](GameState& s) { s.game.lives = 9; }});
        spec.pokes.push_back({0, 150, touch_exit});
        int seg1_wide = 0;
        spec.on_tick = [&](const GameState& s, int seg, int) {
            if (seg == 1 && s.view.variant) ++seg1_wide;
        };
        const RunResult r = run_spec(store, spec);
        merge_highwater(hw, r);
        check(r.levels.size() >= 2, "%s: no next level (%zu level starts)", name, r.levels.size());
        if (r.levels.size() >= 2) {
            std::printf("%s: level %u -> %u, %d wide ticks in the next level\n", name, r.levels[0], r.levels[1], seg1_wide);
            check(seg1_wide > 0, "%s: the next level did not run the widescreen simulation", name);
        }
    }
    struct Story {
        const char* name;
        u8 level;
        bool expert;
        int ticks;
        int segments;
        std::vector<Poke> pokes;
        std::vector<std::pair<int, int>> f1;
        bool ends_at_front_end = false;
    };
    const std::vector<Story> stories = {
        // Death and respawn, then the game over and the front end (gameover.scn).
        {"gameover", 0, false, 1000, 9, {}, {{0, 60}, {0, 160}, {0, 260}}, true},
        // The sprite boss of level 2 and its defeat (boss02*.scn).
        {"boss02", 2, false, 900, 1,
         {{0, 1, [](GameState& s) { s.game.lives = 9; s.level.checkpoint_x = 0x0D40; s.level.checkpoint_y = 0x02C0; }}}, {{0, 2}}},
        {"boss02_defeat", 2, false, 600, 2,
         {{0, 1, [](GameState& s) { s.game.lives = 9; s.level.checkpoint_x = 0x0D40; s.level.checkpoint_y = 0x02C0; }},
          {0, 61, [](GameState& s) { s.live.boss.boss_energy = 1; }}},
         {{0, 2}}},
        // The boss of level 8 (boss08.scn).
        {"boss08", 8, true, 900, 1,
         {{0, 1, [](GameState& s) { s.game.lives = 9; s.level.checkpoint_x = 0x0790; s.level.checkpoint_y = 0x00E0; }}}, {{0, 2}}},
        // The tower of level 5 and its boss sequence (level05.scn).
        {"level05", 5, false, 600, 1, {{0, 0, [](GameState& s) { s.game.lives = 9; }}}, {}},
        // Level 9's script (level09.scn) and its warp to 0Eh (level0E.scn).
        {"level09", 9, true, 600, 1, {{0, 0, [](GameState& s) { s.game.lives = 9; }}}, {}},
        {"level0E", 9, true, 601, 2,
         {{0, 0, [](GameState& s) { s.per_life.outcome.level_end = LevelEnd::Warp; }}, {1, 0, [](GameState& s) { s.game.lives = 9; }}}, {}},
        // The ending (ending.scn): EndSignal in 0Eh, the ending picture, the front end.
        {"ending", 9, true, 400, 9,
         {{0, 0, [](GameState& s) { s.per_life.outcome.level_end = LevelEnd::Warp; }},
          {1, 0, [](GameState& s) { s.game.lives = 9; }},
          {1, 60, [](GameState& s) { s.per_life.outcome.game_end = GameEnd::Ending; }}},
         {},
         true},
    };
    for (const Story& st : stories) {
        RunSpec spec;
        std::snprintf(name, sizeof name, "%s@%u", st.name, width);
        spec.name = name;
        spec.start = Game::DirectStart{st.level, st.expert};
        spec.width = width;
        spec.max_ticks = st.ticks;
        spec.max_segments = st.segments;
        spec.pokes = st.pokes;
        spec.f1 = st.f1;
        spec.tap_return = st.ends_at_front_end;
        spec.stop_at_front_end = st.ends_at_front_end;
        bool boss = false, defeated = false;
        spec.on_tick = [&](const GameState& s, int, int) {
            if (s.live.boss.boss_state != assets::kBossInactive || s.game.current_level == 5) boss = boss || s.view.variant;
            // BossState 6: the defeat (bosses.md 2.9).
            if (s.live.boss.boss_state == 6 && s.view.variant) defeated = true;
        };
        const RunResult r = run_spec(store, spec);
        merge_highwater(hw, r);
        std::printf("%s: %d ticks (%d wide), %zu level starts, %d respawns, %d front-end entries%s\n", name, r.ticks, r.wide_ticks,
                    r.levels.size(), r.respawns, r.front_ends, boss ? ", boss engaged in the variant" : "");
        check(r.wide_ticks > 0, "%s: never in the widescreen simulation", name);
        if (std::strcmp(st.name, "gameover") == 0) {
            check(r.respawns >= 2, "%s: %d respawns", name, r.respawns);
            check(r.front_ends >= 1, "%s: the game over did not reach the front end", name);
        }
        if (std::strncmp(st.name, "boss", 4) == 0) check(boss, "%s: the boss never engaged in the variant", name);
        if (std::strcmp(st.name, "boss02_defeat") == 0) check(defeated, "%s: no defeat in the variant", name);
        if (std::strcmp(st.name, "level0E") == 0 || std::strcmp(st.name, "ending") == 0)
            check(r.levels.size() >= 2 && r.levels[1] == 0x0E, "%s: level 0Eh not reached", name);
        if (st.ends_at_front_end) check(r.front_ends >= 1, "%s: the front end was not reached", name);
    }
    print_highwater("progression", hw);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: pre2-wide-sim-test DATA sim WIDTH | pools | geometry | regions | progression WIDTH\n");
        return 2;
    }
    const std::filesystem::path data = argv[1];
    if (!std::filesystem::exists(data)) {
        std::fprintf(stderr, "no game data at %s\n", argv[1]);
        return 2;
    }
    assets::FolderSource source(data);
    assets::AssetStore store(source);
    const std::string suite = argv[2];
    const u16 width = argc > 3 ? static_cast<u16>(std::atoi(argv[3])) : u16{640};
    if ((suite == "sim" || suite == "progression") && (!valid_wide_width(width) || width == kClassicViewWidth)) {
        std::fprintf(stderr, "WIDTH must be 336..640 in steps of 16\n");
        return 2;
    }
    if (suite == "sim") suite_sim(store, width);
    else if (suite == "pools") suite_pools(store);
    else if (suite == "geometry") suite_geometry(store);
    else if (suite == "regions") suite_regions(store);
    else if (suite == "progression") suite_progression(store, width);
    else {
        std::fprintf(stderr, "unknown suite %s\n", suite.c_str());
        return 2;
    }
    std::printf("%s: %s (%d failures)\n", suite.c_str(), g_failures ? "FAIL" : "PASS", g_failures);
    return g_failures ? 1 : 0;
}
