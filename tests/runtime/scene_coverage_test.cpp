// The Scene's lists are COMPLETE around the simulation's window (game/scene.hpp GameplayScene
// reach_x / reach_y, docs/WIDESCREEN.md): seeded random play of several levels in the classic
// simulation and in the widescreen simulation (464 and 640), checked at every main sprite pass:
//
//   (a) every occupied render slot whose rectangle, as the pass places it, touches the window
//       grown by kMarginReach / kMarginReachY appears exactly once with the slot's id and gen:
//       a regular sprite exactly when the pass's culls let it through, else margin_only (wholly
//       outside the window); a slot that does not touch the grown window does not appear;
//   (b) a margin record (no slot) is not wholly inside the window and touches the grown window;
//       margin sprites trail the regular ones; no sprite id twice; slot 0 and only slot 0 is
//       `attached`; margin dots lie outside the window and inside the grown one;
//   (c) reach_x / reach_y = kMarginReach / kMarginReachY with MarginSources::All, 0 with None;
//       subject = the slot-1 record (present, x, y), camera_band_row <= camera_limit_row;
//   (d) the simulation is untouched: MarginSources::None and All give the same per-tick state
//       (player, camera, fine scroll, score, lives, energy, random seed, every render slot).
//
// Usage: pre2-scene-coverage-test [game-data-folder] (default: $PRE2_GAME_DATA). Exit 0 = pass,
// 1 = failure, 2 = no data.
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "assets/source.hpp"
#include "assets/store.hpp"
#include "core/logical_time.hpp"
#include "game/pools.hpp"
#include "game/scene.hpp"
#include "game/state.hpp"
#include "game/tables/sprites.hpp"
#include "game/view.hpp"
#include "runtime/game.hpp"

namespace {

using namespace pre2;

int failures = 0;
void fail(const char* what, int level, unsigned width, int tick, unsigned slot = 0xFFFF) {
    if (++failures <= 40) std::printf("FAIL level %d width %u tick %d slot %u: %s\n", level, width, tick, slot, what);
}

constexpr u8 kKeyRight = 0x4D, kKeyLeft = 0x4B, kKeyUp = 0x48, kKeyDown = 0x50, kKeyFire = 0x39;
constexpr u16 kFrameGauge = 309;

// One render slot as the sprite pass will see it (taken at UpdateEffectParticles' entry: nothing
// between there and DrawSpriteObjects moves a slot).
struct SlotView {
    unsigned slot = 0;
    u16 frame = 0, x = 0, y = 0;
    u32 gen = 0;
};

struct PassView {
    bool valid = false;
    u32 sim_step = 0;
    i32 camera_x = 0, camera_y = 0, shake = 0, view_w = 0, view_h = 0;
    std::vector<SlotView> slots;
    bool player_present = false;
    u16 player_x = 0, player_y = 0;
};

// Per-tick state for the None / All comparison.
struct TickState {
    u16 x, y, col, row, score, seed;
    u8 fine, lives, energy;
    u32 slots_hash;
    bool operator==(const TickState&) const = default;
};

struct Stats {
    long passes = 0, wide_passes = 0, wide_margin = 0, regular = 0, live_margin = 0, record_margin = 0, margin_dots = 0, looks = 0, grounded = 0,
         held = 0, band_below = 0, vertical_live = 0;
};

struct Rect {
    bool known = false;
    i32 left = 0, top = 0, bottom = 0, width = 0;
};

Rect placed(const PassView& v, u16 fw, u16 x, u16 y) {
    Rect r;
    const u16 f = fw & kFrameNumberMask;
    if (f >= tables::kFrameMetrics.size() || f == kFrameGauge) return r;
    const tables::FrameMetrics& m = tables::kFrameMetrics[f];
    const bool mirror = (fw & kFrameMirror) != 0;
    const u8 hx = mirror ? static_cast<u8>(m.width - m.hot_x) : m.hot_x;
    r.known = true;
    r.width = m.width;
    r.left = static_cast<i16>(x) - static_cast<i8>(hx) - v.camera_x;
    r.bottom = static_cast<i16>(y) + static_cast<i8>(m.hot_y) + v.shake - v.camera_y;
    r.top = r.bottom - m.height;
    return r;
}

bool touches_grown(const PassView& v, const Rect& r) {
    return r.left < v.view_w + kMarginReach && r.left + r.width > -kMarginReach && r.top < v.view_h + kMarginReachY &&
           r.bottom > -kMarginReachY;
}
// draw_object's culls (in range of the grown window the 16-bit arithmetic equals this).
bool drawn_by_pass(const PassView& v, const Rect& r) { return r.left < v.view_w && r.left + r.width >= 0 && r.bottom > 0 && r.top < v.view_h; }

void check_scene(const PassView& v, const GameplayScene& g, bool all, int level, unsigned width, int tick, Stats& st) {
    ++st.passes;
    if (v.view_w > kViewWidth) {
        ++st.wide_passes;
        for (const SceneSprite& sp : g.sprites) st.wide_margin += sp.margin_only ? 1 : 0;
    }
    if (all) {
        if (g.reach_x != kMarginReach || g.reach_y != kMarginReachY) fail("(c) reach fields not set by a full capture", level, width, tick);
    } else if (g.reach_x != 0 || g.reach_y != 0) {
        fail("(c) reach fields set without a capture", level, width, tick);
    }
    if (g.view_width != v.view_w) fail("(c) view_width differs from the pass's window", level, width, tick);
    // (b) order, ids, attached
    bool margin_seen = false;
    std::set<u32> ids;
    for (const SceneSprite& sp : g.sprites) {
        if (sp.margin_only) margin_seen = true;
        else if (margin_seen) fail("(b) a regular sprite after a margin sprite", level, width, tick, sp.slot);
        if (!ids.insert(sp.id).second) fail("(b) sprite id twice", level, width, tick, sp.slot);
        if (sp.attached != (sp.slot == kSlotAttack)) fail("(b) attached flag", level, width, tick, sp.slot);
        if (sp.slot >= kMarginSlotBase) {
            ++st.record_margin;
            if (!sp.margin_only) fail("(b) a record sprite not margin_only", level, width, tick, sp.slot);
            Rect r = placed(v, static_cast<u16>(sp.frame | (sp.mirror ? kFrameMirror : 0)), static_cast<u16>(sp.world_x), static_cast<u16>(sp.world_y));
            if (!r.known) {
                fail("(b) a record with an unknown frame", level, width, tick, sp.slot);
                continue;
            }
            const tables::FrameMetrics& m = tables::kFrameMetrics[sp.frame];
            // Terrain records are placed at Y - 2 by the capture: compare its own placement.
            r.left = sp.screen_x;
            r.top = sp.screen_y;
            r.bottom = sp.screen_y + m.height;
            if (r.left >= 0 && r.left + m.width <= v.view_w && r.top >= 0 && r.bottom <= v.view_h)
                fail("(b) a margin record wholly inside the window", level, width, tick, sp.slot);
            if (!touches_grown(v, r)) fail("(b) a margin record outside the grown window", level, width, tick, sp.slot);
        }
    }
    for (const SceneDot& d : g.dots) {
        if (!d.margin_only) continue;
        ++st.margin_dots;
        if (d.x >= 0 && d.x < v.view_w && d.y >= 0 && d.y < v.view_h) fail("(b) a margin dot inside the window", level, width, tick);
        if (d.x < -kMarginReach || d.x >= v.view_w + kMarginReach || d.y < -kMarginReachY || d.y >= v.view_h + kMarginReachY)
            fail("(b) a margin dot outside the grown window", level, width, tick);
    }
    // (a) every slot
    for (const SlotView& s : v.slots) {
        const SceneSprite* found = nullptr;
        int count = 0;
        for (const SceneSprite& sp : g.sprites) {
            if (sp.slot != s.slot) continue;
            ++count;
            found = &sp;
        }
        if (s.frame == kSlotFree) {
            if (count) fail("(a) a free slot in the scene", level, width, tick, s.slot);
            continue;
        }
        const Rect r = placed(v, s.frame, s.x, s.y);
        if (!r.known) continue;   // the gauge and frames past the tables: not world sprites
        const bool drawn = drawn_by_pass(v, r);
        const bool expected = drawn || (all && touches_grown(v, r));
        if (count != (expected ? 1 : 0)) {
            fail(expected ? "(a) a slot missing or listed twice" : "(a) a slot listed outside the grown window", level, width, tick, s.slot);
            continue;
        }
        if (!found) continue;
        if (found->id != sprite_id(s.gen, s.slot) || found->gen != s.gen) fail("(a) id / gen differ from the slot's", level, width, tick, s.slot);
        if (found->frame != (s.frame & kFrameNumberMask)) fail("(a) frame differs", level, width, tick, s.slot);
        if (found->margin_only == drawn) fail(drawn ? "(a) a drawn slot published as margin" : "(a) a culled slot published as regular", level, width, tick, s.slot);
        if (found->margin_only) {
            ++st.live_margin;
            if (r.bottom <= 0 || r.top >= v.view_h) ++st.vertical_live;
            if (found->screen_x != r.left || found->screen_y != r.top) fail("(a) live margin placement", level, width, tick, s.slot);
        } else {
            ++st.regular;
        }
    }
    // (c) subject and band
    if (g.subject.present != v.player_present) fail("(c) subject.present", level, width, tick);
    if (v.player_present && (g.subject.x != static_cast<i16>(v.player_x) || g.subject.y != static_cast<i16>(v.player_y)))
        fail("(c) subject position differs from slot 1", level, width, tick);
    for (const SceneSprite& sp : g.sprites)
        if (sp.slot == kSlotPlayer && (sp.world_x != g.subject.x || sp.world_y != g.subject.y)) fail("(c) slot-1 sprite differs from the subject", level, width, tick);
    if (g.camera_band_row > g.camera_limit_row) fail("(c) camera_band_row below camera_limit_row", level, width, tick);
    if (g.camera_band_row < g.camera_limit_row) ++st.band_below;
    if (g.subject.look != 0) ++st.looks;
    if (g.subject.grounded) ++st.grounded;
    if (g.subject.held) ++st.held;
}

// One run: `level`, view `width`, the capture `mode`, random keys from `seed`, `ticks` ticks.
std::vector<TickState> run(const assets::AssetStore& store, int level, u16 width, GameConfig::MarginSources mode, unsigned seed, int ticks,
                           Stats& st) {
    std::vector<TickState> trace;
    int tick = 0;
    bool started = false, done = false;
    unsigned lcg = seed * 2654435761u + 977u;
    std::array<bool, 128> held{};
    PassView view;
    Game::Options go;
    go.direct_start = Game::DirectStart{static_cast<u8>(level), false};
    go.wide_simulation_width = width;
    Game* game = nullptr;
    const bool all = mode == GameConfig::MarginSources::All;
    go.observer = [&](const FlowEvent& e, const Game&) {
        if (e.kind == FlowEventKind::LevelStart) started = true;
        if (!started || done) return;
        if (e.kind == FlowEventKind::SequenceBegin) view.valid = false;   // nested passes follow: not this check's pass
        if (e.kind == FlowEventKind::EffectParticles) {
            const GameState& s = game->state();
            view.valid = true;
            view.sim_step = s.present.sim_step + 1;
            view.camera_x = s.camera.camera_col * 16;
            view.camera_y = s.camera.camera_row * 16 + s.per_life.fine_scroll;
            view.shake = static_cast<i16>(s.per_life.shake_rows);
            view.view_w = s.view.geo.width_px;
            view.view_h = s.view.geo.height_px;
            view.slots.clear();
            const unsigned n = render_count(s);
            for (unsigned i = 0; i < n; ++i) {
                const unsigned slot = render_slot(s, i);
                const SlotHeader& h = s.slots.header(slot);
                SlotView sv{slot, h.frame, h.x, h.y, s.present.slot_generation[slot]};
                // DrawSpriteObjects' own bump of slot 0 (scene.hpp rule (e)).
                if (slot == kSlotAttack && !h.is_free() && !s.present.overlay_seen) ++sv.gen;
                view.slots.push_back(sv);
            }
            view.player_present = !s.slots.player.is_free();
            view.player_x = s.slots.player.x;
            view.player_y = s.slots.player.y;
            return;
        }
        if (e.kind == FlowEventKind::TickEnd) {
            const Scene& sc = game->scene();
            if (view.valid && sc.kind == SceneKind::Gameplay && sc.game.surface == Surface::World && sc.transition.kind == TransitionKind::None &&
                sc.sim_step == view.sim_step)
                check_scene(view, sc.game, all, level, width, tick, st);
            view.valid = false;
            return;
        }
        if (e.kind != FlowEventKind::TickBegin) return;
        GameState& s = game->debug_state();
        if (++tick > ticks) {
            done = true;
            return;
        }
        s.game.lives = 9;
        u32 h = 2166136261u;
        for (unsigned slot = 0; slot < kWideSlotCount; ++slot) {
            const SlotHeader& sh = s.slots.header(slot);
            for (const u16 w : {sh.x, sh.y, sh.frame}) h = (h ^ w) * 16777619u;
        }
        trace.push_back(TickState{s.slots.player.x, s.slots.player.y, s.camera.camera_col, s.camera.camera_row, s.game.score_low, s.rng.random_seed,
                                  s.per_life.fine_scroll, s.game.lives, s.life.energy, h});
        // A new set of keys every eight ticks: mostly right, often a jump, sometimes fire, down,
        // left, or left + right together (the idle look-around).
        if (tick % 8 == 1) {
            lcg = lcg * 1664525u + 1013904223u;
            const unsigned r = lcg >> 16;
            std::array<bool, 128> want{};
            const unsigned dir = r & 7;
            want[kKeyRight] = dir <= 3 || dir == 6;
            want[kKeyLeft] = dir == 4 || dir == 6;
            want[kKeyUp] = (r & 0x18) == 0x18;
            want[kKeyDown] = (r & 0xE0) == 0xE0;
            want[kKeyFire] = (r & 0x300) == 0x300;
            for (const u8 c : {kKeyRight, kKeyLeft, kKeyUp, kKeyDown, kKeyFire}) {
                if (want[c] == held[c]) continue;
                game->debug_keyboard_byte(want[c] ? c : static_cast<u8>(c | 0x80));
                held[c] = want[c];
            }
        }
    };
    try {
        GameConfig cfg;
        cfg.margin_sources = mode;
        Game g(store, cfg, std::move(go));
        game = &g;
        while (!done && g.now() < LogicalDuration::from_ns(600'000'000'000LL)) {
            g.advance(LogicalDuration::from_ns(5'000'000));
            g.take_audio();
        }
    } catch (const std::exception& e) {
        std::printf("  level %d width %u: stopped: %s\n", level, static_cast<unsigned>(width), e.what());
        ++failures;
    }
    return trace;
}

}  // namespace

int main(int argc, char** argv) {
    const char* env = std::getenv("PRE2_GAME_DATA");
    std::string dir = env ? env : "";
    if (argc > 1) dir = argv[1];
    if (dir.empty() || !std::filesystem::exists(dir)) {
        std::printf("no game data (pass a folder or set PRE2_GAME_DATA)\n");
        return 2;
    }
    assets::FolderSource source(dir);
    assets::AssetStore store(source);

    // The levels whose camera band can hold the camera above ScrollViewDown's limit
    // (CameraBandTopRow + 1 < MapRows - 11), for the report.
    std::printf("camera band (CameraBandTopRow / MapRows - 11):");
    for (int level = 0; level < 16; ++level) {
        const assets::LevelAssets la = store.load_level(level);
        const int limit = std::max(la.file.map_rows - 11, 0);
        const int band = la.file.header.camera_band_top_row;
        std::printf(" %X:%d/%d%s", static_cast<unsigned>(level), band, limit, band + 1 < limit ? "*" : "");
    }
    std::printf("  (* = the band can hold the camera up)\n");

    constexpr int kTicks = 1500;
    Stats all, none;
    long compared = 0;
    for (const int level : {0, 1, 2, 3, 4, 6, 7, 10, 11, 12, 13, 15}) {
        for (const u16 width : {u16{320}, u16{464}, u16{640}}) {
            const unsigned seed = static_cast<unsigned>(level * 7 + width);
            const std::vector<TickState> a = run(store, level, width, GameConfig::MarginSources::All, seed, kTicks, all);
            const std::vector<TickState> b = run(store, level, width, GameConfig::MarginSources::None, seed, kTicks, none);
            std::size_t n = 0;
            while (n < a.size() && n < b.size() && a[n] == b[n]) ++n;
            compared += static_cast<long>(n);
            if (n != a.size() || n != b.size() || a.size() < static_cast<std::size_t>(kTicks)) {
                ++failures;
                std::printf("FAIL level %d width %u: (d) None and All differ at tick %zu (%zu / %zu ticks)\n", level, static_cast<unsigned>(width), n,
                            a.size(), b.size());
            }
        }
    }
    std::printf("All: %ld passes checked: %ld regular, %ld live margin, %ld record margin sprites, %ld margin dots; subject grounded %ld, held %ld, "
                "look %ld; band above the limit in %ld passes\n",
                all.passes, all.regular, all.live_margin, all.record_margin, all.margin_dots, all.grounded, all.held, all.looks, all.band_below);
    std::printf("None: %ld passes checked, %ld regular sprites; %ld ticks equal between None and All\n", none.passes, none.regular, compared);
    std::printf("All: %ld passes of a widescreen simulation window, %ld margin sprites in them; %ld live margin sprites above or below the window\n",
                all.wide_passes, all.wide_margin, all.vertical_live);
    if (all.passes == 0 || all.live_margin == 0 || all.record_margin == 0 || all.wide_passes == 0 || all.wide_margin == 0 || all.vertical_live == 0) {
        std::printf("FAIL the runs check nothing\n");
        return 1;
    }
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("scene coverage tests passed\n");
    return 0;
}
