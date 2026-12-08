// The follow camera (render/follow_camera.hpp) in real play through the presenter
// (render/presenter.hpp): a Game runs headless with scripted input on several levels, in the
// classic simulation (presented 320 and 468 wide) and in the widescreen simulation (464), and
// every publication is pushed into presenters that render at 72 pictures a second of logical
// time (level 0 also at 60, 120, 144 and 240). The script: run right, stop, a full jump from
// standing, turn and run left, short and full jumps while running, a bash while walking, the idle
// look-around (left and right held), a drop from above (a long fall), seeded random play, a death
// and the respawn, a locked cave brought to the player (as tests/runtime/cave_edge_test.cpp
// does), the exit sequence (forced, as tools/presenter_probe does).
//
// Checked:
//   1. rate independence: at common times the camera (Presenter::camera_debug) and the picture of
//      the 60, 72, 120, 144 and 240 Hz presenters are identical;
//   2. the camera window lies inside the coverage of the scene's lists and inside the region
//      (where each is at least as large as the view); a locked room, a level without horizontal
//      follow and a forced vertical scroll show the simulation's window (centred) on that axis;
//   3. drag exactness: in every picture between two views in which the camera moved by exactly
//      the player's displacement (no catch-up), the player's sprite is at the same screen pixel
//      relative to the camera as at both views; the player's screen position never moves against
//      his own motion while the input is constant, except while the camera glides or looks
//      around; a sprite that does not move is exactly on its tiles (anchor + raster = world);
//   4. a full jump from standing on flat ground moves the camera not at all, and the camera
//      comes to rest while the player stands still (30 views or more, not looking around);
//   5. object continuity: a sprite of a view A that lies inside the picture at the next view B's
//      camera and is missing in B is a genuine removal (its render slot is free or its
//      generation changed at B's pass, or its authored record is now shown by a slot); no id
//      vanishes inside the picture and comes back (a coverage hole). Removals inside the picture
//      but outside the simulation's window are counted per role (the simulation's rules tied to
//      its window);
//   6. the player's overlay (attached, slot 0) keeps the offset to the player's sprite that the
//      simulation placed it at, in every picture.
//
// Usage: pre2-camera-play-test [game-data-folder] [--shots DIR] (default: $PRE2_GAME_DATA).
// --shots writes PNGs of level 0 with the camera overlay. Exit 0 = pass, 1 = failure, 2 = no data.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "assets/source.hpp"
#include "assets/store.hpp"
#include "core/logical_time.hpp"
#include "game/pools.hpp"
#include "game/scene.hpp"
#include "game/state.hpp"
#include "render/camera_debug.hpp"
#include "render/faithful.hpp"
#include "render/follow_camera.hpp"
#include "render/presenter.hpp"
#include "render/regions.hpp"
#include "runtime/game.hpp"

namespace {

using namespace pre2;

int failures = 0;
void fail(const std::string& what) {
    if (++failures <= 60) std::printf("FAIL %s\n", what.c_str());
}

// ---- minimal PNG (stored deflate), as tools/presenter_probe ------------------------------------

u32 crc32(const u8* p, std::size_t n) {
    u32 c = ~0u;
    for (std::size_t i = 0; i < n; ++i) {
        c ^= p[i];
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}
void put32(std::vector<u8>& v, u32 x) {
    for (int s = 24; s >= 0; s -= 8) v.push_back(static_cast<u8>(x >> s));
}
void chunk(std::vector<u8>& out, const char* type, const std::vector<u8>& data) {
    put32(out, static_cast<u32>(data.size()));
    std::vector<u8> body(type, type + 4);
    body.insert(body.end(), data.begin(), data.end());
    out.insert(out.end(), body.begin(), body.end());
    put32(out, crc32(body.data(), body.size()));
}
bool write_png(const std::string& path, const render::RgbFrame& f) {
    std::vector<u8> raw;
    for (int y = 0; y < f.height; ++y) {
        raw.push_back(0);
        for (int x = 0; x < f.width; ++x) {
            const u32 c = f.xrgb[static_cast<std::size_t>(y * f.width + x)];
            raw.push_back(static_cast<u8>(c >> 16));
            raw.push_back(static_cast<u8>(c >> 8));
            raw.push_back(static_cast<u8>(c));
        }
    }
    std::vector<u8> z = {0x78, 0x01};
    for (std::size_t at = 0; at < raw.size();) {
        const std::size_t n = std::min<std::size_t>(raw.size() - at, 65535);
        z.push_back(at + n == raw.size() ? 1 : 0);
        z.push_back(static_cast<u8>(n));
        z.push_back(static_cast<u8>(n >> 8));
        z.push_back(static_cast<u8>(~n));
        z.push_back(static_cast<u8>(~n >> 8));
        z.insert(z.end(), raw.begin() + static_cast<std::ptrdiff_t>(at), raw.begin() + static_cast<std::ptrdiff_t>(at + n));
        at += n;
    }
    u32 a = 1, b = 0;
    for (u8 v : raw) {
        a = (a + v) % 65521;
        b = (b + a) % 65521;
    }
    put32(z, (b << 16) | a);
    std::vector<u8> png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    std::vector<u8> ihdr;
    put32(ihdr, static_cast<u32>(f.width));
    put32(ihdr, static_cast<u32>(f.height));
    ihdr.insert(ihdr.end(), {8, 2, 0, 0, 0});
    chunk(png, "IHDR", ihdr);
    chunk(png, "IDAT", z);
    chunk(png, "IEND", {});
    FILE* file = std::fopen(path.c_str(), "wb");
    if (!file) return false;
    const bool ok = std::fwrite(png.data(), 1, png.size(), file) == png.size();
    return std::fclose(file) == 0 && ok;
}

// ---- time grid ----------------------------------------------------------------------------------

// 720 steps a second: every rate (60, 72, 120, 144, 240) renders on whole steps, so the
// presenters meet at exactly the same logical times.
constexpr int kGrid = 720;
constexpr int kTrackStep = 10;                              // the tracks: 72 pictures a second
constexpr std::array<int, 4> kRateSteps = {12, 6, 5, 3};    // 60, 120, 144, 240
constexpr std::int64_t kGridStep = kUnitsPerSecond / kGrid;
LogicalTime grid_time(std::int64_t m) { return LogicalDuration{m / kGrid, (m % kGrid) * kGridStep}; }

// ---- the script ---------------------------------------------------------------------------------

constexpr u8 kKeyRight = 0x4D, kKeyLeft = 0x4B, kKeyUp = 0x48, kKeyDown = 0x50, kKeyFire = 0x39, kKeyF1 = 0x3B;

enum class Phase {
    Settle, RunRight, Stop, StandJump, RunLeft, RunJumps, Bash, Look, LookRelease, Drop, Random, Death, DeathWait,
    CaveDoor, CaveInside, CaveLeave, CaveLeaveWait, Exit, ExitWait, Done
};
const char* phase_name(Phase p) {
    static const char* const names[] = {"settle", "run right", "stop", "standing jump", "run left", "running jumps", "bash", "look",
                                        "look release", "drop", "random", "death", "death wait", "cave door", "cave", "cave leave",
                                        "cave leave wait", "exit", "exit wait", "done"};
    return names[static_cast<int>(p)];
}

struct Scenario {
    const char* name;
    int level;
    u16 sim_width;
    std::vector<int> widths;
    bool rates;      // also render at 60, 120, 144 and 240 Hz (the first width)
    bool cave;       // bring a locked cave to the player
    bool exit;       // force the exit sequence at the end
    bool shots;      // PNGs (with --shots)
    int random_ticks;
};

struct Script {
    Game* game = nullptr;
    const Scenario* sc = nullptr;
    Phase phase = Phase::Settle;
    int pt = 0;              // ticks in the phase
    long tick = 0;           // ticks since the level start
    std::array<bool, 128> held{};
    std::vector<long> key_changes;   // ticks at which the held keys changed
    unsigned lcg = 1;
    int cave_rec = -1;
    u8 cave_gate = 0;
    int respawns = 0, respawn_seen = 0;
    long gate_tick = -1;
    bool exit_started = false;

    void key(u8 code, bool down) {
        if (held[code] == down) return;
        game->debug_keyboard_byte(down ? code : static_cast<u8>(code | 0x80));
        held[code] = down;
        if (key_changes.empty() || key_changes.back() != tick) key_changes.push_back(tick);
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

    // One tick (FlowEventKind::TickBegin after the level start).
    void step(GameState& s) {
        ++tick;
        ++pt;
        if (tick == 1 && sc->cave) {
            for (std::size_t k = 0; k < s.live.cave_triggers.size(); ++k) {
                const assets::CaveTrigger& c = s.live.cave_triggers[k];
                if (c.source_tile != assets::kCaveTriggerUnused && c.gate != 0) {
                    cave_rec = static_cast<int>(k);
                    cave_gate = c.gate;
                    break;
                }
            }
        }
        s.game.lives = 9;
        switch (phase) {
        case Phase::Settle:
            keys(false, false, false, false, false);
            if (pt >= 40) next(Phase::RunRight);
            break;
        case Phase::RunRight:
            keys(false, true, false, false, false);
            if (pt >= 70) next(Phase::Stop);
            break;
        case Phase::Stop:
            keys(false, false, false, false, false);
            if (pt >= 34) next(Phase::StandJump);
            break;
        case Phase::StandJump:
            keys(false, false, pt <= 14, false, false);
            if (pt >= 44) next(Phase::RunLeft);
            break;
        case Phase::RunLeft:
            keys(true, false, false, false, false);
            if (pt >= 50) next(Phase::RunJumps);
            break;
        case Phase::RunJumps: {
            const bool up = (pt >= 10 && pt < 13) || (pt >= 30 && pt < 44) || (pt >= 55 && pt < 58) || (pt >= 75 && pt < 89);
            keys(false, true, up, false, false);
            if (pt >= 100) next(Phase::Bash);
            break;
        }
        case Phase::Bash:
            keys(false, true, false, false, pt % 8 < 4);
            if (pt >= 36) next(Phase::Look);
            break;
        case Phase::Look:
            keys(true, true, false, false, false);
            if (pt >= 45) next(Phase::LookRelease);
            break;
        case Phase::LookRelease:
            keys(false, false, false, false, false);
            if (pt >= 30) next(Phase::Drop);
            break;
        case Phase::Drop:
            keys(false, false, false, false, false);
            if (pt == 1) {
                // Lifted 160 pixels: a fall back down (the drop of a long fall wherever the level
                // has open space above the player).
                s.slots.player.y = static_cast<u16>(s.slots.player.y - 160);
                s.slots.player.vel_y = 0;
            }
            if (pt >= 60) next(Phase::Random);
            break;
        case Phase::Random:
            random_keys();
            if (pt >= sc->random_ticks) next(Phase::Death);
            break;
        case Phase::Death:
            keys(false, false, false, false, false);
            key(kKeyF1, pt <= 3);
            respawn_seen = respawns;
            if (pt > 3) next(Phase::DeathWait);
            break;
        case Phase::DeathWait:
            key(kKeyF1, false);
            if (respawns > respawn_seen && gate_tick < 0) gate_tick = tick;
            if ((gate_tick >= 0 && tick - gate_tick >= 40) || pt > 400) {
                gate_tick = -1;
                next(cave_rec >= 0 ? Phase::CaveDoor : sc->exit ? Phase::Exit : Phase::Done);
            }
            break;
        case Phase::CaveDoor:
            keys(false, false, false, false, false);
            if (s.per_life.scroll_follow_gate == cave_gate) {
                next(Phase::CaveInside);
                break;
            }
            if (pt > 60) {
                next(sc->exit ? Phase::Exit : Phase::Done);
                break;
            }
            // The record's door is brought to the player: its source cell becomes his cell
            // (cave_edge_test); the game's own TryCaveTrigger does the rest.
            s.live.cave_triggers[static_cast<std::size_t>(cave_rec)].source_tile =
                static_cast<u16>(((s.slots.player.y >> 4) & 0xFF) << 8 | ((s.slots.player.x >> 4) & 0xFF));
            s.per_life.landing_block_timer = 8;
            break;
        case Phase::CaveInside:
            random_keys();
            if (pt >= 120) next(Phase::CaveLeave);
            break;
        case Phase::CaveLeave:
            keys(false, false, false, false, false);
            key(kKeyF1, pt <= 3);
            respawn_seen = respawns;
            if (pt > 3) next(Phase::CaveLeaveWait);
            break;
        case Phase::CaveLeaveWait:
            key(kKeyF1, false);
            if (respawns > respawn_seen && gate_tick < 0) gate_tick = tick;
            if ((gate_tick >= 0 && tick - gate_tick >= 40) || pt > 400) next(sc->exit ? Phase::Exit : Phase::Done);
            break;
        case Phase::Exit:
            keys(false, false, false, false, false);
            s.per_life.level_end_mode = 1;
            exit_started = true;
            next(Phase::ExitWait);
            break;
        case Phase::ExitWait:
        case Phase::Done: break;
        }
    }
    bool input_changed(long from, long to) const {
        for (long t : key_changes)
            if (t > from && t <= to) return true;
        return false;
    }
};

// ---- what the simulation had at a pass -----------------------------------------------------------

struct SlotSnap {
    bool free = true;
    u32 gen = 0;
};
struct PassInfo {
    Phase phase = Phase::Done;
    int pt = 0;
    long tick = 0;
    std::vector<SlotSnap> slots;   // by slot number
};

// ---- roles of render slots (for the removal counts) ---------------------------------------------

const char* role(u16 slot) {
    if (slot >= kMarginSlotBase) return "record";
    if (slot == kSlotAttack) return "overlay";
    if (slot == kSlotPlayer) return "player";
    if (slot < kSlotTrail0) return "weapon";
    if (slot < kSlotChild0) return "trail";
    if (slot < kSlotPool0) return "child";
    if (slot < kSlotDrawList0) return "particle";
    if (slot < kSlotPopup0) return "source";
    if (slot < kSlotTerrain0) return "popup";
    if (slot < 98) return "terrain";
    if (slot < kSlotGauge0) return "boss";
    if (slot < kSlotCount) return "gauge";
    if (slot < kSlotWideParticle0) return "child";
    if (slot < kSlotWideDrawList0) return "particle";
    if (slot < kSlotWidePopup0) return "source";
    if (slot < kSlotWideTerrain0) return "popup";
    return "terrain";
}

// ---- per presentation width ----------------------------------------------------------------------

struct ViewCamera {
    render::FollowState st;
    double subject_x = 0, subject_y = 0;
    bool grounded = false;
    bool have_pass = false;   // the script's phase at the view's pass is known
    Phase phase = Phase::Done;
    int pt = 0;
    bool sim_axis_x = false, sim_axis_y = false, transition = false;
    int look = 0;             // CameraSubject::look
};

struct Totals {
    long pictures = 0, views = 0, drag_x = 0, drag_y = 0, drag_fail = 0, backwards = 0, backwards_excused = 0, tiles = 0, tile_fail = 0,
         coverage = 0, coverage_fail = 0, attached = 0, attached_bash = 0, attached_fail = 0, jumps = 0, jumps_skipped = 0, rests = 0,
         pairs = 0, holes = 0, unexplained = 0, record_gone = 0, handoffs = 0, removed_inside = 0, rate_times = 0, rate_fail = 0, falls = 0;
    std::map<std::string, long> outside_sim;   // removals inside the picture, outside the simulation's window, per role
};

struct Track {
    int width = 0;
    std::unique_ptr<render::Presenter> p;
    render::RgbFrame frame;
    std::map<long, ViewCamera> cameras;  // by view index: the follow state of each view shown
    // jitter
    bool have_prev = false;
    int prev_anchor = 0;
    double prev_subject = 0;
    // continuity
    std::map<u32, long> missing;         // id -> view index at which it went missing inside the picture
    std::set<std::string> shot_done;
    Totals t;
};

// A simulation view by its framing (the reveal after a wipe keeps the step but not the camera).
struct ViewRec {
    u32 frame = 0, step = 0, epoch = 0;
    i32 cam_x = 0, cam_y = 0;
    CameraCut cut = CameraCut::None;
    std::shared_ptr<const Scene> scene;
    long index = 0;
};

// ---- the run ------------------------------------------------------------------------------------

struct Run {
    const assets::AssetStore& store;
    const render::PresenterAssets& pa;
    const Scenario& sc;
    std::string shots_dir;
    std::deque<ViewRec> views;
    long view_count = 0;
    std::map<u32, PassInfo> passes;
    std::vector<Track> tracks;
    std::array<std::unique_ptr<render::Presenter>, 4> rate_p;   // kRateSteps (width of the first track)
    render::RgbFrame rate_frame;
    Script script;
    Totals rate_totals;

    Run(const assets::AssetStore& st, const render::PresenterAssets& p, const Scenario& s, std::string shots)
        : store(st), pa(p), sc(s), shots_dir(std::move(shots)) {}

    const ViewRec* find_view(const render::CameraDebug& d) const {
        for (auto it = views.rbegin(); it != views.rend(); ++it)
            if (it->step == d.sim_step && it->frame == d.sim_frame && it->epoch == d.level_epoch && it->cam_x == d.sim.x0 && it->cam_y == d.sim.y0)
                return &*it;
        return nullptr;
    }
    const PassInfo* pass(u32 step) const {
        const auto it = passes.find(step);
        return it == passes.end() ? nullptr : &it->second;
    }

    void record(const Scene& s) {
        if (s.kind != SceneKind::Gameplay) return;
        if (!views.empty() && views.back().frame == s.sim_frame && views.back().step == s.sim_step && views.back().epoch == s.level_epoch &&
            views.back().cam_x == s.game.camera_x && views.back().cam_y == s.game.camera_y && views.back().cut == s.game.camera_cut)
            return;
        ViewRec v{s.sim_frame, s.sim_step, s.level_epoch, s.game.camera_x, s.game.camera_y, s.game.camera_cut, std::make_shared<const Scene>(s), view_count++};
        views.push_back(std::move(v));
        while (views.size() > 300) views.pop_front();
    }

    void push(const Scene& s, LogicalTime at) {
        for (Track& tr : tracks) tr.p->push(s, at);
        for (auto& p : rate_p)
            if (p) p->push(s, at);
        record(s);
    }

    render::PresenterSettings settings(int width) const {
        render::PresenterSettings s;
        s.width = width;
        s.interpolation = true;
        s.smooth_camera = true;
        s.smooth_transitions = true;
        s.smooth_fades = true;
        return s;
    }

    void picture(Track& tr, LogicalTime at);
    void continuity(Track& tr, const ViewRec& a, const ViewRec& b, const ViewCamera& cam);
    void view_checks(Track& tr);
    void shoot(Track& tr, const std::string& name);
    void execute();
};

void Run::shoot(Track& tr, const std::string& name) {
    if (shots_dir.empty() || !sc.shots || tr.shot_done.count(name)) return;
    tr.shot_done.insert(name);
    render::RgbFrame f = tr.frame;
    render::draw_camera_debug(tr.p->camera_debug(), f);
    const std::string path = shots_dir + "/" + sc.name + "_" + std::to_string(tr.width) + "_" + name + ".png";
    if (!write_png(path, f)) std::printf("  cannot write %s\n", path.c_str());
    else std::printf("  wrote %s\n", path.c_str());
}

// The checks of one picture of a track's (72 Hz) presenter.
void Run::picture(Track& tr, LogicalTime at) {
    tr.p->render(at, settings(tr.width), tr.frame);
    const render::CameraDebug& d = tr.p->camera_debug();
    if (!d.gameplay) {
        tr.have_prev = false;
        return;
    }
    ++tr.t.pictures;
    const ViewRec* shown = find_view(d);
    const Scene* scene = shown ? shown->scene.get() : nullptr;
    const bool transition = scene && scene->transition.kind != TransitionKind::None;
    const PassInfo* pi = pass(d.sim_step);
    if (d.follow && shown && !tr.cameras.count(shown->index)) {
        ViewCamera vc{d.to, static_cast<double>(scene->game.subject.x), static_cast<double>(scene->game.subject.y), scene->game.subject.grounded,
                      pi != nullptr, pi ? pi->phase : Phase::Done, pi ? pi->pt : 0, false, false, transition};
        const render::FollowView fv = render::follow_view(*scene, d.view_w, d.view_h);
        vc.sim_axis_x = fv.sim_axis_x;
        vc.sim_axis_y = fv.sim_axis_y;
        vc.look = scene->game.subject.look;
        tr.cameras[shown->index] = vc;
        ++tr.t.views;
        // Continuity with the view before it.
        if (shown) {
            for (auto it = views.rbegin(); it != views.rend(); ++it)
                if (&*it == shown && std::next(it) != views.rend()) {
                    continuity(tr, *std::next(it), *shown, vc);
                    break;
                }
        }
    }

    // Shots.
    if (pi && pi->phase == Phase::RunRight && pi->pt == 50) shoot(tr, "run_right");
    if (pi && pi->phase == Phase::StandJump && pi->pt == 9) shoot(tr, "jump_peak");
    if (d.follow && d.to.fall_line < render::kAirBottom - 12) shoot(tr, "fall");
    if (pi && pi->phase == Phase::CaveInside && pi->pt == 20) shoot(tr, "cave");
    if (scene && scene->transition.kind == TransitionKind::Iris && scene->transition.step >= 24) shoot(tr, "iris");
    if (d.follow && d.to.fall_line < render::kAirBottom - 12) ++tr.t.falls;

    const render::CameraDebugSprite* player = nullptr;
    const render::CameraDebugSprite* overlay = nullptr;
    for (const render::CameraDebugSprite& s : d.sprites) {
        if (s.screen_space) continue;
        if (s.slot == kSlotPlayer && !player) player = &s;
        if (s.attached && !overlay) overlay = &s;
        // A sprite that does not move is exactly on its tiles.
        if (!s.moved) {
            ++tr.t.tiles;
            if (s.anchor_x + d.raster_x != s.world_x || s.anchor_y + d.raster_y != s.world_y) {
                ++tr.t.tile_fail;
                fail(std::string(sc.name) + " w" + std::to_string(tr.width) + ": a still sprite off its tiles, slot " + std::to_string(s.slot) +
                     " at t=" + std::to_string(at.seconds()));
            }
        }
    }

    // 6. The overlay keeps the offset the simulation gave it.
    if (player && overlay) {
        ++tr.t.attached;
        if (pi && pi->phase == Phase::Bash) ++tr.t.attached_bash;
        if (overlay->x - player->x != overlay->screen_x - player->screen_x || overlay->y - player->y != overlay->screen_y - player->screen_y) {
            ++tr.t.attached_fail;
            fail(std::string(sc.name) + " w" + std::to_string(tr.width) + ": the overlay moved against the player at t=" + std::to_string(at.seconds()));
        }
    }

    if (!d.follow) {
        tr.have_prev = false;
        return;
    }

    // 2. The camera window inside the coverage and the region; the simulation's axes.
    if (scene && !transition) {
        ++tr.t.coverage;
        const render::AuthoredRegion region = render::region_for_view(*scene);
        const GameplayScene& g = scene->game;
        const double x0 = d.camera_x, x1 = d.camera_x + d.view_w, y0 = d.camera_y, y1 = d.camera_y + d.view_h;
        bool ok = true;
        if (d.coverage.x1 - d.coverage.x0 >= d.view_w && (x0 < d.coverage.x0 || x1 > d.coverage.x1)) ok = false;
        if (d.coverage.y1 - d.coverage.y0 >= d.view_h && (y0 < d.coverage.y0 || y1 > d.coverage.y1)) ok = false;
        if (d.bounds.x1 - d.bounds.x0 >= d.view_w && (x0 < d.bounds.x0 || x1 > d.bounds.x1)) ok = false;
        if (d.bounds.y1 - d.bounds.y0 >= d.view_h && (y0 < d.bounds.y0 || y1 > d.bounds.y1)) ok = false;
        if (!d.camera_interpolated) {
            const int sim_w = std::max<int>(g.view_width, kViewWidth);
            if ((region.fixed_screen || (g.level_flags & 2)) && d.camera_x != g.camera_x - (d.view_w - sim_w) / 2) ok = false;
            if ((region.fixed_screen || (g.level_flags & 4)) && d.camera_y != g.camera_y - (d.view_h - kViewHeight) / 2) ok = false;
        }
        if (!ok) {
            ++tr.t.coverage_fail;
            char buf[300];
            std::snprintf(buf, sizeof buf, "%s w%d: camera %.2f,%.2f outside its limits (coverage %d..%d x %d..%d, bounds %d..%d x %d..%d) at t=%.4f",
                          sc.name, tr.width, d.camera_x, d.camera_y, d.coverage.x0, d.coverage.x1, d.coverage.y0, d.coverage.y1, d.bounds.x0,
                          d.bounds.x1, d.bounds.y0, d.bounds.y1, at.seconds());
            fail(buf);
        }
    }

    // 3. Drag exactness.
    const render::FollowState& a = d.from;
    const render::FollowState& b = d.to;
    if (player && d.camera_interpolated && a.valid && b.valid && a.has_subject && b.has_subject && player->moved) {
        if (b.catch_x == 0 && b.x != a.x && b.subject_x - b.x == a.subject_x - a.x) {
            ++tr.t.drag_x;
            if (player->anchor_x != static_cast<int>(a.subject_x - a.x)) {
                ++tr.t.drag_fail;
                fail(std::string(sc.name) + " w" + std::to_string(tr.width) + ": dragged player off his pixel (x) at t=" + std::to_string(at.seconds()));
            }
        }
        if (b.catch_y == 0 && b.y != a.y && b.subject_y - b.y == a.subject_y - a.y) {
            ++tr.t.drag_y;
            if (player->anchor_y - d.shake != static_cast<int>(a.subject_y - a.y)) {
                ++tr.t.drag_fail;
                fail(std::string(sc.name) + " w" + std::to_string(tr.width) + ": dragged player off his pixel (y) at t=" + std::to_string(at.seconds()));
            }
        }
    }
    // No motion against the player's own while the input is constant.
    if (player && scene && !transition) {
        const PassInfo* pa_ = pass(d.sim_step);
        const bool steady = pa_ && !script.input_changed(pa_->tick - 8, pa_->tick) && pa_->phase != Phase::Drop && pa_->phase != Phase::Settle;
        if (tr.have_prev && steady) {
            const double dw = d.subject_x - tr.prev_subject;
            const int ds = player->anchor_x - tr.prev_anchor;
            if ((dw > 0 && ds < 0) || (dw < 0 && ds > 0)) {
                const bool excused = a.catch_x != 0 || b.catch_x != 0 || a.look != 0 || b.look != 0 || !d.camera_interpolated;
                if (excused) {
                    ++tr.t.backwards_excused;
                } else {
                    ++tr.t.backwards;
                    fail(std::string(sc.name) + " w" + std::to_string(tr.width) + ": the player moved backwards on screen at t=" + std::to_string(at.seconds()));
                }
            }
        }
        tr.have_prev = true;
        tr.prev_anchor = player->anchor_x;
        tr.prev_subject = d.subject_x;
    } else {
        tr.have_prev = false;
    }
}

constexpr long kComeback = 24;   // views

// 5. Object continuity between consecutive views A, B.
void Run::continuity(Track& tr, const ViewRec& va, const ViewRec& vb, const ViewCamera& cam) {
    const Scene& A = *va.scene;
    const Scene& B = *vb.scene;
    if (!A.game.world_valid() || !B.game.world_valid() || A.level_epoch != B.level_epoch || B.game.camera_cut != CameraCut::None ||
        A.transition.kind != TransitionKind::None || B.transition.kind != TransitionKind::None || !pa.sprites)
        return;
    const PassInfo* snap = pass(B.sim_step);
    if (!snap || snap->slots.empty()) return;
    ++tr.t.pairs;
    const int ph = kViewHeight;
    const render::WorldRect bounds = render::region_for_view(B).bounds;
    const i32 wx0 = std::max<i32>(static_cast<i32>(std::ceil(cam.st.x)), bounds.x0), wx1 = std::min<i32>(static_cast<i32>(std::floor(cam.st.x)) + tr.width, bounds.x1);
    const i32 wy0 = std::max<i32>(static_cast<i32>(std::ceil(cam.st.y)), bounds.y0), wy1 = std::min<i32>(static_cast<i32>(std::floor(cam.st.y)) + ph, bounds.y1);
    const i32 sx0 = B.game.camera_x, sx1 = sx0 + B.game.view_width, sy0 = B.game.camera_y, sy1 = sy0 + B.game.view_height;
    std::set<u32> ids;
    for (const SceneSprite& s : B.game.sprites) ids.insert(s.id);
    // Comebacks: an id missing inside the picture that is back within a second (later the game
    // may have spawned the same record again).
    for (auto it = tr.missing.begin(); it != tr.missing.end();) {
        if (vb.index - it->second > kComeback) {
            it = tr.missing.erase(it);
        } else if (ids.count(it->first)) {
            ++tr.t.holes;
            fail(std::string(sc.name) + " w" + std::to_string(tr.width) + ": sprite id " + std::to_string(it->first) + " vanished inside the picture and came back (" +
                 std::to_string(vb.index - it->second) + " views)");
            it = tr.missing.erase(it);
        } else {
            ++it;
        }
    }
    for (const SceneSprite& s : A.game.sprites) {
        if (s.screen_space || s.frame >= pa.sprites->frame_count() || ids.count(s.id)) continue;
        const i32 x0 = s.screen_x + A.game.camera_x, y0 = s.screen_y - A.game.shake_rows + A.game.camera_y;
        const i32 x1 = x0 + pa.sprites->width(s.frame), y1 = y0 + pa.sprites->height(s.frame);
        if (x0 < wx0 || x1 > wx1 || y0 < wy0 || y1 > wy1) continue;   // not wholly inside the picture
        const bool outside_sim = x1 <= sx0 || x0 >= sx1 || y1 <= sy0 || y0 >= sy1;
        if (s.slot >= kMarginSlotBase) {
            bool handoff = false;
            for (const SceneSprite& q : B.game.sprites) handoff = handoff || (s.object && q.object == s.object);
            if (handoff) {
                ++tr.t.handoffs;
                continue;
            }
            ++tr.t.record_gone;
            tr.missing[s.id] = vb.index;
            if (outside_sim) ++tr.t.outside_sim["record"];
            continue;
        }
        const SlotSnap sn = s.slot < snap->slots.size() ? snap->slots[s.slot] : SlotSnap{};
        if (!sn.free && sn.gen == s.gen) {
            ++tr.t.unexplained;
            fail(std::string(sc.name) + " w" + std::to_string(tr.width) + ": slot " + std::to_string(s.slot) +
                 " is occupied with the same identity but missing from the view");
            continue;
        }
        ++tr.t.removed_inside;
        tr.missing[s.id] = vb.index;
        if (outside_sim) ++tr.t.outside_sim[role(s.slot)];
    }
}

// 4. Per-view properties of the run (after it): the standing jump and the rest.
void Run::view_checks(Track& tr) {
    // Views in order with their phase.
    std::vector<const ViewCamera*> vs;
    for (const auto& [index, cam] : tr.cameras)
        if (cam.have_pass) vs.push_back(&cam);
    // The standing jump: from its first view to the landing (plus a few views) the camera does
    // not move when the landing is at the take-off height.
    for (std::size_t i = 0; i < vs.size(); ++i) {
        if (vs[i]->phase != Phase::StandJump || vs[i]->pt != 1) continue;
        const ViewCamera& start = *vs[i];
        bool airborne = false, landed = false, still = true;
        std::size_t j = i;
        int after = 0;
        for (; j < vs.size() && vs[j]->phase == Phase::StandJump; ++j) {
            const ViewCamera& c = *vs[j];
            if (!c.grounded) airborne = true;
            if (airborne && c.grounded && !landed) {
                landed = true;
                if (c.subject_y != start.subject_y || c.subject_x != start.subject_x) break;
            }
            if (c.st.x != start.st.x || c.st.y != start.st.y) still = false;
            if (landed && ++after > 6) break;
        }
        if (!start.grounded || !airborne || !landed || vs[j < vs.size() ? j : vs.size() - 1]->subject_y != start.subject_y) {
            ++tr.t.jumps_skipped;
            continue;
        }
        ++tr.t.jumps;
        if (!still) fail(std::string(sc.name) + " w" + std::to_string(tr.width) + ": the camera moved during a standing jump on flat ground");
    }
    // At rest: in every stretch of at least kRestViews views with the player standing at one
    // place, the look-around neither asked for nor in force, the camera has come to rest by the
    // last ten (the glides end), on each axis the follow camera decides (not the simulation's: a
    // forced scroll moves on).
    constexpr std::size_t kRestViews = 30, kRestTail = 10;
    const auto resting = [](const ViewCamera& c) { return c.grounded && !c.transition && c.look == 0 && c.st.look == 0; };
    for (std::size_t i = 0; i < vs.size();) {
        std::size_t j = i + 1;
        const ViewCamera& s = *vs[i];
        if (resting(s))
            while (j < vs.size() && resting(*vs[j]) && vs[j]->subject_x == s.subject_x && vs[j]->subject_y == s.subject_y) ++j;
        if (j - i >= kRestViews) {
            ++tr.t.rests;
            const ViewCamera& r = *vs[j - kRestTail];
            bool still = true;
            std::string trace;
            for (std::size_t k = j - kRestTail; k < j; ++k) {
                const ViewCamera& c = *vs[k];
                if (!c.sim_axis_x && (c.st.x != r.st.x || c.st.catch_x != 0)) still = false;
                if (!c.sim_axis_y && (c.st.y != r.st.y || c.st.catch_y != 0)) still = false;
                char buf[96];
                std::snprintf(buf, sizeof buf, " (%.1f,%.1f catch %.1f,%.1f)", c.st.x, c.st.y, c.st.catch_x, c.st.catch_y);
                trace += buf;
            }
            if (!still) fail(std::string(sc.name) + " w" + std::to_string(tr.width) + ": the camera does not rest while the player stands still:" + trace);
        }
        i = j;
    }
}

void Run::execute() {
    Game::Options go;
    go.direct_start = Game::DirectStart{static_cast<u8>(sc.level), false};
    go.wide_simulation_width = sc.sim_width;
    go.collect_scenes = true;
    bool started = false;
    long levels_started = 0;
    Game* game = nullptr;
    script.sc = &sc;
    script.lcg = static_cast<unsigned>(sc.level * 7919 + sc.sim_width);
    go.observer = [&](const FlowEvent& e, const Game&) {
        if (e.kind == FlowEventKind::LevelStart) {
            started = true;
            ++levels_started;
        }
        if (e.kind == FlowEventKind::Respawn) ++script.respawns;
        if (!started) return;
        if (e.kind == FlowEventKind::TickBegin && script.phase != Phase::Done) script.step(game->debug_state());
        if (e.kind == FlowEventKind::EffectParticles) {
            const GameState& s = game->state();
            PassInfo pi;
            pi.phase = script.phase;
            pi.pt = script.pt;
            pi.tick = script.tick;
            pi.slots.assign(kWideSlotCount, SlotSnap{});
            const unsigned n = render_count(s);
            for (unsigned i = 0; i < n; ++i) {
                const unsigned slot = render_slot(s, i);
                const SlotHeader& h = s.slots.header(slot);
                SlotSnap sn{h.is_free(), s.present.slot_generation[slot]};
                // DrawSpriteObjects' own bump of slot 0 (scene.hpp rule (e)).
                if (slot == kSlotAttack && !h.is_free() && !s.present.overlay_seen) ++sn.gen;
                pi.slots[slot] = sn;
            }
            const u32 step = s.present.sim_step + 1;
            passes[step] = std::move(pi);
            while (passes.size() > 400) passes.erase(passes.begin());
        }
    };
    Game g(store, GameConfig{}, std::move(go));
    game = &g;
    script.game = &g;
    for (int w : sc.widths) {
        Track tr;
        tr.width = w;
        tr.p = std::make_unique<render::Presenter>(pa);
        tracks.push_back(std::move(tr));
    }
    if (sc.rates)
        for (auto& p : rate_p) p = std::make_unique<render::Presenter>(pa);
    {
        std::vector<ScenePublication> first = g.take_scenes();
        if (first.empty()) push(g.scene(), g.now());
        for (const ScenePublication& p : first) push(p.scene, p.at);
    }
    const LogicalTime limit = LogicalDuration{150, 0};
    LogicalTime exit_until{};
    bool exit_timer = false;
    for (std::int64_t m = 1;; ++m) {
        const LogicalTime t = grid_time(m);
        g.advance(t - g.now());
        g.take_audio();
        for (const ScenePublication& p : g.take_scenes()) push(p.scene, p.at);
        if (m % kTrackStep == 0)
            for (Track& tr : tracks) picture(tr, t);
        // Rate independence: the 60, 120, 144 and 240 Hz presenters against the 72 Hz one (first
        // track) at their common times, in every other second of logical time (they render
        // nothing in between: the picture must not depend on that either).
        if (rate_p[0] && (m / kGrid) % 2 == 0) {
            Track& ref = tracks.front();
            for (std::size_t k = 0; k < rate_p.size(); ++k) {
                if (m % kRateSteps[k] != 0) continue;
                rate_p[k]->render(t, settings(ref.width), rate_frame);
                if (m % kTrackStep != 0) continue;
                ++rate_totals.rate_times;
                const render::CameraDebug& x = rate_p[k]->camera_debug();
                const render::CameraDebug& y = ref.p->camera_debug();
                const bool same = x.gameplay == y.gameplay && (!x.gameplay || (x.camera_x == y.camera_x && x.camera_y == y.camera_y &&
                                                                               x.raster_x == y.raster_x && x.raster_y == y.raster_y)) &&
                                  rate_frame.xrgb == ref.frame.xrgb;
                if (!same) {
                    ++rate_totals.rate_fail;
                    fail(std::string(sc.name) + ": the " + std::to_string(kGrid / kRateSteps[k]) + " Hz presenter differs from the " +
                         std::to_string(kGrid / kTrackStep) + " Hz one at t=" + std::to_string(t.seconds()));
                }
            }
        }
        if (script.phase == Phase::Done && !exit_timer) {
            exit_timer = true;
            exit_until = g.now() + LogicalDuration{2, 0};
        }
        if (script.exit_started && !exit_timer && levels_started > 1) {
            exit_timer = true;
            exit_until = g.now() + LogicalDuration{1, 0};
        }
        if ((exit_timer && g.now() >= exit_until) || g.now() >= limit) break;
    }
    for (Track& tr : tracks) view_checks(tr);
}

}  // namespace

int main(int argc, char** argv) {
    const char* env = std::getenv("PRE2_GAME_DATA");
    std::string dir = env ? env : "";
    std::string shots;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--shots" && i + 1 < argc) shots = argv[++i];
        else dir = a;
    }
    if (dir.empty() || !std::filesystem::exists(dir)) {
        std::printf("no game data (pass a folder or set PRE2_GAME_DATA)\n");
        return 2;
    }
    if (!shots.empty()) std::filesystem::create_directories(shots);
    assets::FolderSource source(dir);
    assets::AssetStore store(source);
    std::vector<assets::LevelAssets> levels;
    for (int i = 0; i < 16; ++i) levels.push_back(store.load_level(i));
    const render::SpriteSource sprites(store.assets().sprites);
    const render::PresenterAssets pa{&store.assets(), levels, &sprites};

    const std::vector<Scenario> scenarios = {
        {"level00", 0, 320, {468, 320}, true, true, true, true, 120},
        {"level01", 1, 320, {468}, false, true, false, false, 150},
        {"level04", 4, 320, {468}, false, false, false, false, 150},
        {"level05", 5, 320, {468}, false, false, false, false, 120},
        {"level0D", 13, 320, {468}, false, true, false, false, 120},
        {"level07_wide464", 7, 464, {640}, false, true, false, false, 150},
    };
    std::printf("%-16s %5s %7s %6s %6s %6s %5s %6s %6s %5s %5s %6s %6s %6s %5s %s\n", "scenario", "width", "pictures", "views", "dragX", "dragY",
                "back", "excus", "attach", "jump", "rest", "pairs", "remov", "record", "falls", "outside the simulation's window (role:count)");
    Totals all;
    long rate_times = 0, rate_fail = 0;
    for (const Scenario& sc : scenarios) {
        Run run(store, pa, sc, shots);
        run.execute();
        rate_times += run.rate_totals.rate_times;
        rate_fail += run.rate_totals.rate_fail;
        for (const Track& tr : run.tracks) {
            const Totals& t = tr.t;
            std::string outside;
            for (const auto& [r, n] : t.outside_sim) outside += std::string(r) + ":" + std::to_string(n) + " ";
            std::printf("%-16s %5d %7ld %6ld %6ld %6ld %5ld %6ld %6ld %2ld/%-2ld %5ld %6ld %6ld %6ld %5ld %s\n", sc.name, tr.width, t.pictures, t.views,
                        t.drag_x, t.drag_y, t.backwards, t.backwards_excused, t.attached, t.jumps, t.jumps + t.jumps_skipped, t.rests, t.pairs,
                        t.removed_inside, t.record_gone, t.falls, outside.c_str());
            all.pictures += t.pictures;
            all.drag_x += t.drag_x;
            all.drag_y += t.drag_y;
            all.attached_bash += t.attached_bash;
            all.jumps += t.jumps;
            all.rests += t.rests;
            all.pairs += t.pairs;
            all.coverage += t.coverage;
            all.tiles += t.tiles;
            all.falls += t.falls;
            all.handoffs += t.handoffs;
        }
        std::printf("    script reached: %s (respawns %d, cave record %d)\n", phase_name(run.script.phase), run.script.respawns, run.script.cave_rec);
    }
    std::printf("%ld pictures; %ld coverage checks; %ld still sprites on their tiles; %ld rate comparisons (%ld differ); %ld margin handoffs\n",
                all.pictures, all.coverage, all.tiles, rate_times, rate_fail, all.handoffs);
    if (all.drag_x == 0 || all.drag_y == 0 || all.jumps == 0 || all.rests == 0 || all.pairs == 0 || all.attached_bash == 0 || rate_times == 0) {
        std::printf("FAIL the runs check too little (drags %ld/%ld, jumps %ld, rests %ld, pairs %ld, overlay in bash %ld)\n", all.drag_x, all.drag_y,
                    all.jumps, all.rests, all.pairs, all.attached_bash);
        return 1;
    }
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("camera play tests passed\n");
    return 0;
}
