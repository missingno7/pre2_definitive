// pre2-margin-probe: measures and checks the widescreen margin sources (docs/WIDESCREEN.md) over
// scripted runs of every level. Each run starts the level directly, runs right with jumps and
// fire, back left, then right again (pickups are collected, enemies killed, the camera returns
// over both), with the lives kept at 9 (a tooling poke, as presenter_probe does). The same input
// runs once with the reconstruction's margin allowlist (MarginSources::SleepingTerrain, "before")
// and once with every class (MarginSources::All, "after"). For presentation widths 356, 468 and
// 640 (window centred on the simulation camera, clamped by render/regions.cpp) it counts:
//   pop-in        an object (authored record, else sprite id) entering the regular draw list
//                 whose anchor was inside the previous view's visible wide window but outside the
//                 previous 320x176 simulation window, and which that view did not draw as a
//                 margin sprite;
//   duplicates    an object drawn twice in one view (regular and margin, or two margin sprites);
//   handoffs      an object drawn as a margin sprite in one view and regular in the next, and of
//                 those the discontinuous ones: frame or mirror changed for a record handoff (a
//                 render slot animates on its own), or a position step larger than both 3 pixels
//                 (the largest step of a pickup's sway, BuildEffectDrawList) and the step the
//                 object took in the margin before the handoff;
//   forbidden     a margin sprite visible in the window whose anchor lies outside the region of
//                 render/regions.cpp (locked rooms, level 9's panel columns, level 13's banks);
//   reappeared    a margin sprite of an effect source collected, or an entity retired, earlier;
//   excluded      in beginner runs, any sprite of an expert-only entity.
// Duplicates, forbidden, reappeared and excluded must be 0 in the "after" runs (exit status 1
// otherwise). --shots writes before/after pictures of chosen levels at 468 and 640 columns.
//
//   pre2-margin-probe <game folder> <out folder> [--levels A-B] [--seconds S] [--shots] [--quiet]
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "assets/source.hpp"
#include "assets/store.hpp"
#include "core/keys.hpp"
#include "core/logical_time.hpp"
#include "png.hpp"
#include "render/presenter.hpp"
#include "render/regions.hpp"
#include "runtime/game.hpp"

using namespace pre2;

namespace {

constexpr std::array<int, 3> kWidths = {356, 468, 640};
constexpr int kSwayStep = 3;   // BuildEffectDrawList: the sway phase is -3..3, Y moves by it

LogicalTime ms(std::int64_t v) { return LogicalDuration::from_ns(v * 1'000'000LL); }

struct Stats {
    long views = 0, margin_drawn = 0, popin = 0, spawned = 0, duplicates = 0, handoffs = 0, discontinuous = 0, forbidden = 0;
    long reappeared = 0, excluded = 0, room_views = 0, room_margin = 0;
    int max_handoff_step = 0;
    void add(const Stats& o) {
        views += o.views;
        margin_drawn += o.margin_drawn;
        popin += o.popin;
        spawned += o.spawned;
        duplicates += o.duplicates;
        handoffs += o.handoffs;
        discontinuous += o.discontinuous;
        forbidden += o.forbidden;
        reappeared += o.reappeared;
        excluded += o.excluded;
        room_views += o.room_views;
        room_margin += o.room_margin;
        max_handoff_step = std::max(max_handoff_step, o.max_handoff_step);
    }
};

u64 key_of(const SceneSprite& s) { return s.object ? (u64{1} << 32) | s.object : s.id; }

struct Rect {
    int x0, y0, x1, y1;
    bool hits(const Rect& o) const { return x0 < o.x1 && o.x0 < x1 && y0 < o.y1 && o.y0 < y1; }
    bool inside(const Rect& o) const { return x0 >= o.x0 && x1 <= o.x1 && y0 >= o.y0 && y1 <= o.y1; }
    bool contains(int x, int y) const { return x >= x0 && x < x1 && y >= y0 && y < y1; }
};

// Intervals of logical frames during which a record was gone (collected / retired).
struct Gone {
    std::map<u32, std::vector<std::pair<u32, u32>>> spans;   // object -> [from, to) sim frames
    std::map<u32, u32> open;
    // True when the record has just gone.
    bool mark(u32 object, bool gone, u32 frame) {
        const auto it = open.find(object);
        if (!gone && it != open.end()) {
            spans[object].push_back({it->second, frame});
            open.erase(it);
        }
        if (!gone || it != open.end()) return false;
        open[object] = frame;
        return true;
    }
    bool at(u32 object, u32 frame) const {
        if (const auto it = open.find(object); it != open.end() && frame > it->second) return true;
        if (const auto it = spans.find(object); it != spans.end())
            for (const auto& [a, b] : it->second)
                if (frame > a && frame <= b) return true;
        return false;
    }
};

struct View {
    std::shared_ptr<Scene> scene;
};

class Run {
public:
    Run(const assets::AssetStore& store, const render::PresenterAssets& pa, int level, bool expert, GameConfig::MarginSources mode,
        double seconds)
        : pa_(pa), level_(level), expert_(expert), seconds_(seconds), presenter_(pa) {
        cfg_.margin_sources = mode;
        Game::Options o;
        o.direct_start = Game::DirectStart{static_cast<u8>(level), expert};
        o.collect_scenes = true;
        o.observer = [this](const FlowEvent& e, const Game& g) { observe(e, g); };
        game_ = std::make_unique<Game>(store, cfg_, std::move(o));
        expert_entity_.assign(assets::kSpawnerCapacity, false);
        const assets::SpawnerList& list = store.load_level(level).state.block.entities;
        for (u16 i = 0; i < list.count; ++i) expert_entity_[i] = (list.records[i].kind & assets::kSpawnerExpertOnly) != 0;
    }

    std::array<Stats, kWidths.size()> stats{};
    std::vector<std::string> log;
    std::vector<std::pair<double, int>> shots;   // seconds after the start, width
    std::string shot_prefix;
    std::optional<LogicalTime> started;
    long collected = 0, retired = 0;   // effect sources collected and entities retired during the run

    void play() {
        const LogicalDuration chunk = ms(10);
        LogicalTime t0{};
        std::size_t next_shot = 0;
        bool right = false, left = false, up = false, down = false, fire = false;
        for (;;) {
            const LogicalTime now = game_->now();
            if (started) {
                const double t = (now - *started).seconds();
                if (t >= seconds_) break;
                const double third = seconds_ / 2.2;
                const bool want_right = t < third || t >= 1.6 * third;
                const bool want_left = !want_right;
                const bool want_up = std::fmod(t, 0.9) < 0.35;
                const bool want_fire = std::fmod(t, 0.6) < 0.1;
                // Stuck (no horizontal progress for 2 s, e.g. level 6's first hole): hold down
                // for a second instead of jumping.
                const u16 px = game_->state().slots.player.x;
                if (px != stuck_x_) {
                    stuck_x_ = px;
                    stuck_since_ = t;
                }
                const bool want_down = t - stuck_since_ >= 2.0 && std::fmod(t - stuck_since_, 3.0) < 1.0;
                set(Key::Right, right, want_right);
                set(Key::Left, left, want_left);
                set(Key::Up, up, want_up && !want_down);
                set(Key::Down, down, want_down);
                set(Key::Space, fire, want_fire);
                while (next_shot < shots.size() && t >= shots[next_shot].first) {
                    shoot(now, shots[next_shot].second, shots[next_shot].first);
                    ++next_shot;
                }
            } else if (now - t0 > LogicalDuration::from_ns(90'000LL * 1'000'000LL)) {
                log.push_back("level never started");
                break;
            } else {
                // A screen waiting for a key before the level (story pictures): tap fire.
                set(Key::Space, fire, std::fmod((now - t0).seconds(), 2.0) < 0.1 && (now - t0).seconds() > 12.0);
            }
            game_->advance(chunk);
            game_->take_audio();
            for (ScenePublication& p : game_->take_scenes()) consume(p);
        }
    }

private:
    const render::PresenterAssets& pa_;
    int level_;
    bool expert_;
    double seconds_;
    GameConfig cfg_;
    std::unique_ptr<Game> game_;
    render::Presenter presenter_;
    std::vector<bool> expert_entity_;
    Gone gone_;
    std::shared_ptr<Scene> prev_, prev2_;
    u32 epoch_ = 0;
    bool have_epoch_ = false;
    bool wrong_level_ = false;
    std::set<u32> present_;
    u16 stuck_x_ = 0;
    double stuck_since_ = 0;

    void set(Key k, bool& held, bool want) {
        if (held == want) return;
        game_->key_event(k, want);
        held = want;
    }

    // The same object in two views: the same render-slot sprite, the same authored effect source
    // or terrain record (draw-list and terrain slots are reassigned as records come and go), or
    // an entity's margin record and the child spawned from it.
    static bool same(const SceneSprite& a, const SceneSprite& b) {
        if (a.id == b.id && a.gen == b.gen) return true;
        if (!a.object || a.object != b.object) return false;
        if (world_object_kind(a.object) != WorldObjectKind::Spawner) return true;
        return a.slot >= kMarginSlotBase || b.slot >= kMarginSlotBase;
    }

    // Whether the object of regular sprite `sp` existed at view `pv`: authored effect sources,
    // terrain records and entity records of the represented kinds always do; a render slot's
    // record did if its generation is unchanged (otherwise it was allocated since: a spawn).
    bool existed(const SceneSprite& sp, const Scene& pv) const {
        if (sp.object) {
            const WorldObjectKind k = world_object_kind(sp.object);
            if (k != WorldObjectKind::Spawner) return true;
            const unsigned kind = game_->state().live.entities.records[world_object_index(sp.object)].kind & assets::kSpawnerKindMask;
            if (kind >= 1 && kind <= 9) return true;
        }
        const auto it = generations_.find(pv.sim_frame);
        return sp.slot < kWideSlotCount && it != generations_.end() && it->second[sp.slot] == sp.gen;
    }

    std::map<u32, std::array<u32, kWideSlotCount>> generations_;   // slot generations at each TickEnd

    void observe(const FlowEvent& e, const Game& g) {
        if (e.kind == FlowEventKind::TickBegin) {
            game_->debug_state().game.lives = 9;   // tooling poke: keep playing through deaths
            return;
        }
        if (e.kind != FlowEventKind::TickEnd) return;
        const GameState& s = g.state();
        const u32 frame = s.present.sim_frame;
        generations_[frame] = s.present.slot_generation;
        // Counted: records seen present during the level that went (not the unused sources).
        const auto track = [&](u32 object, bool gone, long& count) {
            if (gone_.mark(object, gone, frame) && present_.count(object)) ++count;
            if (!gone && started) present_.insert(object);
        };
        for (u32 k = 0; k < assets::kEffectSourceCount; ++k)
            track(world_object(WorldObjectKind::EffectSource, k), s.live.effect_sources[k].frame == assets::kEffectSourceUnused, collected);
        for (u32 i = 0; i < s.live.entities.count; ++i)
            track(world_object(WorldObjectKind::Spawner, i), s.live.entities.records[i].sprite == assets::kSpawnerRetired, retired);
    }

    void shoot(LogicalTime at, int width, double t) {
        render::PresenterSettings s;
        s.width = width;
        render::RgbFrame f;
        presenter_.render(at, s, f);
        char name[160];
        std::snprintf(name, sizeof name, "%s_w%d_t%02d.png", shot_prefix.c_str(), width, static_cast<int>(t));
        if (!headless::write_png(name, f.width, f.height, f.xrgb)) std::fprintf(stderr, "cannot write %s\n", name);
        const GameState& st = game_->state();
        char line[300];
        std::snprintf(line, sizeof line, "  shot %s: camera (%d,%d), player (%d,%d)", name, st.camera.camera_col * 16, st.camera.camera_row * 16,
                      st.slots.player.x, st.slots.player.y);
        log.push_back(line);
    }

    static Rect sim_window(const GameplayScene& g) { return {g.camera_x, g.camera_y, g.camera_x + kViewWidth, g.camera_y + kViewHeight}; }
    static Rect visible(const Scene& s, int w) {
        const render::PresentWindow pw = render::present_window(s, s.game.camera_x - (w - kViewWidth) / 2.0, s.game.camera_y, w, kViewHeight);
        return {pw.visible.x0, pw.visible.y0, pw.visible.x1, pw.visible.y1};
    }
    Rect rect(const GameplayScene& g, const SceneSprite& sp) const {
        const int w = sp.frame < pa_.sprites->frame_count() ? pa_.sprites->width(sp.frame) : 0;
        const int h = sp.frame < pa_.sprites->frame_count() ? pa_.sprites->height(sp.frame) : 0;
        const int x = g.camera_x + sp.screen_x, y = g.camera_y + sp.screen_y;
        return {x, y, x + w, y + h};
    }
    // A margin sprite the presentation at width w shows: some of it is in the visible window and
    // not in the simulation's window.
    bool margin_drawn(const Scene& s, const SceneSprite& sp, const Rect& vis) const {
        if (!sp.margin_only) return false;
        const Rect r = rect(s.game, sp);
        if (!r.hits(vis)) return false;
        const Rect clipped{std::max(r.x0, vis.x0), std::max(r.y0, vis.y0), std::min(r.x1, vis.x1), std::min(r.y1, vis.y1)};
        return !clipped.inside(sim_window(s.game));
    }

    void note(const char* what, int w, const Scene& s, const SceneSprite& sp, const char* extra = "") {
        if (log.size() >= 400) return;
        char line[300];
        int kind = -1;
        if (sp.object && world_object_kind(sp.object) == WorldObjectKind::Spawner)
            kind = game_->state().live.entities.records[world_object_index(sp.object)].kind;
        std::snprintf(line, sizeof line, "  %-12s w=%d frame=%u slot=%u object=%08X kind=%02X sprite=%u at (%d,%d) cam (%d,%d)%s", what, w,
                      s.sim_frame, sp.slot, sp.object, kind & 0xFF, sp.frame, sp.world_x, sp.world_y, s.game.camera_x, s.game.camera_y, extra);
        log.push_back(line);
    }

    void consume(ScenePublication& p) {
        presenter_.push(p.scene, p.at);
        const Scene& s = p.scene;
        if (s.kind == SceneKind::Gameplay && s.level != level_ && !have_epoch_ && !wrong_level_) {
            wrong_level_ = true;
            log.push_back("gameplay of level " + std::to_string(s.level) + " (current level " +
                          std::to_string(game_->state().game.current_level) + ") before the level");
        }
        if (s.kind != SceneKind::Gameplay || !s.game.world_valid() || s.transition.kind != TransitionKind::None || s.level != level_) return;
        if (!have_epoch_) {
            have_epoch_ = true;
            epoch_ = s.level_epoch;
            started = p.at;
        }
        if (s.level_epoch != epoch_) return;
        if (prev_ && prev_->sim_frame == s.sim_frame && prev_->sim_step == s.sim_step) {
            *prev_ = s;   // a later publication of the same view (palette step, HUD copy)
            return;
        }
        auto cur = std::make_shared<Scene>(s);
        if (cur->game.camera_cut != CameraCut::None) {
            prev_.reset();
            prev2_.reset();
        }
        analyse(*cur);
        prev2_ = prev_;
        prev_ = cur;
    }

    void analyse(const Scene& cur) {
        const GameplayScene& g = cur.game;
        // Identity checks (independent of the width).
        std::map<u64, int> seen;
        for (const SceneSprite& sp : g.sprites) {
            if (sp.screen_space) continue;
            ++seen[key_of(sp)];
            if (sp.object && world_object_kind(sp.object) == WorldObjectKind::Spawner && !expert_ &&
                expert_entity_[world_object_index(sp.object)]) {
                for (Stats& st : stats) ++st.excluded;
                note("excluded", 0, cur, sp);
            }
            if (sp.margin_only && sp.object && gone_.at(sp.object, cur.sim_frame) &&
                world_object_kind(sp.object) != WorldObjectKind::Terrain) {
                for (Stats& st : stats) ++st.reappeared;
                note("reappeared", 0, cur, sp);
            }
        }
        for (const auto& [k, n] : seen)
            if (n > 1) {
                for (Stats& st : stats) st.duplicates += n - 1;
                for (const SceneSprite& sp : g.sprites)
                    if (!sp.screen_space && key_of(sp) == k) note("duplicate", 0, cur, sp);
            }
        for (std::size_t wi = 0; wi < kWidths.size(); ++wi) {
            const int w = kWidths[wi];
            Stats& st = stats[wi];
            ++st.views;
            const Rect vis = visible(cur, w);
            const render::AuthoredRegion region = render::region_for_view(cur);
            if (g.room) ++st.room_views;
            for (const SceneSprite& sp : g.sprites) {
                if (!margin_drawn(cur, sp, vis)) continue;
                ++st.margin_drawn;
                if (g.room) ++st.room_margin;
                const render::WorldRect& b = region.bounds;
                if (sp.world_x < b.x0 || sp.world_x >= b.x1 || sp.world_y < b.y0 || sp.world_y > b.y1) {
                    ++st.forbidden;
                    note("forbidden", w, cur, sp);
                }
            }
            if (!prev_) continue;
            const Scene& pv = *prev_;
            const Rect pvis = visible(pv, w);
            const Rect psim = sim_window(pv.game);
            for (const SceneSprite& sp : g.sprites) {
                if (sp.screen_space || sp.margin_only) continue;
                bool was_regular = false;
                const SceneSprite* m = nullptr;
                for (const SceneSprite& q : pv.game.sprites) {
                    if (q.screen_space || !same(q, sp)) continue;
                    if (!q.margin_only) was_regular = true;
                    else if (margin_drawn(pv, q, pvis)) m = &q;
                }
                if (was_regular) continue;
                if (!m) {
                    // Only an entry from the side: the wider presentation adds columns, not rows,
                    // so a sprite crossing the top or bottom edge enters as in the original.
                    const Rect r = rect(g, sp);
                    const bool rows = r.y0 >= psim.y0 && r.y1 <= psim.y1;
                    if (rows && pvis.contains(sp.world_x, sp.world_y - 1) && !psim.contains(sp.world_x, sp.world_y - 1)) {
                        if (existed(sp, pv)) {
                            ++st.popin;
                            note("pop-in", w, cur, sp);
                        } else {
                            ++st.spawned;
                        }
                    }
                    continue;
                }
                // Handoff from the margin.
                ++st.handoffs;
                const int step = std::max(std::abs(sp.world_x - m->world_x), std::abs(sp.world_y - m->world_y));
                st.max_handoff_step = std::max(st.max_handoff_step, step);
                int own = 0;
                if (prev2_)
                    for (const SceneSprite& q : prev2_->game.sprites)
                        if (!q.screen_space && same(q, *m))
                            own = std::max(std::abs(m->world_x - q.world_x), std::abs(m->world_y - q.world_y));
                const bool record = m->slot >= kMarginSlotBase;
                const bool pose = record && (m->frame != sp.frame || m->mirror != sp.mirror);
                if (pose || step > std::max(kSwayStep, own)) {
                    ++st.discontinuous;
                    char extra[80];
                    std::snprintf(extra, sizeof extra, " from (%d,%d) frame %u step %d own %d", m->world_x, m->world_y, m->frame, step, own);
                    note("handoff", w, cur, sp, extra);
                }
            }
        }
    }
};

// --inventory: the authored records of each level by class (docs/WIDESCREEN.md).
void inventory(const assets::AssetStore& store) {
    for (int level = 0; level < 16; ++level) {
        const assets::LevelBlock& b = store.load_level(level).state.block;
        std::array<int, assets::kSpawnerKindCount> kinds{}, expert{};
        for (u16 i = 0; i < b.entities.count; ++i) {
            const assets::Spawner& e = b.entities.records[i];
            ++kinds[e.kind & assets::kSpawnerKindMask];
            if (e.kind & assets::kSpawnerExpertOnly) ++expert[e.kind & assets::kSpawnerKindMask];
        }
        int sources = 0, falling = 0, directional = 0, caves = 0, prox = 0, cells = 0;
        for (const assets::EffectSource& s : b.effect_sources) sources += s.frame != assets::kEffectSourceUnused;
        for (const assets::TerrainEntity& t : b.terrain_entities)
            if (t.sprite != assets::kTerrainFree) (t.falling() ? falling : directional) += 1;
        for (const assets::CaveTrigger& c : b.cave_triggers) caves += c.source_tile != assets::kCaveTriggerUnused;
        for (const assets::ProximityTrigger& p : b.proximity_triggers) prox += p.map_offset != assets::kProximityUnused;
        for (const assets::CellChange& c : b.cell_changes) cells += c.cell != assets::kCellConsumed;
        std::printf("%02Xh sources %2d terrain %d+%d falling caves %2d proximity %2d cells %2d boss %s entities by kind:", level, sources,
                    directional, falling, caves, prox, cells, b.boss.boss_state == assets::kBossInactive ? "-" : "yes");
        for (std::size_t k = 0; k < kinds.size(); ++k)
            if (kinds[k]) std::printf(" %zu:%d (%d expert-only)", k, kinds[k], expert[k]);
        std::printf("\n");
    }
}

bool has_expert_entities(const assets::AssetStore& store, int level) {
    const assets::SpawnerList& list = store.load_level(level).state.block.entities;
    for (u16 i = 0; i < list.count; ++i)
        if (list.records[i].kind & assets::kSpawnerExpertOnly) return true;
    return false;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <game folder> <out folder> [--levels A-B] [--seconds S] [--shots] [--quiet]\n", argv[0]);
        return 2;
    }
    int first = 0, last = 15;
    double seconds = 44;
    bool shots = false, quiet = false;
    for (int i = 3; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--levels" && i + 1 < argc) {
            if (std::sscanf(argv[++i], "%d-%d", &first, &last) == 1) last = first;
        } else if (a == "--seconds" && i + 1 < argc) {
            seconds = std::atof(argv[++i]);
        } else if (a == "--shots") {
            shots = true;
        } else if (a == "--quiet") {
            quiet = true;
        } else if (a == "--inventory") {
            assets::FolderSource source(argv[1]);
            assets::AssetStore store(source);
            inventory(store);
            return 0;
        } else {
            std::fprintf(stderr, "unknown option %s\n", a.c_str());
            return 2;
        }
    }
    try {
        assets::FolderSource source(argv[1]);
        assets::AssetStore store(source);
        std::vector<assets::LevelAssets> levels;
        for (int i = 0; i < 16; ++i) levels.push_back(store.load_level(i));
        const render::SpriteSource sprites(store.assets().sprites);
        const render::PresenterAssets pa{&store.assets(), levels, &sprites};
        const std::string out = argv[2];
        long bad = 0;
        std::array<Stats, kWidths.size()> total_before{}, total_after{};
        std::printf("level mode   | views | pop-in 356/468/640 before -> after | spawned in margin 356/468/640 | margin sprites drawn 468 | "
                    "dup 468 | handoffs (discontinuous) 468 | max handoff step | forbidden | reappeared | excluded | collected/retired\n");
        for (int level = first; level <= last; ++level) {
            for (int expert = 0; expert < 2; ++expert) {
                // Levels 8 and 9 are played in expert mode only (beginner games end at the castle
                // picture, LevelCheck); elsewhere expert mode differs by its expert-only entities.
                const bool expert_only = level == 8 || level == 9;
                if (!expert && expert_only) continue;
                if (expert && !expert_only && !has_expert_entities(store, level)) continue;
                std::array<Stats, kWidths.size()> before{}, after{};
                long collected = 0, retired = 0;
                for (int pass = 0; pass < 2; ++pass) {
                    const auto mode = pass ? GameConfig::MarginSources::All : GameConfig::MarginSources::SleepingTerrain;
                    Run run(store, pa, level, expert != 0, mode, seconds);
                    if (shots) {
                        char prefix[200];
                        std::snprintf(prefix, sizeof prefix, "%s/level%02d_%s_%s", out.c_str(), level, expert ? "expert" : "beginner",
                                      pass ? "after" : "before");
                        run.shot_prefix = prefix;
                        run.shots = {{6.0, 468}, {6.0, 640}, {16.0, 468}, {16.0, 640}, {30.0, 640}};
                    }
                    run.play();
                    (pass ? after : before) = run.stats;
                    collected = run.collected;
                    retired = run.retired;
                    if (pass) {
                        const Stats& s = run.stats[1];
                        bad += s.duplicates + s.forbidden + s.reappeared + s.excluded;
                        for (const Stats& x : run.stats) bad += x.duplicates + x.forbidden;
                    }
                    if (!quiet || (pass && (run.stats[1].duplicates || run.stats[1].forbidden || run.stats[1].reappeared || run.stats[1].excluded)))
                        for (const std::string& l : run.log) std::printf("%s %s\n", pass ? "after " : "before", l.c_str());
                }
                for (std::size_t i = 0; i < kWidths.size(); ++i) {
                    total_before[i].add(before[i]);
                    total_after[i].add(after[i]);
                }
                if (before[1].views != after[1].views) {
                    std::printf("  the two runs published different view sequences (%ld / %ld views)\n", before[1].views, after[1].views);
                    ++bad;
                }
                std::printf("%02Xh %-8s | %5ld | %ld/%ld/%ld -> %ld/%ld/%ld | %ld/%ld/%ld | %ld | %ld | %ld (%ld) | %d | %ld | %ld | %ld | %ld/%ld\n", level,
                            expert ? "expert" : "beginner", after[1].views, before[0].popin, before[1].popin, before[2].popin, after[0].popin,
                            after[1].popin, after[2].popin, after[0].spawned, after[1].spawned, after[2].spawned, after[1].margin_drawn,
                            after[1].duplicates, after[1].handoffs, after[1].discontinuous, after[1].max_handoff_step, after[1].forbidden,
                            after[1].reappeared, after[1].excluded, collected, retired);
                std::fflush(stdout);
            }
        }
        std::printf("total          | pop-in %ld/%ld/%ld -> %ld/%ld/%ld | duplicates %ld/%ld/%ld | discontinuous %ld/%ld/%ld of %ld/%ld/%ld handoffs | "
                    "forbidden %ld/%ld/%ld | reappeared %ld | excluded %ld\n",
                    total_before[0].popin, total_before[1].popin, total_before[2].popin, total_after[0].popin, total_after[1].popin,
                    total_after[2].popin, total_after[0].duplicates, total_after[1].duplicates, total_after[2].duplicates,
                    total_after[0].discontinuous, total_after[1].discontinuous, total_after[2].discontinuous, total_after[0].handoffs,
                    total_after[1].handoffs, total_after[2].handoffs, total_after[0].forbidden, total_after[1].forbidden,
                    total_after[2].forbidden, total_after[1].reappeared, total_after[1].excluded);
        std::printf("locked-screen views %ld, margin sprites drawn in them %ld/%ld/%ld\n", total_after[1].room_views, total_after[0].room_margin,
                    total_after[1].room_margin, total_after[2].room_margin);
        std::printf("%s\n", bad ? "FAIL" : "PASS");
        return bad ? 1 : 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}
