// Replays the behaviour corpus (tests/behaviour/corpus, recorded from the reference by
// verification/behaviour/record.py) on the native game and compares gameplay facts tick by tick.
//
// The rules that turn the state into facts are those of verification/behaviour/semantic.py and
// must stay equal to them: creatures are named by the level's creature list, items, hidden cells
// and platforms by their place in the level's lists. No slot numbers, pointers, frames or random
// numbers are compared, so the engine may change how it stores and draws things.
//
// Usage: replay_test <game-data> <corpus file>... [--case <id>] [--print | --facts] [--quick]
//        --quick: stop at the first difference.
//        --catalog-report FILE: audit published poses and cues and write a stand-in picture.
// Exit 0 = all equal, 1 = differences, 2 = usage, 77 = nothing to run (other game data).
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <definitive/catalog_audit.hpp>

#include "assets/source.hpp"
#include "assets/store.hpp"
#include "audio/pack.hpp"
#include "audio/enhanced_engine.hpp"
#include "game/catalog_content.hpp"
#include "game/levels.hpp"
#include "game/present.hpp"
#include "game/records.hpp"
#include "game/tables/sprites.hpp"
#include "gorilla_coverage.hpp"
#include "render/assets.hpp"
#include "render/pack.hpp"
#include "runtime/game.hpp"

namespace {

using namespace pre2;
using Facts = std::map<std::string, std::string>;

struct CatalogRoutes {
    explicit CatalogRoutes(const assets::AssetStore& store)
        : catalog(make_catalog(store)), audit(catalog) {}

    void observe(const Scene& scene, std::uint64_t route, std::span<const def::SoundEmission> cues) {
        auto objects = scene.objects();
        const auto text = scene.text();
        const auto snapshot = def::catalog_scene(
            def::SceneSnapshot{(route << 32) | objects.epoch(), objects.camera(),
                {objects.objects().begin(), objects.objects().end()}, objects.discontinuity()}, text);
        std::vector<def::CatalogInstance> instances;
        bool hero_blink = false;
        bool panel = false;
        unsigned gorilla_parts = 0, gorilla_drawn = 0;
        const SceneSprite* gorilla_sample = nullptr;
        for (const auto& sprite : scene.game.sprites) {
            if (sprite.gorilla_part != 0xff) {
                if (!gorilla_sample) gorilla_sample = &sprite;
                ++gorilla_parts;
                if (!sprite.margin_only) ++gorilla_drawn;
                continue;
            }
            const auto* visual = snapshot.find(sprite.visual_id());
            if (!visual) continue;
            def::CatalogInstance instance{visual->id, 0, visual->asset, {}, {}, sprite.mirror ? "left" : "right"};
            const auto role = role_of(sprite.slot).role;
            if (sprite.slot == kSlotPlayer) {
                instance.object = content::player;
                if (visual->animation) {
                    instance.look = content::player_look(sprite.player_clip_start, sprite.mirror);
                    const auto clip = std::ranges::find_if(player_clips, [&](const auto& candidate) {
                        return tables::kAnimSeqPtrTable[index_of(candidate.action)].index == sprite.player_clip_start;
                    });
                    if (clip != player_clips.end()) instance.state = clip->name;
                    if (visual->effect_phase && visual->effect_phase->kind == def::EffectKind::Blink)
                        hero_blink |= visual->effect_phase->progress > 0 && visual->effect_phase->progress < 1;
                } else if (visual->size.width == 0) {
                    instance.look = content::player_null_look;
                    instance.state = "null script";
                } else instance.state = "direct pose";
            } else if (sprite.creature_handler < std::size(content::creatures)) {
                instance.object = content::creature + sprite.creature_handler;
                const unsigned state = sprite.slot >= kMarginSlotBase ? 3 :
                    sprite.actor_state == kCreatureDying ? 2 : sprite.actor_state >= kCreatureCommitted ? 1 : 0;
                instance.state = content::creature_states[state];
            } else if (role == SlotRole::BossPart && scene.level == kLevelTower) {
                instance.object = content::tree;
                instance.state = content::tree_states[sprite.actor_state];
            } else if (role == SlotRole::Particle) {
                instance.object = content::sprite_role + unsigned(role);
                instance.state = content::particle_states[sprite.burst_pickup];
            } else {
                const auto found = std::ranges::find(content::roles, visual->role);
                if (found != std::end(content::roles)) instance.object = content::sprite_role + (found - content::roles);
            }
            if (instance.object && (visual->size.width > 0 || instance.object == content::player))
                instances.push_back(std::move(instance));
        }
        if (gorilla_sample) {
            const auto& sprite = *gorilla_sample;
            const def::VisualId id{content::gorilla_root_slot, sprite.gorilla_generation};
            if (const auto* visual = snapshot.find(id)) {
                const bool mirror = sprite.gorilla_mirrored;
                def::CatalogInstance instance{id, content::gorilla, content::gorilla_pose_key(sprite.gorilla_pose, mirror),
                    "unlatched pose", {}, mirror ? "right" : "left"};
                if (visual->animation) {
                    instance.look = visual->animation->clip;
                    const auto script = std::ranges::find_if(content::gorilla_scripts, [&](const auto& declared) {
                        return declared.start.index == sprite.gorilla_script;
                    });
                    if (script != std::end(content::gorilla_scripts)) instance.state = script->name;
                }
                if (gorilla_parts != kBossPartSlots) instance.check = def::CatalogInstance::Check::partial;
                instances.push_back(std::move(instance));
            }
        }
        if (const def::VisualId id{content::minotaur_slot, 0}; snapshot.find(id)) {
            const auto& record = *scene.game.minotaur_panel;
            const auto parts = std::ranges::count(snapshot.objects(), id, &def::VisualObject::visual_owner);
            panel = parts == 1 + MinotaurPanel::columns * MinotaurPanel::rows;
            instances.push_back({id, content::minotaur, content::minotaur_look(record.pose),
                record.defeated ? "defeated" : "fighting", {}, {},
                panel ? def::CatalogInstance::Check::whole : def::CatalogInstance::Check::partial});
        }
        audit.observe(snapshot, instances, cues);
        const unsigned rank = hero_blink + 2 * panel + 4 * (gorilla_drawn == kBossPartSlots);
        audit.capture(snapshot, 320, 200, 1 + rank);
        blink |= hero_blink;
        gorilla |= gorilla_drawn == kBossPartSlots;
    }

    def::PackCatalog catalog;
    def::CatalogAudit audit;
    bool blink{}, gorilla{};

private:
    static def::PackCatalog make_catalog(const assets::AssetStore& store) {
        const render::SpriteSource sprites(store.assets().sprites);
        const auto level = store.load_level(kLevelMinotaur);
        auto catalog = render::level_pack({&level, 1}, {&store.assets(), nullptr, &sprites});
        audio::declare_audio(catalog, engine_assets(store));
        return catalog;
    }

};

inspection::GorillaCoverage gorilla;

constexpr int kKeyTick = 10;         // semantic.py KEYTICK
constexpr int kPlatformWatch = 160;  // semantic.py WATCH
constexpr u32 kFnvStart = 0x811C9DC5u;
constexpr std::int64_t kMs = 1'000'000;

bool g_facts = false;   // --facts: every fact of every tick (compare with semantic.py --facts)

struct Change { int tick; std::string name; unsigned value; };
struct Hold { int from, to; std::vector<u8> keys; };
struct Case {
    std::string id, about;
    int level = 0, from_level = -1, hero_x = 0, hero_y = 0, ticks = 0, levels = 1;
    bool expert = false, from_expert = false, from_exit = false, hero = false;
    unsigned clock = 0;
    std::vector<Change> changes;
    std::vector<Hold> holds;
    std::vector<std::string> expect;
    // The way in: a bonus room or second part is the second level of the run, and the restart at
    // the chosen place takes one tick.
    int first_level() const { return from_level >= 0 ? 1 : 0; }
    int first_tick() const { return hero ? 1 : 0; }
};

std::string num(long v) { return std::to_string(v); }
std::string hex(unsigned v) {
    char b[16];
    std::snprintf(b, sizeof b, "%X", v);
    return b;
}
int sx(u16 v) { return static_cast<i16>(v); }
std::string xy(int x, int y) { return num(x) + "," + num(y); }
u32 fnv(u32 h, const std::string& t) {
    for (const char c : t) h = (h ^ static_cast<u8>(c)) * 0x01000193u;
    return h;
}

// FNV-1a 64 over the level's tiles, a row of 256 at a time, with the traces' start value
// (verification/TRACE.md, "Hashes").
std::string map_hash(const GameState& s) {
    u64 h = 0x14650FB0739D0383u;
    for (std::size_t i = 0; i < std::size_t{s.level.map_rows} * 256u; ++i) h = (h ^ s.level.map[i]) * 0x100000001B3u;
    char b[20];
    std::snprintf(b, sizeof b, "%016llX", static_cast<unsigned long long>(h));
    return b;
}

// ---- the facts of a tick ---------------------------------------------------------------------

struct Tick { Facts event, motion, hidden; };

unsigned item_type(u16 frame) { return ((frame & 0x1FFFu) - 0x35u) & 0x1FFFu; }

// `over`: the game-over screen ran in this tick. It draws its letters and items with the play
// field's sprite records (the hero's too) and its own view, bobbing until a key: after it there is
// no play field. `ending`: the ending ran, whose pictures the original loads over the level's map.
Tick facts(const GameState& s, bool over, bool ending) {
    static constexpr const char* kActions[] = {"idle", "run", "jump", "strike", "creep", "crouch", "strike-up", "strike-low", "hurt"};
    Tick t;
    Facts &ev = t.event, &mo = t.motion, &hi = t.hidden;
    const PlayerSlot& p = s.slots.player;
    const PerLifeBlock& f = s.per_life;
    const GameProgress& g = s.game;
    const int px = sx(p.x), py = sx(p.y);
    const u8 action = p.current_anim_id.value;
    ev["action"] = action < std::size(kActions) ? kActions[action] : "none";
    const GroundContact contact = f.player.ground_contact;
    ev["air"] = contact == GroundContact::None || contact == GroundContact::Landed ? "0" : contact == GroundContact::InAir ? "1" : "above";
    ev["ride"] = num(f.player.on_platform);
    ev["fly"] = num(f.player.has_glider);
    ev["glide"] = num(f.player.flight != 0);   // soaring: speed and pitch instead of actions
    ev["hurt"] = num(p.blink != 0);
    ev["lives"] = num(g.lives);
    ev["energy"] = num(s.per_life.health.hearts);
    ev["food"] = num(f.health.pieces);
    ev["score"] = std::to_string(g.score);
    ev["bonus-lives"] = num(g.extra_life_blocks);
    ev["weapon"] = num(g.player_weapon_type);
    ev["letters"] = hex(g.bonus_letter_mask);
    ev["keys"] = hex(g.special_item_mask);
    ev["items"] = num(s.level.level_items_collected);
    ev["secrets"] = num(s.level.secret_cells_revealed);
    ev["totals"] = num(s.level.level_item_total) + "," + num(s.level.secret_cell_total);   // what the tally counts against
    ev["checkpoint"] = xy(as_unsigned(s.level.checkpoint_x), as_unsigned(s.level.checkpoint_y));
    ev["transformed"] = num(f.world.enemy_transform_timer != 0);
    ev["dark"] = num(f.lights.off);
    ev["locked"] = num(f.follow.scroll_follow_gate);
    mo["hero"] = xy(px, py) + "," + xy(sx(p.vel_x), sx(p.vel_y)) + ((p.facing & 0x80) ? ",L" : ",R");
    mo["view"] = xy(s.camera.camera_col * 16, s.camera.camera_row * 16 + f.follow.fine_scroll);
    hi["timers"] = num(p.blink) + "," + num(f.player.attack_recovery_timer) + "," + num(f.player.charge_level) + "," + num(f.world.enemy_transform_timer) + "," +
                   num(f.player.landing_block_timer) + "," + num(f.player.jump_cooldown);
    hi["flight"] = num(s.session.glider_pitch) + "," + num(f.player.glider_lift) + "," + num(f.player.glider_run_up);
    for (std::size_t i = 0; i < s.live.pickups.size(); ++i) {
        const auto& e = s.live.pickups[i];
        if (e.frame != assets::kPickupUnused) ev["item" + num(static_cast<long>(i))] = hex(item_type(e.frame));
    }
    for (std::size_t i = 0; i < s.live.cell_changes.size(); ++i) {
        const auto& c = s.live.cell_changes[i];
        if (c.cell == assets::kCellConsumed) continue;
        ev["cell" + num(static_cast<long>(i))] = (c.timer_flags & 0x80) ? "armed" + num(c.timer_flags & 0x3F) : "closed0";
    }
    for (std::size_t i = 0; i < s.live.proximity_triggers.size(); ++i) {
        const auto& r = s.live.proximity_triggers[i];
        if (r.map_offset == assets::kProximityUnused) continue;
        ev["block" + num(static_cast<long>(i))] =
            r.state == assets::kProximityIdle ? "done" : r.state == assets::kProximityFired ? "rising" + num(r.steps) : "armed";
    }
    if (!over && !ending) hi["map"] = map_hash(s);   // every tile of the level: secret cells, risen blocks
    for (std::size_t i = 0; i < s.live.spawners.count; ++i) {
        const auto& e = s.live.spawners.records[i];
        char b[8];
        std::snprintf(b, sizeof b, "%02X:%02X", e.flags, e.hp);
        hi["creature" + num(static_cast<long>(i))] = b;
    }
    if (over) mo.clear();
    std::vector<std::tuple<int, int, int, const CreatureSlot*>> foes;
    for (const CreatureSlot& c : s.slots.creatures)
        if (!over && !c.is_free()) foes.emplace_back(c.owner.index, sx(c.x), sx(c.y), &c);
    std::stable_sort(foes.begin(), foes.end(), [](const auto& a, const auto& b) {
        return std::tie(std::get<0>(a), std::get<1>(a), std::get<2>(a)) < std::tie(std::get<0>(b), std::get<1>(b), std::get<2>(b));
    });
    std::map<int, int> seen;
    for (const auto& [owner, x, y, c] : foes) {
        const int n = ++seen[owner];
        const std::string name = "foe" + num(owner) + (n == 1 ? "" : "." + num(n));
        ev[name] = (c->state == kCreatureDying ? "dying" : num(c->state)) + ",hp" + num(c->hit_points);
        mo[name + "@"] = xy(x, y) + ((c->vel_x & 0x8000) ? ",L" : ",R");
    }
    std::vector<std::tuple<int, int, int, int, int>> shots;
    for (const ProjectileSlot& q : s.slots.projectiles)
        if (!over && !q.is_free()) shots.emplace_back(q.kind, sx(q.x), sx(q.y), sx(q.vel_x), sx(q.vel_y));
    std::sort(shots.begin(), shots.end());
    for (std::size_t n = 0; n < shots.size(); ++n) {
        const auto& [kind, x, y, vx, vy] = shots[n];
        mo["shot" + num(static_cast<long>(n))] = num(kind) + ":" + xy(x, y) + "," + xy(vx, vy);
    }
    std::vector<std::tuple<std::string, int, int>> loot;
    for (unsigned i = 0; i < kParticleSlots; ++i) {
        const PoolSlot& q = s.slots.pool[i];
        const unsigned fr = q.frame & 0x1FFFu;
        if (!over && !q.is_free() && sx(q.life) > 0) loot.emplace_back(fr >= 0x46 && fr <= 0x49 ? "food" : hex(item_type(q.frame)), sx(q.x), sx(q.y));
    }
    if (!loot.empty()) {
        std::sort(loot.begin(), loot.end());
        std::string all;
        for (const auto& [n, x, y] : loot) all += (all.empty() ? "" : " ") + n + ":" + xy(x, y);
        mo["loot"] = num(static_cast<long>(loot.size()));
        hi["loot"] = all;
    }
    for (unsigned i = 0; i < kLeafSlots; ++i) {
        const TerrainSlot& q = s.slots.terrain[kTerrainDrawSlots + i];
        if (!over && !q.is_free()) mo["leaf" + num(i)] = xy(sx(q.x), sx(q.y));
    }
    for (unsigned i = 0; i < kBossPartSlots; ++i) {
        const BossPartSlot& q = s.slots.boss_parts[i];
        if (!over && !q.is_free()) hi["part" + num(i)] = xy(sx(q.x), sx(q.y));
    }
    for (std::size_t i = 0; i < s.live.platforms.size(); ++i) {
        const auto& e = s.live.platforms[i];
        if (e.sprite == assets::kPlatformFree) continue;
        const std::string name = "platform" + num(static_cast<long>(i));
        hi[name] = xy(sx(e.x), sx(e.y));
        if (!over && std::abs(sx(e.x) - px) <= kPlatformWatch) mo[name] = hi[name];
    }
    const auto& b = s.live.boss;
    if (b.boss_state != assets::kBossInactive) {
        ev["boss"] = num(b.boss_state) + ",hp" + num(sx(b.boss_energy));
        mo["boss@"] = xy(sx(b.boss_x), sx(b.boss_y));
    }
    if (g.current_level == 5 && s.level5.tree_hits_left) {   // set when the fight starts
        ev["tree"] = num(index_of(s.level5.tree_phase)) + ",hp" + num(s.level5.tree_hits_left);
        mo["tree@"] = xy(s.level5.tree_step_timer, s.level5.tree_steps_left) + "," + num(s.level5.tree_hit_recoil);
    }
    if (g.current_level == 9) {
        ev["idol"] = num(s.level9.level9_schedule_cursor.index) + ",hp" + num(s.level9.level9_boss_energy);
        hi["idol"] = xy(s.level9.level9_repeats_left, s.level9.level9_hit_cycle);
    }
    return t;
}

// ---- the setup a case may ask for (scenario.py SETUP) ------------------------------------------

void apply(GameState& s, const std::string& n, unsigned v) {
    const u8 b = static_cast<u8>(v);
    const u16 w = static_cast<u16>(v);
    if (n == "lives") s.game.lives = b;
    else if (n == "energy") s.per_life.health.hearts = b;
    else if (n == "energy_pieces") s.per_life.health.pieces = b;
    else if (n == "score_low") s.game.score = (s.game.score & 0xFFFF0000u) | w;
    else if (n == "score_high") s.game.score = (s.game.score & 0xFFFFu) | u32{w} << 16;
    else if (n == "extra_life_blocks") s.game.extra_life_blocks = w;
    else if (n == "weapon") s.game.player_weapon_type = b;
    else if (n == "bonus_letters") s.game.bonus_letter_mask = b;
    else if (n == "key_items") s.game.special_item_mask = b;
    else if (n == "gliding") s.per_life.player.flight = b;
    else if (n == "lights_off") s.per_life.lights.off = b != 0;
    else if (n == "transform_timer") s.per_life.world.enemy_transform_timer = w;
    else if (n == "level_end") s.per_life.outcome.level_end = static_cast<LevelEnd>(b);
    else if (n == "end_signal") s.per_life.outcome.game_end = static_cast<GameEnd>(b);
    else if (n == "respawn") s.per_life.outcome.respawn.frames = b;
    else if (n == "boss_energy") s.live.boss.boss_energy = w;
    else if (n == "level9_boss_energy") s.level9.level9_boss_energy = w;
    else if (n == "level5_hits_left") s.level5.tree_hits_left = b;
    else if (n == "level5_phase") s.level5.tree_phase = static_cast<TreePhase>(w);
    else if (n == "slow_ticks") s.clocks.slow_tick_count = w;
    else if (n == "random_seed") s.rng.random_seed = w;
    else if (n == "exit_level") s.game.current_level = b;
    else if (n == "checkpoint_x") s.level.checkpoint_x = w;
    else if (n == "checkpoint_y") s.level.checkpoint_y = w;
    else if (n == "flying") {   // as the wings item does it: the action is chosen anew
        s.per_life.player.has_glider = b != 0;
        if (b) s.slots.player.current_anim_id = PlayerAnim::Restart;
    } else throw std::runtime_error("unknown setup: " + n);
}

u8 key_code(const std::string& n) {
    static const std::map<std::string, int> kCodes = {{"left", 0x4B}, {"right", 0x4D}, {"up", 0x48},  {"down", 0x50}, {"fire", 0x39},
                                                     {"look", 0x4C}, {"enter", 0x1C}, {"f1", 0x3B}, {"f2", 0x3C},   {"p", 0x19}};
    return static_cast<u8>(kCodes.at(n));
}

// ---- one run -----------------------------------------------------------------------------------

class Replay {
public:
    Replay(const assets::AssetStore& store, const Case& c, CatalogRoutes* catalog = nullptr, unsigned route = 0)
        : c_(c), store_(store), catalog_(catalog), route_(route) {
        if (catalog_) catalog_->audit.route(c.id);
        Game::Options o;
        Game::DirectStart ds;
        ds.level = static_cast<u8>(c.from_level >= 0 ? c.from_level : c.level);
        ds.expert = c.from_level >= 0 ? c.from_expert : c.expert;
        o.direct_start = ds;
        o.collect_scenes = catalog_ != nullptr;
        o.collect_audio_events = o.collect_scenes;
        o.observer = [this](const FlowEvent& e, const Game&) { on_event(e); };
        o.audio_observer = [this](const AudioCommand& a) {
            if (!front_end_done_) return;
            if (a.kind == AudioCommandKind::SoundEffect) sounds_.push_back("!sound:" + num(a.id));
            if (a.kind == AudioCommandKind::SongBegin) sounds_.push_back("!music:" + num(a.id));
        };
        game_ = std::make_unique<Game>(store, GameConfig{}, std::move(o));
    }

    std::vector<std::string> run() {
        constexpr std::int64_t kLimitMs = 600'000;
        for (std::int64_t ms = 0; !stopped_ && ms < kLimitMs; ++ms) {
            unattended(ms);
            game_->advance(LogicalDuration::from_ns(kMs));
            if (catalog_) observe_catalog();
            if (ticked_) {
                last_tick_ms_ = ms;
                ticked_ = false;
            }
        }
        if (hash_ != kFnvStart) out_.push_back(last_key_ + " # " + hash_text());
        if (menu_) out_.push_back("- !menu");
        return std::move(out_);
    }

private:
    void observe_catalog() {
        for (const auto& audio : game_->take_audio_events())
            if (audio.command.kind == AudioCommandKind::SoundEffect || audio.command.kind == AudioCommandKind::SongBegin)
                pending_cues_.push_back(audio);
        auto next = pending_cues_.begin();
        for (const auto& publication : game_->take_scenes()) {
            std::vector<def::SoundEmission> cues;
            for (; next != pending_cues_.end() && next->at <= publication.at; ++next) {
                const auto& a = next->command;
                cues.push_back({a.kind == AudioCommandKind::SoundEffect ? audio::effect_binding(a.id) : audio::music_binding(a.id),
                                a.source.origin});
            }
            catalog_->observe(publication.scene, route_, cues);
        }
        pending_cues_.erase(pending_cues_.begin(), next);
    }

    // What the reference run does where the game waits for a key: RETURN after three seconds
    // without a tick, again every 1.2 s; P released and pressed again in the pause.
    void unattended(std::int64_t ms) {
        for (std::size_t i = 0; i < due_.size();) {
            if (due_[i].first <= ms) {
                game_->key_event(Key::Enter, due_[i].second);
                due_.erase(due_.begin() + static_cast<std::ptrdiff_t>(i));
            } else ++i;
        }
        if (in_tick_ && pause_ > 0) {
            if (pause_ == 1 || (pause_ == 2 && ms - pause_ms_ >= 500) || (pause_ == 3 && ms - pause_ms_ >= 100)) {
                game_->key_event(Key::P, pause_ == 2);
                pause_ = pause_ == 3 ? 0 : pause_ + 1;
                pause_ms_ = ms;
            }
            return;
        }
        if (game_->state().flow.program == ProgramPhase::WorldMap || ms - last_tick_ms_ < 3000 || ms - last_tap_ms_ < 1200) return;
        game_->key_event(Key::Enter, true);
        due_.emplace_back(ms + 100, false);
        last_tap_ms_ = ms;
    }

    std::string key() const { return num(level_ - c_.first_level()) + ":" + num(tick_ - (level_ == c_.first_level() ? c_.first_tick() : 0)); }
    bool in_case() const { return level_ > c_.first_level() || (level_ == c_.first_level() && tick_ >= c_.first_tick()); }
    std::string hash_text() const {
        char b[16];
        std::snprintf(b, sizeof b, "%08x", hash_);
        return b;
    }

    void tick_begin() {
        GameState& s = game_->debug_state();
        if (level_begins_) {
            level_begins_ = false;
            ++level_;
            tick_ = -1;
            if (level_ >= c_.levels + c_.first_level()) {
                stopped_ = true;
                return;
            }
            if (level_ > c_.first_level()) {
                out_.push_back(num(level_ - c_.first_level()) + ":- !enter:" + num(s.game.current_level));
                before_ = {};
                fresh_ = true;
                shown_ = {};
            }
        }
        if (total_ >= c_.ticks + c_.first_tick() + c_.first_level()) {
            stopped_ = true;
            return;
        }
        ++tick_;
        ++total_;
        ticked_ = true;
        if (c_.from_level >= 0 && level_ == 0 && tick_ == 0) {
            if (c_.from_exit) s.game.current_level = static_cast<u8>(c_.level - 1);
            s.per_life.outcome.level_end = c_.from_exit ? LevelEnd::Exit : LevelEnd::Warp;
        }
        if (level_ == c_.first_level()) {
            if (c_.hero && tick_ == 0) {
                s.game.lives = 9;
                s.level.checkpoint_x = static_cast<u16>(c_.hero_x);
                s.level.checkpoint_y = static_cast<u16>(c_.hero_y);
                s.per_life.outcome.respawn.start();
            }
            for (const Change& q : c_.changes)
                if (q.tick + c_.first_tick() == tick_) apply(s, q.name, q.value);
            if (tick_ == c_.first_tick()) s.clocks.slow_tick_count = static_cast<u16>(c_.clock);
        }
        std::array<bool, 128> want{};
        if (c_.levels > 1 || level_ == c_.first_level())
            for (const Hold& h : c_.holds)
                if (tick_ >= h.from + c_.first_tick() && tick_ <= h.to + c_.first_tick())
                    for (const u8 k : h.keys) want[k] = true;
        for (unsigned k = 2; k < 128; ++k)
            if (!want[k] && s.input.key_down_table[k]) game_->debug_keyboard_byte(static_cast<u8>(k | 0x80));
        for (unsigned k = 2; k < 128; ++k)
            if (want[k] && !s.input.key_down_table[k]) game_->debug_keyboard_byte(static_cast<u8>(k));
        if (want[key_index(Key::P)]) pause_ = 1;
        in_tick_ = true;
    }

    void tick_end() {
        in_tick_ = false;
        const std::vector<std::string> flow = std::move(flow_), sounds = std::move(sounds_);
        const std::map<std::string, int> frames = std::move(frames_);
        flow_.clear(), sounds_.clear(), frames_.clear();
        if (!in_case()) return;
        const bool over = frames.contains("gameover");   // it lasts until a key: no length to compare
        if (!over) gorilla.record(game_->state(), game_->scene().game);
        const Tick t = facts(game_->state(), over, std::find(flow.begin(), flow.end(), "!ending") != flow.end());
        last_key_ = key();
        if (fresh_) {   // the level's lists are the level's, not the case's
            for (const auto& [k, v] : t.event)
                for (const std::string_view list : {"item", "cell", "block"})
                    if (k.starts_with(list) && k.size() > list.size() && k[list.size()] >= '0' && k[list.size()] <= '9') before_[k] = v;
            fresh_ = false;
        }
        std::string line;
        for (const auto& [k, v] : t.event) {
            const auto it = before_.find(k);
            if (it == before_.end() || it->second != v) line += " " + k + "=" + v;
        }
        for (const auto& [k, v] : before_)
            if (!t.event.contains(k)) line += " " + k + "=-";
        for (const std::string& n : flow) line += " " + n;
        for (const std::string& n : sounds) line += " " + n;
        if (over) line += " !game-over";
        for (const auto& [k, n] : frames)
            if (k != "gameover") line += " !frames:" + k + "=" + num(n);
        before_ = t.event;
        if (!line.empty()) out_.push_back(last_key_ + line);
        Facts every = t.event;
        for (const auto& [k, v] : t.motion) every[k + "~"] = v;
        for (const auto& [k, v] : t.hidden) every[k + "^"] = v;
        if (g_facts) {
            std::string all;
            for (const auto& [k, v] : every) all += (all.empty() ? "" : "; ") + k + "=" + v;
            out_.push_back(last_key_ + " = " + all);
        }
        for (const auto& [k, v] : every) hash_ = fnv(hash_, k + "=" + v + "\n");
        if (std::stoi(last_key_.substr(last_key_.find(':') + 1)) % kKeyTick == 0) {
            std::string moved;
            for (const auto& [k, v] : t.motion) {
                const auto it = shown_.find(k);
                if (it == shown_.end() || it->second != v) moved += " " + k + "=" + v;
            }
            for (const auto& [k, v] : shown_)
                if (!t.motion.contains(k)) moved += " " + k + "=-";
            shown_ = t.motion;
            out_.push_back(last_key_ + " >" + (moved.empty() ? " " : moved));
            out_.push_back(last_key_ + " # " + hash_text());
            hash_ = kFnvStart;
        }
    }

    void on_event(const FlowEvent& e) {
        if (stopped_) return;
        switch (e.kind) {
        case FlowEventKind::LevelStart: level_begins_ = played_ = true; break;
        case FlowEventKind::TickBegin: tick_begin(); break;
        case FlowEventKind::SequenceBegin:
            if (!in_tick_) break;
            if (e.sequence == SequenceKind::GameOver || e.sequence == SequenceKind::Cave) break;
            switch (e.path) {
            case LevelPath::Exit: flow_.push_back("!exit"); break;
            case LevelPath::Warp: flow_.push_back("!warp"); break;
            case LevelPath::WarpReturn: flow_.push_back("!warp-back"); break;
            case LevelPath::Respawn: flow_.push_back("!respawn"); break;
            case LevelPath::LifeLost: flow_.push_back("!life-lost"); break;
            case LevelPath::Ending: flow_.push_back("!ending"); break;
            case LevelPath::None: break;
            }
            break;
        case FlowEventKind::NestedFrameEnd: {
            if (!in_tick_) break;
            static constexpr const char* kNames[] = {"none", "exit", "bounce", "cave", "gameover"};
            ++frames_[kNames[static_cast<unsigned>(e.sequence)]];
            break;
        }
        case FlowEventKind::LevelEnd:
            if (!in_tick_) break;
            flow_.push_back("!leave:" + num(game_->state().game.current_level));
            tick_end();
            break;
        case FlowEventKind::TickEnd:
            if (in_tick_) tick_end();
            break;
        case FlowEventKind::FrontEndEntry:
            if (played_) stopped_ = menu_ = true;
            break;
        case FlowEventKind::FrontEndExit: front_end_done_ = true; break;
        case FlowEventKind::Respawn:
        case FlowEventKind::EffectParticles: break;
        }
    }

    const Case& c_;
    const assets::AssetStore& store_;
    CatalogRoutes* catalog_ = nullptr;
    unsigned route_ = 0;
    std::vector<AudioEvent> pending_cues_;
    std::unique_ptr<Game> game_;
    std::vector<std::string> out_, flow_, sounds_;
    std::map<std::string, int> frames_;
    Facts before_, shown_;
    std::string last_key_;
    u32 hash_ = kFnvStart;
    int level_ = -1, tick_ = -1, total_ = 0, pause_ = 0;
    std::int64_t last_tick_ms_ = 0, last_tap_ms_ = 0, pause_ms_ = 0;
    std::vector<std::pair<std::int64_t, bool>> due_;
    bool level_begins_ = false, played_ = false, in_tick_ = false, stopped_ = false, menu_ = false, ticked_ = false, fresh_ = true, front_end_done_ = false;
};

// ---- the corpus file ------------------------------------------------------------------------------

struct Corpus {
    std::vector<Case> cases;
    std::map<int, std::pair<std::string, std::string>> files;   // level -> file name, FNV-1a of the recorded game data
};

Corpus read_corpus(const std::string& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("cannot read " + path);
    Corpus r;
    Case c;
    bool expect = false;
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line == "end") {
            r.cases.push_back(std::move(c));
            c = {};
            expect = false;
        } else if (expect) {
            c.expect.push_back(line);
        } else if (!line.empty() && line[0] != '#') {
            std::istringstream w(line);
            std::string op, a;
            w >> op;
            if (op == "case") w >> c.id;
            else if (op == "about") c.about = line.substr(6);
            else if (op == "file") {
                int lv = 0;
                w >> lv;
                w >> r.files[lv].first >> r.files[lv].second;
            } else if (op == "level") {
                w >> c.level >> a;
                c.expert = a == "expert";
            } else if (op == "from") {
                std::string how;
                w >> c.from_level >> a >> how;
                c.from_expert = a == "expert";
                c.from_exit = how == "exit";
            } else if (op == "hero") {
                c.hero = true;
                w >> c.hero_x >> c.hero_y;
            } else if (op == "clock") w >> c.clock;
            else if (op == "ticks") w >> c.ticks >> a >> c.levels;
            else if (op == "set") {
                int t = 0;
                w >> t;
                while (w >> a) {
                    const std::size_t e = a.find('=');
                    c.changes.push_back({t, a.substr(0, e), static_cast<unsigned>(std::stol(a.substr(e + 1)))});
                }
            } else if (op == "keys") {
                Hold h{};
                w >> h.from >> h.to;
                while (w >> a) h.keys.push_back(key_code(a));
                c.holds.push_back(std::move(h));
            } else if (op == "expect") expect = true;
            else if (op != "status") throw std::runtime_error(path + ": unknown line: " + line);
        }
    }
    return r;
}

std::string fnv64(const std::vector<u8>& d) {
    u64 h = 0xCBF29CE484222325ULL;
    for (const u8 b : d) h = (h ^ b) * 0x100000001B3ULL;
    char t[24];
    std::snprintf(t, sizeof t, "%016llx", static_cast<unsigned long long>(h));
    return t;
}

}  // namespace

int main(int argc, char** argv) {
    pre2::set_slot_identity_check(true);   // render-slot identity, in every build (present.hpp)
    std::string data, only;
    auto report = def::catalog_report_path();
    std::vector<std::string> paths;
    bool print = false, quick = false, check_gorilla = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--case" && i + 1 < argc) only = argv[++i];
        else if (a == "--print") print = true;
        else if (a == "--quick") quick = true;
        else if (a == "--check-gorilla") check_gorilla = true;
        else if (a == "--catalog-report" && i + 1 < argc) report = argv[++i];
        else if (a == "--facts") print = g_facts = true;
        else if (data.empty()) data = a;
        else paths.push_back(a);
    }
    if (paths.empty()) {
        std::fprintf(stderr, "usage: replay_test <game-data> <corpus file>... [--case <id>] [--print | --facts] [--quick]\n");
        return 2;
    }
    try {
        const assets::FolderSource source{std::filesystem::path(data)};
        const assets::AssetStore store(source);
        std::unique_ptr<CatalogRoutes> catalog;
        if (!report.empty()) catalog = std::make_unique<CatalogRoutes>(store);
        int ran = 0, bad = 0, skipped = 0;
        for (const std::string& path : paths) {
            const Corpus corpus = read_corpus(path);
            std::set<int> other;   // levels whose file is not the recorded one
            for (const auto& [lv, f] : corpus.files)
                if (fnv64(source.read(f.first)) != f.second) other.insert(lv);
            for (const Case& c : corpus.cases) {
                if (!only.empty() && c.id != only) continue;
                if (other.contains(c.level) || (c.from_level >= 0 && other.contains(c.from_level))) {
                    ++skipped;
                    continue;
                }
                ++ran;
                const std::vector<std::string> got = Replay(store, c, catalog.get(), unsigned(ran)).run();
                if (print)
                    for (const std::string& l : got) std::printf("%s\n", l.c_str());
                std::size_t i = 0;
                while (i < got.size() && i < c.expect.size() && got[i] == c.expect[i]) ++i;
                if (i == got.size() && i == c.expect.size()) continue;
                ++bad;
                std::printf("%s: %s\n  %s\n  expected: %s\n  native:   %s\n", path.c_str(), c.id.c_str(), c.about.c_str(),
                            i < c.expect.size() ? c.expect[i].c_str() : "(end)", i < got.size() ? got[i].c_str() : "(end)");
                if (quick) return 1;
            }
        }
        if (check_gorilla && ran && !bad) gorilla.verify(only.empty() && !skipped);
        int audit_result = 0;
        if (catalog && ran && !bad) {
            audit_result = catalog->audit.finish(report);
            if (check_gorilla && only.empty() && !skipped && !(catalog->blink && catalog->gorilla))
                throw std::runtime_error("Catalogue routes did not show a complete gorilla and an independently blinking hero");
        }
        std::printf("%d cases, %d differ, %d skipped (other level data)\n", ran, bad, skipped);
        return bad ? 1 : ran ? audit_result : 77;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "behaviour test: %s\n", e.what());
        return 1;
    }
}
