// The modern camera (game/view.hpp ModernCamera, game/follow_camera.hpp) in real play: a Game runs
// headless with the camera requested and scripted input, in the classic simulation and in the
// widescreen simulation (464 and 640), and the simulation's state is checked at every tick end:
//
//   1. the camera stays inside the scroll primitives' limits: fine X 0..15 and 0 at the right
//      limit, CameraCol <= ScrollViewRight's limit, CameraRow <= ScrollViewDown's limit,
//      FineScroll 0..15;
//   2. every level 0..15 starts with the player in the picture (both simulations);
//   3. while the controller drives an axis (no follow gate, no LevelFlags lock, not held) the
//      player stays in the picture, and the camera moves at most kMaxStep pixels a tick on each
//      axis outside a camera cut;
//   4. no unreachable_quirk in any run (runs, running jumps with thrown weapons, the look-around,
//      a long drop, seeded random play, a death with its bounce and the respawn, a cave entry
//      and exit (a locked room brought to the player as tests/runtime/cave_edge_test.cpp does,
//      and a free arrival, on level 1; the free arrival of level 5's tower), the exit sequence,
//      the camera switched off and on in play);
//   5. switching the camera off leaves fine X 0 (the original's tile camera again);
//   6. a child spawned at its entity's point by a kind IsInCameraWindow decides appears at most
//      kWakeReach pixels outside the window. Counted, not checked: where thrown weapons are freed
//      (within 16 pixels of the window's edge or beyond it, or inside it: a hit).
//
// Usage: pre2-modern-camera-test [game-data-folder] [--trace LEVEL] [--off]
// (default: $PRE2_GAME_DATA). --trace prints the camera at every tick of the runs of LEVEL; --off
// runs the same scripts with the original camera (only the counts of 6 are meaningful then).
// Exit 0 = pass, 1 = failure, 2 = no data.
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "assets/source.hpp"
#include "assets/store.hpp"
#include "core/logical_time.hpp"
#include "core/trap.hpp"
#include "game/scene.hpp"
#include "game/state.hpp"
#include "game/view.hpp"
#include "runtime/game.hpp"

namespace {

using namespace pre2;

int failures = 0;
bool modern_on = true;   // --off: the same runs with the original camera (for comparison)
void fail(const std::string& what) {
    if (++failures <= 60) std::printf("FAIL %s\n", what.c_str());
}

constexpr int kMaxStep = 24;     // pixels a tick on one axis outside a cut
constexpr int kWakeReach = 48;   // two tiles beyond the window plus a sprite's anchor
constexpr u8 kKeyRight = 0x4D, kKeyLeft = 0x4B, kKeyUp = 0x48, kKeyDown = 0x50, kKeyFire = 0x39, kKeyF1 = 0x3B;

// ScrollViewRight's and ScrollViewDown's limits (game/present.hpp scroll_right_limit_col,
// scroll_down_limit_row) from the state.
int right_limit(const GameState& s) {
    if (s.view.variant) return s.view.camera_max_col;
    const u16 ax = static_cast<u16>((static_cast<i16>(s.slots.player.x) >> 4) - 0x14);
    const u16 limit = s.live.header.camera_right_limit_col;
    return static_cast<i16>(limit) >= static_cast<i16>(ax) ? limit : 0xEC;
}
int down_limit(const GameState& s) {
    const unsigned rows = s.view.geo.rows;
    if (s.view.variant) return s.level.map_rows > rows ? static_cast<int>(s.level.map_rows - rows) : 0;
    return static_cast<u16>(s.level.map_rows - 0x0B);
}

enum class Phase { Settle, RunRight, RunLeft, RunJumpFire, Look, LookRelease, Drop, Toggle, Random, Death, DeathWait, Cave, CaveInside, CaveLeave, Exit, Done };

struct Scenario {
    std::string name;
    int level = 0;
    u16 sim_width = kClassicViewWidth;
    int settle_only = 0;   // > 0: only the start (this many ticks)
    int cave = 0;          // 0: none, 1: a locked room (gate != 0), 2: a free arrival (gate 0)
    bool exit = false;
    int random_ticks = 300;
};

struct Totals {
    long ticks = 0, checked_x = 0, checked_y = 0, weapons_edge = 0, weapons_inside = 0, wakes = 0, caves = 0, respawns = 0, exits = 0, toggles = 0;
    int max_dx = 0, max_dy = 0, max_wake = 0;
};

struct Run {
    const assets::AssetStore& store;
    const Scenario& sc;
    bool trace = false;
    Totals& tot;
    Game* game = nullptr;
    bool started = false, start_checked = false;
    Phase phase = Phase::Settle;
    int pt = 0;
    long tick = 0;
    std::array<bool, 128> held{};
    unsigned lcg = 1;
    int cave_rec = -1;
    u8 cave_gate = 0;
    int respawns = 0, respawn_seen = 0;
    bool cut_pending = true;
    int prev_x = 0, prev_y = 0;
    std::array<bool, kSlotCreature0> weapon_live{};
    std::array<int, kSlotCreature0> weapon_sx{};
    std::array<bool, kSlotPool0> creature_live{};

    Run(const assets::AssetStore& st, const Scenario& s, bool tr, Totals& t) : store(st), sc(s), trace(tr), tot(t) {}

    std::string where() const { return sc.name + " tick " + std::to_string(tick) + " phase " + std::to_string(static_cast<int>(phase)); }

    void key(u8 code, bool down) {
        if (held[code] == down) return;
        game->debug_keyboard_byte(down ? code : static_cast<u8>(code | 0x80));
        held[code] = down;
    }
    void keys(bool l, bool r, bool u, bool d, bool f) {
        key(kKeyLeft, l);
        key(kKeyRight, r);
        key(kKeyUp, u);
        key(kKeyDown, d);
        key(kKeyFire, f);
    }
    void next(Phase p) {
        phase = p;
        pt = 0;
    }
    void random_keys() {
        if (pt % 8 != 0) return;
        lcg = lcg * 1664525u + 1013904223u;
        const unsigned r = lcg >> 16, dir = r & 7;
        keys(dir == 4 || dir == 6, dir <= 3 || dir == 6, (r & 0x18) == 0x18, (r & 0xE0) == 0xE0, (r & 0x300) == 0x300);
    }

    void step(GameState& s) {
        ++tick;
        ++pt;
        if (tick == 1 && sc.cave) {
            for (std::size_t k = 0; k < s.live.cave_triggers.size(); ++k) {
                const assets::CaveTrigger& c = s.live.cave_triggers[k];
                if (c.source_tile != assets::kCaveTriggerUnused && (sc.cave == 1) == (c.gate != 0)) {
                    cave_rec = static_cast<int>(k);
                    cave_gate = c.gate;
                    break;
                }
            }
            if (cave_rec < 0) fail(sc.name + ": no cave record of the wanted kind");
        }
        s.game.lives = 9;
        if (sc.settle_only) {
            keys(false, false, false, false, false);
            if (pt >= sc.settle_only) next(Phase::Done);
            return;
        }
        switch (phase) {
        case Phase::Settle:
            keys(false, false, false, false, false);
            if (pt >= 30) next(Phase::RunRight);
            break;
        case Phase::RunRight:
            keys(false, true, false, false, false);
            if (pt >= 80) next(Phase::RunLeft);
            break;
        case Phase::RunLeft:
            keys(true, false, false, false, false);
            if (pt >= 60) next(Phase::RunJumpFire);
            break;
        case Phase::RunJumpFire: {
            const bool up = (pt >= 10 && pt < 24) || (pt >= 50 && pt < 53) || (pt >= 80 && pt < 94);
            keys(false, true, up, false, pt % 12 < 3);
            if (pt >= 120) next(Phase::Look);
            break;
        }
        case Phase::Look:
            keys(pt < 20, pt >= 20, false, false, false);   // standing still facing left, then right
            if (pt == 1) keys(false, false, false, false, false);
            if (pt >= 90) next(Phase::LookRelease);
            break;
        case Phase::LookRelease:
            keys(false, false, false, false, false);
            if (pt >= 20) next(Phase::Drop);
            break;
        case Phase::Drop:
            keys(false, false, false, false, false);
            if (pt == 1) {
                // Lifted 160 pixels (a poke: the camera's jump is not counted): a long fall back.
                s.slots.player.y = static_cast<u16>(s.slots.player.y - 160);
                s.slots.player.vel_y = 0;
                cut_pending = true;
            }
            if (pt >= 50) next(Phase::Toggle);
            break;
        case Phase::Toggle:
            // The camera off and on again in play (latched at the next tick's head).
            random_keys();
            if (!modern_on) {
                if (pt >= 30) next(Phase::Random);
                break;
            }
            if (pt == 1) game->request_modern_camera(false);
            if (pt == 2 && s.view.modern.fine_x != 0) fail(where() + ": fine X kept with the camera off");
            if (pt == 2 && s.view.modern.active) fail(where() + ": the camera did not switch off");
            if (pt == 20) game->request_modern_camera(true);
            if (pt == 21 && !s.view.modern.active) fail(where() + ": the camera did not switch on");
            if (pt == 21) ++tot.toggles;
            if (pt >= 30) next(Phase::Random);
            break;
        case Phase::Random:
            random_keys();
            if (pt >= sc.random_ticks) next(Phase::Death);
            break;
        case Phase::Death:
            keys(false, false, false, false, false);
            key(kKeyF1, pt <= 3);
            respawn_seen = respawns;
            if (pt > 3) next(Phase::DeathWait);
            break;
        case Phase::DeathWait:
            key(kKeyF1, false);
            if ((respawns > respawn_seen && pt > 40) || pt > 400) {
                if (respawns > respawn_seen) ++tot.respawns;
                next(cave_rec >= 0 ? Phase::Cave : sc.exit ? Phase::Exit : Phase::Done);
            }
            break;
        case Phase::Cave:
            keys(false, false, false, false, false);
            if (s.per_life.follow.scroll_follow_gate == cave_gate && pt > 2 && s.flow.nested == SequenceKind::None &&
                (cave_gate != 0 || s.slots.player.x == static_cast<u16>((s.live.cave_triggers[static_cast<std::size_t>(cave_rec)].dest & 0xFF) << 4))) {
                ++tot.caves;
                next(Phase::CaveInside);
                break;
            }
            if (pt > 80) {
                fail(where() + ": the cave was not entered");
                next(sc.exit ? Phase::Exit : Phase::Done);
                break;
            }
            s.live.cave_triggers[static_cast<std::size_t>(cave_rec)].source_tile =
                static_cast<u16>(((s.slots.player.y >> 4) & 0xFF) << 8 | ((s.slots.player.x >> 4) & 0xFF));
            s.per_life.player.landing_block_timer = 8;
            break;
        case Phase::CaveInside:
            random_keys();
            if (pt >= 120) next(Phase::CaveLeave);
            break;
        case Phase::CaveLeave:
            // Out of the room by a death (the checkpoint respawn).
            keys(false, false, false, false, false);
            key(kKeyF1, pt <= 3);
            respawn_seen = respawns;
            if (pt > 3) next(Phase::DeathWait);
            cave_rec = -1;
            break;
        case Phase::Exit:
            keys(false, false, false, false, false);
            s.per_life.outcome.level_end = LevelEnd::Exit;
            ++tot.exits;
            next(Phase::Done);
            break;
        case Phase::Done: break;
        }
    }

    // The checks at a tick end.
    void check(const GameState& s) {
        ++tot.ticks;
        const ModernCamera& m = s.view.modern;
        const int cam_x = camera_px_x(s), cam_y = camera_px_y(s);
        const int vw = s.view.geo.width_px, vh = s.view.geo.height_px;
        const int px = static_cast<i16>(s.slots.player.x), py = static_cast<i16>(s.slots.player.y);
        if (trace)
            std::printf("  %5ld ph %2d cam %4d,%4d (col %3u fine %2u row %3u fs %2u) player %5d,%5d gate %u flags %u nested %d active %d lead %d look %d\n",
                        tick, static_cast<int>(phase), cam_x, cam_y, s.camera.camera_col, m.fine_x, s.camera.camera_row, s.per_life.follow.fine_scroll, px, py,
                        s.per_life.follow.scroll_follow_gate, s.live.header.level_flags.bits, static_cast<int>(s.flow.nested), m.active, m.state.lead, m.state.look);
        // 1. limits.
        if (m.fine_x > 15) fail(where() + ": fine X " + std::to_string(m.fine_x));
        if (s.per_life.follow.fine_scroll > 15) fail(where() + ": FineScroll " + std::to_string(s.per_life.follow.fine_scroll));
        if (static_cast<int>(s.camera.camera_col) > right_limit(s) && s.per_life.follow.scroll_follow_gate == 0)
            fail(where() + ": CameraCol " + std::to_string(s.camera.camera_col) + " past the right limit " + std::to_string(right_limit(s)));
        if (static_cast<int>(s.camera.camera_col) == right_limit(s) && m.fine_x != 0) fail(where() + ": fine X at the right limit");
        if (static_cast<int>(s.camera.camera_row) > down_limit(s)) fail(where() + ": CameraRow past the down limit");
        if (!modern_on) {
            if (m.active || m.fine_x != 0) fail(where() + ": the modern camera without the request");
        } else if (!m.active) {
            if (m.fine_x != 0) fail(where() + ": fine X with the camera off");
        }
        const bool cut = cut_pending || game->scene().game.camera_cut != CameraCut::None;
        cut_pending = false;
        if (m.active) {
            // 2. the start.
            const bool controlled = s.per_life.follow.scroll_follow_gate == 0 && s.flow.nested == SequenceKind::None && !s.per_life.outcome.respawn.running() &&
                                    s.per_life.outcome.game_end == GameEnd::None && s.per_life.outcome.level_end == LevelEnd::None && !s.slots.player.is_free();
            const bool in_x = px - cam_x >= 0 && px - cam_x < vw;
            // The feet: the body (32 rows above them) in the picture, or the camera at its lowest.
            const bool in_y = py - cam_y >= 8 && (py - cam_y <= vh + 24 || static_cast<int>(s.camera.camera_row) >= down_limit(s));
            if (!start_checked) {
                start_checked = true;
                if (!in_x || !in_y)
                    fail(where() + ": the level starts with the player outside the picture (" + std::to_string(px - cam_x) + ", " + std::to_string(py - cam_y) + ")");
            }
            // 3. the player in the picture, bounded motion.
            if (controlled && phase != Phase::Drop) {
                if (s.live.header.level_flags.follows_horizontally()) {
                    ++tot.checked_x;
                    if (!in_x) fail(where() + ": the player outside the picture in X (" + std::to_string(px - cam_x) + ")");
                }
                if (!s.live.header.level_flags.view_sinks()) {
                    ++tot.checked_y;
                    if (!in_y) fail(where() + ": the player outside the picture in Y (" + std::to_string(py - cam_y) + ")");
                }
            }
            if (!cut) {
                const int dx = std::abs(cam_x - prev_x), dy = std::abs(cam_y - prev_y);
                tot.max_dx = std::max(tot.max_dx, dx);
                tot.max_dy = std::max(tot.max_dy, dy);
                if (dx > kMaxStep || dy > kMaxStep)
                    fail(where() + ": the camera jumped by " + std::to_string(cam_x - prev_x) + ", " + std::to_string(cam_y - prev_y));
            }
        }
        prev_x = cam_x;
        prev_y = cam_y;
        // 6. weapons and spawning objects.
        for (unsigned slot = kSlotPlayer + 1; slot < kSlotDust0; ++slot) {
            const SlotHeader& h = s.slots.header(slot);
            if (!h.is_free()) {
                weapon_live[slot] = true;
                weapon_sx[slot] = static_cast<i16>(h.x) - cam_x;
            } else if (weapon_live[slot]) {
                weapon_live[slot] = false;
                const int sx = weapon_sx[slot];
                if (sx < 16 || sx >= vw - 16) ++tot.weapons_edge;
                else ++tot.weapons_inside;
            }
        }
        for (unsigned slot = kSlotCreature0; slot < kSlotPool0; ++slot) {
            const SlotHeader& h = s.slots.header(slot);
            if (!h.is_free() && !creature_live[slot]) {
                // A child spawned at its entity's point by a kind IsInCameraWindow decides (1..9
                // and 11: the spawn-when-visible kinds and the fixed child), not moved since.
                const CreatureSlot& ch = s.slots.creatures[slot - kSlotCreature0];
                const assets::Spawner& e = s.live.spawners.records[ch.owner.index];
                const int kind = e.kind & 0x7F;
                if (ch.x == e.x && ((kind >= 1 && kind <= 9) || kind == 11)) {
                    const int x = static_cast<i16>(h.x);
                    const int out = std::max(cam_x - x, x - (cam_x + vw));
                    ++tot.wakes;
                    tot.max_wake = std::max(tot.max_wake, out);
                    if (!cut && out > kWakeReach) fail(where() + ": an object wakes " + std::to_string(out) + " px outside the window");
                }
            }
            creature_live[slot] = !h.is_free();
        }
    }

    void execute() {
        Game::Options go;
        // Beginner mode ends before levels 8 and 9 (the CASTLE picture): those start in expert mode.
        go.direct_start = Game::DirectStart{static_cast<u8>(sc.level), sc.level == 8 || sc.level == 9};
        go.wide_simulation_width = sc.sim_width;
        go.collect_scenes = true;
        go.modern_camera = modern_on;
        lcg = static_cast<unsigned>(sc.level * 7919 + sc.sim_width + sc.cave);
        go.observer = [&](const FlowEvent& e, const Game&) {
            if (e.kind == FlowEventKind::LevelStart) {
                if (started && sc.exit) phase = Phase::Done;
                started = true;
                cut_pending = true;
            }
            if (e.kind == FlowEventKind::Respawn) {
                ++respawns;
                cut_pending = true;
            }
            if (e.kind == FlowEventKind::SequenceBegin) cut_pending = true;
            if (!started) return;
            if (e.kind == FlowEventKind::TickBegin && phase != Phase::Done) step(game->debug_state());
            if (e.kind == FlowEventKind::TickEnd) check(game->state());
        };
        Game g(store, GameConfig{}, std::move(go));
        game = &g;
        try {
            for (int k = 0; k < 20000 && phase != Phase::Done; ++k) {
                g.advance(LogicalDuration::from_ns(10'000'000));
                g.take_scenes();
                g.take_audio();
            }
            for (int k = 0; k < 300; ++k) {   // the exit sequence or the last ticks
                g.advance(LogicalDuration::from_ns(10'000'000));
                g.take_scenes();
                g.take_audio();
            }
        } catch (const UnreachableQuirk& q) {
            fail(where() + ": unreachable_quirk: " + q.what());
        }
        if (phase != Phase::Done) fail(where() + ": the script did not finish");
    }
};

}  // namespace

int main(int argc, char** argv) {
    std::string dir;
    int trace_level = -1;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--trace" && i + 1 < argc) trace_level = std::atoi(argv[++i]);
        else if (a == "--off") modern_on = false;
        else dir = a;
    }
    if (dir.empty())
        if (const char* e = std::getenv("PRE2_GAME_DATA")) dir = e;
    if (dir.empty() || !std::filesystem::exists(dir)) {
        std::printf("no game data (argument or PRE2_GAME_DATA)\n");
        return 2;
    }
    assets::FolderSource source(dir);
    assets::AssetStore store(source);

    std::vector<Scenario> scenarios;
    for (int level = 0; level < 16; ++level)
        for (u16 w : {u16{kClassicViewWidth}, u16{640}}) {
            Scenario s;
            s.name = "start" + std::to_string(level) + "_" + std::to_string(w);
            s.level = level;
            s.sim_width = w;
            s.settle_only = 40;
            scenarios.push_back(s);
        }
    for (int level : {0, 1, 4, 7, 0x0D, 5, 9})
        for (u16 w : {u16{kClassicViewWidth}, u16{464}, u16{640}}) {
            Scenario s;
            s.name = "play" + std::to_string(level) + "_" + std::to_string(w);
            s.level = level;
            s.sim_width = w;
            s.exit = level == 0 || level == 4;
            scenarios.push_back(s);
        }
    for (int cave : {1, 2})
        for (u16 w : {u16{kClassicViewWidth}, u16{640}}) {
            Scenario s;
            s.name = std::string(cave == 1 ? "locked_room" : "free_cave") + "_" + std::to_string(w);
            s.level = 1;
            s.sim_width = w;
            s.cave = cave;
            s.random_ticks = 60;
            scenarios.push_back(s);
        }
    {
        Scenario s;   // level 5: the tower's lower encounter (its cave arrival and the boss)
        s.name = "level5_cave_320";
        s.level = 5;
        s.cave = 2;
        s.random_ticks = 60;
        scenarios.push_back(s);
    }

    Totals tot;
    for (const Scenario& sc : scenarios) {
        Run r(store, sc, sc.level == trace_level, tot);
        r.execute();
    }
    std::printf("%zu runs, %ld ticks; the player checked in the picture in %ld (X) / %ld (Y) ticks; largest step %d, %d px\n", scenarios.size(), tot.ticks,
                tot.checked_x, tot.checked_y, tot.max_dx, tot.max_dy);
    std::printf("caves %ld, respawns %ld, exits %ld, toggles %ld; weapons freed at the edge %ld, inside (hits) %ld; objects appearing %ld, at most %d px outside\n",
                tot.caves, tot.respawns, tot.exits, tot.toggles, tot.weapons_edge, tot.weapons_inside, tot.wakes, tot.max_wake);
    if (modern_on && (tot.checked_x == 0 || tot.caves == 0 || tot.respawns == 0 || tot.toggles == 0 || tot.wakes == 0)) fail("the runs check nothing");
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("PASS\n");
    return 0;
}
