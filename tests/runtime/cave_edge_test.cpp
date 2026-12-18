// A locked cave (a cave arrival with a nonzero follow gate) is the authored 320 screen with a
// fixed camera. A platform that carries the player out of its right edge kills him (the
// original's out-of-view rule: the player's column more than 20 from the camera's), and the
// checkpoint restart that follows releases the camera.
//
// The TRUE WIDESCREEN SIMULATION must play such a room exactly as the classic simulation does,
// and its view must return to the level's main region when the life restarts:
//
//   (a) classic: the ride ends in a death past the screen's right edge;
//   (b) each wide width: the same death (same tick after the landing, same player X, same
//       camera), the view's region is the main one after the restart, and in the thirty seconds
//       after it the player, left standing at the checkpoint, loses as many lives as in the
//       classic simulation (the checkpoint is put at the room's door in the level, away from the
//       room's screen: with the room's region kept, every restart there cost a life at once).
//   (c) random play inside every locked cave, at each wide width: player, camera, lives, energy,
//       score and the random seed equal the classic simulation's at every tick until the player
//       dies or leaves the room.
//
// Usage: pre2-cave-edge-test [game-data-folder] (default: $PRE2_GAME_DATA). Exit 0 = pass,
// 1 = failure, 2 = no data.
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <variant>
#include <vector>

#include "assets/source.hpp"
#include "assets/store.hpp"
#include "core/logical_time.hpp"
#include "game/state.hpp"
#include "game/view.hpp"
#include "runtime/game.hpp"

namespace {

using namespace pre2;

int failures = 0;
bool verbose = false;
void check(bool ok, const char* what, int level, int rec, unsigned width) {
    if (!ok && ++failures <= 30) std::printf("FAIL level %d cave %d width %u: %s\n", level, rec, width, what);
}

struct Outcome {
    bool locked = false;      // the record is a locked cave
    bool entered = false, landed = false, died = false;
    int ride_ticks = 0;       // ticks from the landing to the death
    u16 death_x = 0, death_camera = 0;
    int later_deaths = 0;     // lives lost in the ten seconds after the restart
    bool main_region_after = false;
    bool trapped = false;
};

// One run: level `level`, cave record `rec`, the first directional terrain entity on its screen.
Outcome run(const assets::AssetStore& store, int level, int rec, u16 width) {
    Outcome o;
    enum class Phase { Settle, Enter, Board, Ride, After, Done } phase = Phase::Settle;
    int tick = 0, phase_tick = 0, lives = 0, platform = -1;
    u16 door = 0;   // the record's own source cell
    bool started = false;
    Game::Options go;
    go.direct_start = Game::DirectStart{static_cast<u8>(level), false};
    go.wide_simulation_width = width;
    Game* game = nullptr;
    go.observer = [&](const FlowEvent& e, const Game&) {
        if (e.kind == FlowEventKind::LevelStart) started = true;
        if (e.kind == FlowEventKind::SequenceBegin && phase == Phase::Ride) {
            // The death sequence begins: the state is still the one the player died in.
            o.death_x = as_unsigned(game->state().slots.player.x);
            o.death_camera = game->state().camera.camera_col;
        }
        if (e.kind == FlowEventKind::SequenceBegin && phase == Phase::After && verbose) {
            const GameState& d = game->state();
            std::printf("    later sequence at tick %d: player %u,%u camera %u,%u lives %u region %u\n", phase_tick,
                        static_cast<unsigned>(as_unsigned(d.slots.player.x)), static_cast<unsigned>(as_unsigned(d.slots.player.y)), static_cast<unsigned>(d.camera.camera_col),
                        static_cast<unsigned>(d.camera.camera_row), static_cast<unsigned>(d.game.lives), static_cast<unsigned>(d.view.region));
        }
        if (e.kind != FlowEventKind::TickBegin || !started || phase == Phase::Done) return;
        GameState& s = game->debug_state();
        const assets::CaveTrigger cave = s.live.cave_triggers[static_cast<std::size_t>(rec)];
        ++tick;
        ++phase_tick;
        const auto next = [&](Phase p) {
            phase = p;
            phase_tick = 0;
        };
        switch (phase) {
        case Phase::Settle:
            if (tick == 1) door = cave.source_tile;
            o.locked = door != assets::kCaveTriggerUnused && cave.gate != 0;
            if (!o.locked) next(Phase::Done);
            else if (tick >= 40) next(Phase::Enter);
            break;
        case Phase::Enter:
            if (s.per_life.follow.scroll_follow_gate == cave.gate) {
                o.entered = true;
                // The first platform that moves sideways on this screen.
                for (std::size_t k = 0; k < s.live.terrain_entities.size() && platform < 0; ++k) {
                    const assets::TerrainEntity& t = s.live.terrain_entities[k];
                    if (t.sprite == assets::kTerrainFree || t.falling()) continue;
                    const int rx = static_cast<int>(t.x) - s.camera.camera_col * 16, ry = static_cast<int>(t.y) - s.camera.camera_row * 16;
                    if (rx >= 0 && rx < 320 && ry >= 0 && ry < 176) platform = static_cast<int>(k);
                }
                if (verbose)
                    std::printf("  level %d cave %d width %u: camera %u,%u gate %u platform %d\n", level, rec, width,
                                static_cast<unsigned>(s.camera.camera_col), static_cast<unsigned>(s.camera.camera_row),
                                static_cast<unsigned>(cave.gate), platform);
                next(platform >= 0 ? Phase::Board : Phase::Done);
                break;
            }
            if (phase_tick > 60) {
                next(Phase::Done);
                break;
            }
            // The record's door is brought to the player (a teleport to the door would leave the
            // camera behind, which kills): its source cell becomes the cell the player stands
            // in, with the landing that arms the test. The game's own TryCaveTrigger then pans
            // the camera to the room and sets the gate.
            s.live.cave_triggers[static_cast<std::size_t>(rec)].source_tile =
                static_cast<u16>(((s.slots.player.y >> 4) & 0xFF) << 8 | ((s.slots.player.x >> 4) & 0xFF));
            s.per_life.player.landing_block_timer = 8;
            break;
        case Phase::Board: {
            if (s.per_life.player.on_platform != 0) {
                o.landed = true;
                s.game.lives = 9;   // enough to tell one more death from a death at every restart
                lives = s.game.lives;
                // The checkpoint is at the room's door in the level, as after a checkpoint
                // taken on the way in: away from the room's screen.
                s.level.checkpoint_x = static_cast<u16>((door & 0xFF) * 16 + 8);
                s.level.checkpoint_y = static_cast<u16>((door >> 8) * 16 + 8);
                next(Phase::Ride);
                break;
            }
            if (phase_tick > 40) {
                next(Phase::Done);
                break;
            }
            // Dropped onto the platform from just above it.
            const assets::TerrainEntity& t = s.live.terrain_entities[static_cast<std::size_t>(platform)];
            s.slots.player.x = t.x;
            s.slots.player.y = static_cast<u16>(t.y - 12);
            s.slots.player.vel_x = 0;
            s.slots.player.vel_y = 0x20;
            break;
        }
        case Phase::Ride:
            if (s.game.lives < lives) {
                o.died = true;
                o.ride_ticks = phase_tick;
                lives = s.game.lives;
                next(Phase::After);
            } else if (phase_tick > 3000) {
                next(Phase::Done);
            } else if (verbose && phase_tick % 4 == 1) {
                const assets::TerrainEntity& t = s.live.terrain_entities[static_cast<std::size_t>(platform)];
                std::printf("    ride %d: player %u,%u platform %u,%u on %u camera %u\n", phase_tick, static_cast<unsigned>(as_unsigned(s.slots.player.x)),
                            static_cast<unsigned>(as_unsigned(s.slots.player.y)), static_cast<unsigned>(as_unsigned(t.x)), static_cast<unsigned>(as_unsigned(t.y)),
                            static_cast<unsigned>(s.per_life.player.on_platform), static_cast<unsigned>(s.camera.camera_col));
            }
            break;
        case Phase::After:
            if (s.game.lives < lives) {
                ++o.later_deaths;
                lives = s.game.lives;
            }
            // Thirty seconds of play (24.3 ticks a second) after the death.
            if (phase_tick == 2) o.main_region_after = s.view.region == RegionKind::Main && s.per_life.follow.scroll_follow_gate == 0;
            if (phase_tick > 729) next(Phase::Done);
            break;
        case Phase::Done: break;
        }
    };
    try {
        Game g(store, GameConfig{}, std::move(go));
        game = &g;
        while (phase != Phase::Done && g.now() < LogicalDuration::from_ns(400'000'000'000LL)) {
            g.advance(LogicalDuration::from_ns(5'000'000));
            g.take_audio();
        }
    } catch (const std::exception& e) {
        o.trapped = true;
        std::printf("  level %d cave %d width %u: stopped: %s\n", level, rec, width, e.what());
    }
    return o;
}

// (c) Random play inside the room: one record per tick while the room's gate holds (the trace
// ends when the player dies or leaves).
struct Tick {
    u16 x, y, camera_col, camera_row, score, seed;
    u8 lives, energy;
    bool operator==(const Tick&) const = default;
};

constexpr u8 kKeyRight = 0x4D, kKeyLeft = 0x4B, kKeyUp = 0x48, kKeyDown = 0x50, kKeyFire = 0x39;

std::vector<Tick> random_play(const assets::AssetStore& store, int level, int rec, u16 width, unsigned seed) {
    std::vector<Tick> trace;
    int tick = 0, wait = 0;
    bool started = false, inside = false, done = false;
    unsigned lcg = seed * 2654435761u + 12345u;
    std::array<bool, 128> held{};
    Game::Options go;
    go.direct_start = Game::DirectStart{static_cast<u8>(level), false};
    go.wide_simulation_width = width;
    Game* game = nullptr;
    go.observer = [&](const FlowEvent& e, const Game&) {
        if (e.kind == FlowEventKind::LevelStart) started = true;
        if (e.kind != FlowEventKind::TickBegin || !started || done) return;
        GameState& s = game->debug_state();
        const assets::CaveTrigger cave = s.live.cave_triggers[static_cast<std::size_t>(rec)];
        if (++tick < 40) return;
        if (!inside) {
            if (s.per_life.follow.scroll_follow_gate == cave.gate) {
                inside = true;
            } else {
                if (++wait > 60) done = true;
                s.live.cave_triggers[static_cast<std::size_t>(rec)].source_tile =
                    static_cast<u16>(((s.slots.player.y >> 4) & 0xFF) << 8 | ((s.slots.player.x >> 4) & 0xFF));
                s.per_life.player.landing_block_timer = 8;
                return;
            }
        }
        if (s.per_life.follow.scroll_follow_gate != cave.gate || trace.size() >= 700) {
            done = true;
            return;
        }
        trace.push_back(Tick{as_unsigned(s.slots.player.x), as_unsigned(s.slots.player.y), s.camera.camera_col, s.camera.camera_row, s.game.score_low, s.rng.random_seed,
                             s.game.lives, s.life.energy});
        // A new set of keys every eight ticks: mostly a direction, often a jump, sometimes fire.
        if (trace.size() % 8 == 1) {
            lcg = lcg * 1664525u + 1013904223u;
            const unsigned r = lcg >> 16;
            std::array<bool, 128> want{};
            want[kKeyRight] = (r & 3) == 0 || (r & 3) == 1;
            want[kKeyLeft] = (r & 3) == 2;
            want[kKeyUp] = (r & 0x0C) == 0x0C;
            want[kKeyDown] = (r & 0x70) == 0x70;
            want[kKeyFire] = (r & 0x180) == 0x180;
            for (const u8 c : {kKeyRight, kKeyLeft, kKeyUp, kKeyDown, kKeyFire}) {
                if (want[c] == held[c]) continue;
                game->debug_keyboard_byte(want[c] ? c : static_cast<u8>(c | 0x80));
                held[c] = want[c];
            }
        }
    };
    try {
        Game g(store, GameConfig{}, std::move(go));
        game = &g;
        while (!done && g.now() < LogicalDuration::from_ns(120'000'000'000LL)) {
            g.advance(LogicalDuration::from_ns(5'000'000));
            g.take_audio();
        }
    } catch (const std::exception& e) {
        std::printf("  level %d cave %d width %u seed %u: stopped: %s\n", level, rec, static_cast<unsigned>(width), seed, e.what());
        ++failures;
    }
    return trace;
}

}  // namespace

int main(int argc, char** argv) {
    const char* env = std::getenv("PRE2_GAME_DATA");
    std::string dir = env ? env : "";
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "-v") verbose = true;
        else dir = argv[i];
    }
    if (dir.empty() || !std::filesystem::exists(dir)) {
        std::printf("no game data (pass a folder or set PRE2_GAME_DATA)\n");
        return 2;
    }
    assets::FolderSource source(dir);
    assets::AssetStore store(source);

    int rooms = 0, rides = 0;
    long played = 0;
    for (int level = 0; level < 16; ++level) {
        for (int rec = 0; rec < static_cast<int>(assets::kCaveTriggerCount); ++rec) {
            const Outcome classic = run(store, level, rec, 320);
            if (!classic.locked) continue;
            ++rooms;
            for (unsigned seed = 1; seed <= 4; ++seed) {
                const std::vector<Tick> a = random_play(store, level, rec, 320, seed);
                for (const u16 width : {u16{480}, u16{640}}) {
                    const std::vector<Tick> b = random_play(store, level, rec, width, seed);
                    std::size_t n = 0;
                    while (n < a.size() && n < b.size() && a[n] == b[n]) ++n;
                    played += static_cast<long>(n);
                    if (n == a.size() && n == b.size()) continue;
                    ++failures;
                    if (n < a.size() && n < b.size())
                        std::printf("FAIL level %d cave %d width %u seed %u: (c) differs from the classic simulation at tick %zu of %zu: "
                                    "player %u,%u / %u,%u camera %u / %u lives %u / %u energy %u / %u score %u / %u seed %04X / %04X\n",
                                    level, rec, static_cast<unsigned>(width), seed, n, a.size(), static_cast<unsigned>(a[n].x),
                                    static_cast<unsigned>(a[n].y), static_cast<unsigned>(b[n].x), static_cast<unsigned>(b[n].y),
                                    static_cast<unsigned>(a[n].camera_col), static_cast<unsigned>(b[n].camera_col),
                                    static_cast<unsigned>(a[n].lives), static_cast<unsigned>(b[n].lives), static_cast<unsigned>(a[n].energy),
                                    static_cast<unsigned>(b[n].energy), static_cast<unsigned>(a[n].score), static_cast<unsigned>(b[n].score),
                                    static_cast<unsigned>(a[n].seed), static_cast<unsigned>(b[n].seed));
                    else
                        std::printf("FAIL level %d cave %d width %u seed %u: (c) the room ends at tick %zu, classic at %zu\n", level, rec,
                                    static_cast<unsigned>(width), seed, b.size(), a.size());
                }
            }
            if (verbose)
                std::printf("level %d cave %d classic: entered %d landed %d died %d after %d ticks at x %u camera %u, later deaths %d\n", level,
                            rec, classic.entered, classic.landed, classic.died, classic.ride_ticks, static_cast<unsigned>(classic.death_x),
                            static_cast<unsigned>(classic.death_camera), classic.later_deaths);
            if (!classic.entered || !classic.landed || !classic.died) continue;   // no ride out of this room
            ++rides;
            check(!classic.trapped, "(a) the classic run stopped", level, rec, 320);
            check(classic.death_x >= static_cast<u16>((classic.death_camera + 21) * 16), "(a) the death is not past the screen's right edge", level,
                  rec, 320);
            check(classic.later_deaths < 8, "(a) a life lost at every restart", level, rec, 320);
            for (const u16 width : {u16{480}, u16{640}}) {
                const Outcome wide = run(store, level, rec, width);
                if (verbose)
                    std::printf("level %d cave %d width %u: entered %d landed %d died %d after %d ticks at x %u camera %u, later deaths %d, main region %d\n",
                                level, rec, static_cast<unsigned>(width), wide.entered, wide.landed, wide.died, wide.ride_ticks,
                                static_cast<unsigned>(wide.death_x), static_cast<unsigned>(wide.death_camera), wide.later_deaths,
                                wide.main_region_after);
                check(!wide.trapped, "(b) the run stopped", level, rec, width);
                check(wide.entered && wide.landed && wide.died, "(b) no ride or no death", level, rec, width);
                check(wide.ride_ticks == classic.ride_ticks && wide.death_x == classic.death_x && wide.death_camera == classic.death_camera,
                      "(b) the death differs from the classic simulation's", level, rec, width);
                check(wide.later_deaths == classic.later_deaths, "(b) lives lost after the restart differ from the classic simulation's", level,
                      rec, width);
                check(wide.main_region_after, "(b) the view is not the main region after the restart", level, rec, width);
            }
        }
    }
    std::printf("%d locked caves, %d with a platform ride out of the screen; %ld ticks of random play equal to the classic simulation\n",
                rooms, rides, played);
    if (rides == 0) {
        std::printf("FAIL no ride found: the test checks nothing\n");
        return 1;
    }
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("cave edge tests passed\n");
    return 0;
}
