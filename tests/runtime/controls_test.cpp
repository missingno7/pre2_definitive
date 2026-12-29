// The responsive controls (game/controls.hpp) in real play.
//
//   1. A tap of any length at any moment of a gameplay frame makes the hero jump (with the original
//      controls short ones are lost: shown for comparison).
//   2. A jump asked for in the air shortly before the landing is made on the first frame the
//      original allows one, and the hero keeps running meanwhile; one asked for long before is not.
//   3. The newer of two opposite directions counts; Left and Right pressed together by a hero who
//      stands still are the look-around; an attack tapped during a swing follows it.
//   4. Nothing a player of the original could not do: seeded play on every level is played again
//      with the original controls and keys timed to give the same inputs, and is the same game.
//   5. A demo is untouched by the request.
//
// Usage: pre2-controls-test <game-data-folder> [FIRST LAST]: with two numbers only 4, for these
// seeds (the test plays seed 1; more were played when the controls were written). Exit 0 = pass, 1 = failure, 2 = no data.
#include <array>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <vector>

#include "assets/source.hpp"
#include "assets/store.hpp"
#include "game/controls.hpp"
#include "runtime/game.hpp"

namespace {

using namespace pre2;

int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok && ++failures <= 40) std::printf("FAIL %s\n", what.c_str());
}
constexpr LogicalDuration ms(i64 n) { return LogicalDuration::from_ns(n * 1'000'000); }

Game::Options start(u8 level, bool responsive) {
    Game::Options o;
    o.direct_start = Game::DirectStart{level, false};
    o.responsive_controls = responsive;
    return o;
}

const PlayerSlot& hero(const Game& g) { return g.state().slots.player; }
const PlayerLife& life(const Game& g) { return g.state().per_life.player; }

// To the instant after the next gameplay frame.
void next_frame(Game& g) {
    const u32 frame = g.scene().sim_frame;
    const LogicalTime limit = g.now() + ms(2'000);
    while (g.scene().sim_frame == frame && g.now() < limit) g.advance(LogicalDuration::from_ns(1'000'000));
}
void frames(Game& g, int n) {
    while (n-- > 0) next_frame(g);
}
void to_play(Game& g) {
    while (g.scene().sim_frame < 60) g.advance(ms(10));
    next_frame(g);
}

int lost_taps(const assets::AssetStore& store, bool responsive, int length_ms) {
    int lost = 0;
    for (int phase = 0; phase < 41; phase += 4) {
        Game g(store, GameConfig{}, start(0, responsive));
        to_play(g);
        g.advance(ms(phase));
        const i16 y = hero(g).y;
        g.key_event(Key::Up, true);
        g.advance(ms(length_ms));
        g.key_event(Key::Up, false);
        bool jumped = false;
        for (int i = 0; i < 6; ++i) {
            next_frame(g);
            jumped = jumped || hero(g).y < y;
        }
        lost += !jumped;
    }
    return lost;
}

// Frames from the landing of a running jump to the next take-off when Up is tapped `early` frames
// before the landing (-1: none within 20 frames), and the slowest speed on the ground meanwhile.
struct Rejump {
    int frames = -1;
    int slowest = 1000;
};
Rejump rejump(const assets::AssetStore& store, bool responsive, int early, bool hold) {
    int landing = 0;
    for (int pass = 0;; ++pass) {   // the first pass finds the frame of the landing
        Game g(store, GameConfig{}, start(0, responsive));
        to_play(g);
        g.key_event(Key::Right, true);
        frames(g, 8);
        g.key_event(Key::Up, true);
        frames(g, 4);
        g.key_event(Key::Up, false);
        for (int f = 0; f < 60; ++f) {
            if (pass == 1 && f == landing - early) {
                g.key_event(Key::Up, true);
                if (!hold) {
                    g.advance(ms(15));
                    g.key_event(Key::Up, false);
                }
            }
            next_frame(g);
            if (pass == 0 && life(g).ground_contact == GroundContact::Landed) {
                landing = f;
                break;
            }
            if (pass == 1 && f >= landing) {
                Rejump r;
                for (int n = 0; n < 20; ++n, next_frame(g)) {
                    if (life(g).jump_frame != 0) {
                        r.frames = n;
                        return r;
                    }
                    r.slowest = std::min<int>(r.slowest, hero(g).vel_x);
                }
                return r;
            }
        }
    }
}

void directions(const assets::AssetStore& store) {
    for (const bool responsive : {false, true}) {
        Game g(store, GameConfig{}, start(0, responsive));
        to_play(g);
        g.key_event(Key::Right, true);
        frames(g, 12);
        g.key_event(Key::Left, true);   // Right still down
        frames(g, 2);
        check((hero(g).facing == -1) == responsive, "the newer direction counts with the responsive controls only");
        frames(g, 20);
        check((hero(g).vel_x < 0) == responsive, "and the hero runs there");
    }
    Game g(store, GameConfig{}, start(0, true));
    to_play(g);
    g.key_event(Key::Right, true);
    g.key_event(Key::Left, true);
    frames(g, 3);
    check(hero(g).vel_x == 0 && hero(g).sub_anim_key == PlayerAnim::LookAround, "both pressed standing still: the look-around");
    // The jump out of a crouch with Down still held.
    Game c(store, GameConfig{}, start(0, true));
    to_play(c);
    c.key_event(Key::Down, true);
    frames(c, 4);
    c.key_event(Key::Up, true);
    frames(c, 2);
    check(hero(c).vel_y < 0, "a jump with Down still held");
}

void attacks(const assets::AssetStore& store) {
    int swings[2] = {0, 0};
    for (const bool responsive : {false, true}) {
        Game g(store, GameConfig{}, start(0, responsive));
        to_play(g);
        g.key_event(Key::Space, true);
        next_frame(g);
        g.key_event(Key::Space, false);
        frames(g, 4);   // in the swing
        g.key_event(Key::Space, true);
        g.advance(ms(5));
        g.key_event(Key::Space, false);
        bool swinging = true;
        ++swings[responsive];
        for (int f = 0; f < 30; ++f) {
            next_frame(g);
            const bool now = life(g).attack_anim_lock != 0;
            if (now && !swinging) ++swings[responsive];
            swinging = now;
        }
    }
    check(swings[0] == 1 && swings[1] == 2, "a tap during a swing gives one more swing (" + std::to_string(swings[0]) + ", " + std::to_string(swings[1]) + ")");
}

// The strikes that follow a tap of Fire, alone or with Up, `after` frames into a swing or after a
// jump began to fall; and the jumps.
struct Follow {
    int strikes = 0, jumps = 0;
};
Follow tap_after(const assets::AssetStore& store, bool jumped, int after, bool upwards) {
    Game g(store, GameConfig{}, start(0, true));
    to_play(g);
    const Key first = jumped ? Key::Up : Key::Space;
    g.key_event(first, true);
    next_frame(g);
    g.key_event(first, false);
    if (jumped)
        for (int f = 0; f < 40 && life(g).jump_cooldown == 0; ++f) next_frame(g);
    frames(g, after);
    bool swinging = life(g).attack_anim_lock != 0;   // the swing the tap came into is not counted
    if (upwards) g.key_event(Key::Up, true);
    g.key_event(Key::Space, true);
    g.advance(ms(5));
    if (upwards) g.key_event(Key::Up, false);
    g.key_event(Key::Space, false);
    Follow r;
    for (int f = 0; f < 40; ++f) {
        next_frame(g);
        const bool now = life(g).attack_anim_lock != 0;
        if (now && !swinging && (hero(g).current_anim_id == PlayerAnim::JumpAttack) == upwards) ++r.strikes;
        swinging = now;
        r.jumps += hero(g).current_anim_id == PlayerAnim::Jump && life(g).jump_frame == 1;
    }
    return r;
}

// Up with Fire is the strike upwards: made whenever Fire alone would strike (not where the swing
// lasts longer than an early attack is remembered), and never a jump as well.
void upward_strikes(const assets::AssetStore& store) {
    int made = 0;
    for (const bool jumped : {false, true})
        for (int after = 0; after < 9; ++after) {
            const Follow plain = tap_after(store, jumped, after, false), upwards = tap_after(store, jumped, after, true);
            const std::string when = std::to_string(after) + (jumped ? " frames into the fall" : " frames into a swing");
            check(upwards.strikes == plain.strikes && upwards.strikes <= 1,
                  "strikes " + when + ": upwards " + std::to_string(upwards.strikes) + ", plain " + std::to_string(plain.strikes));
            check(upwards.jumps == 0, "a strike upwards is no jump, " + when);
            made += upwards.strikes;
        }
    std::printf("strikes upwards made: %d of 18\n", made);
    check(made >= 16, "strikes upwards are made");
}

// ---- the same game with perfectly timed keys ----------------------------------------------------

struct Tick {
    u8 inputs = 0;
    std::array<u32, 14> facts{};
    u32 epoch = 0;   // the level's load
    u32 frame = 0;   // the program's gameplay frame
    bool operator==(const Tick&) const = default;
};

Tick tick_of(const GameState& s) {
    Tick t;
    const InputState& in = s.input;
    t.inputs = static_cast<u8>((in.input_left ? kInputLeft : 0) | (in.input_right ? kInputRight : 0) | (in.input_up ? kInputUp : 0) |
                               (in.input_down ? kInputDown : 0) | (in.input_fire ? kInputFire : 0) | (in.input_look ? kInputLook : 0));
    const PlayerSlot& p = s.slots.player;
    u32 creatures = 0, map = 2166136261u;
    for (const CreatureSlot& c : s.slots.creatures) creatures = creatures * 31u + static_cast<u16>(c.x) * 7u + static_cast<u16>(c.y) * 3u + c.frame + c.hit_points;
    for (std::size_t i = 0; i < s.level.map.size(); i += 1) map = (map ^ s.level.map[i]) * 16777619u;
    const auto u = [](auto v) { return static_cast<u32>(v); };
    t.facts = {u(p.x), u(p.y), u(p.vel_x), u(p.vel_y), p.frame, u(p.facing), s.rng.random_seed, s.game.score, s.game.lives, s.per_life.health.hearts,
               s.camera.camera_col, s.camera.camera_row, creatures, map};
    t.epoch = s.present.level_epoch;
    t.frame = s.present.sim_frame;
    return t;
}

// To the first frames of the level. Levels 8 and 9 begin with a picture that waits for a key.
void enter(Game& g) {
    g.advance(ms(8'000));
    while (g.scene().sim_frame == 0 && g.now() < ms(30'000)) {
        g.key_event(Key::Space, true);
        g.advance(ms(200));
        g.key_event(Key::Space, false);
        g.advance(ms(300));
    }
    while (g.scene().sim_frame < 10 && g.now() < ms(30'000)) g.advance(ms(10));
}

void same_as_original(const assets::AssetStore& store, u8 level, unsigned seed) {
    std::vector<Tick> played;
    u64 shaped = 0;
    bool left = false;   // the level is over (a game over, the exit): the program's menus read the keys next
    {
        Game::Options o = start(level, true);
        o.observer = [&](const FlowEvent& e, const Game& g) {
            if (e.kind != FlowEventKind::TickEnd || left) return;
            const Tick t = tick_of(g.state());
            left = !played.empty() && (t.epoch != played.back().epoch || t.frame != played.back().frame + 1);
            if (left) return;
            played.push_back(t);
            u8 held = 0;
            const auto& down = g.state().input.key_down_table;
            for (const auto& [key, bit] : {std::pair{Key::Left, kInputLeft}, {Key::Right, kInputRight}, {Key::Up, kInputUp}, {Key::Down, kInputDown}, {Key::Space, kInputFire}})
                if (down[key_index(key)] != 0) held |= bit;
            shaped += held != played.back().inputs;
        };
        Game g(store, GameConfig{}, o);
        std::mt19937 rng(level + 100u * seed);
        std::array<bool, 5> held{};
        constexpr std::array<Key, 5> keys = {Key::Left, Key::Right, Key::Up, Key::Down, Key::Space};
        enter(g);
        while (played.size() < 900 && !left && g.now() < ms(90'000)) {
            g.advance(LogicalDuration::from_ns(5'000'000 + rng() % 150'000'000));
            const std::size_t k = rng() % keys.size();
            held[k] = !held[k];
            g.key_event(keys[k], held[k]);
        }
    }
    std::vector<Tick> again;
    {
        Game* game = nullptr;
        Game::Options o = start(level, false);
        o.observer = [&](const FlowEvent& e, const Game& g) {
            if (e.kind == FlowEventKind::TickEnd) again.push_back(tick_of(g.state()));
            if (e.kind != FlowEventKind::TickBegin || game == nullptr || again.size() >= played.size()) return;
            const u8 want = played[again.size()].inputs;
            for (const auto& [key, bit] : {std::pair{Key::Left, kInputLeft}, {Key::Right, kInputRight}, {Key::Up, kInputUp}, {Key::Down, kInputDown}, {Key::Space, kInputFire}}) {
                const bool down = g.state().input.key_down_table[key_index(key)] != 0;
                if (down != ((want & bit) != 0)) game->debug_keyboard_byte(static_cast<u8>(key_index(key) | (down ? 0x80u : 0u)));
            }
        };
        Game g(store, GameConfig{}, o);
        game = &g;
        enter(g);
        while (again.size() < played.size() && g.now() < ms(120'000)) g.advance(ms(10));
    }
    std::size_t same = 0;
    while (same < played.size() && same < again.size() && played[same] == again[same]) ++same;
    if (same < played.size() && same < again.size())
        for (std::size_t t = same - std::min<std::size_t>(same, 2); t < std::min(same + 2, std::min(played.size(), again.size())); ++t)
            for (const Tick* k : {&played[t], &again[t]}) {
                std::printf("  tick %zu level load %u frame %u inputs %02X:", t, k->epoch, k->frame, k->inputs);
                for (const u32 f : k->facts) std::printf(" %d", static_cast<int>(f));
                std::printf("\n");
            }
    check(same == played.size(), "level " + std::to_string(level) + ": the original with timed keys differs at tick " + std::to_string(same) + " of " + std::to_string(played.size()));
    check(played.size() > 60 && shaped > 5, "level " + std::to_string(level) + ": " + std::to_string(played.size()) + " ticks, " + std::to_string(shaped) + " with shaped inputs");
}

void demo(const assets::AssetStore& store) {
    std::array<std::vector<Tick>, 2> runs;
    for (int responsive = 0; responsive < 2; ++responsive) {
        Game::Options o;
        o.responsive_controls = responsive != 0;
        o.observer = [&](const FlowEvent& e, const Game& g) {
            if (e.kind == FlowEventKind::TickEnd && g.state().input_log.demo_playback != 0) runs[static_cast<std::size_t>(responsive)].push_back(tick_of(g.state()));
        };
        Game g(store, GameConfig{}, o);
        while (g.now() < ms(90'000)) g.advance(ms(50));
    }
    check(runs[0].size() > 200 && runs[0] == runs[1], "the demo plays the same (" + std::to_string(runs[0].size()) + " ticks)");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const assets::FolderSource source(argv[1]);
    const assets::AssetStore store(source);
    if (argc > 3) {   // more seeds: FIRST LAST
        for (int seed = std::atoi(argv[2]); seed <= std::atoi(argv[3]); ++seed)
            for (int level = 0; level < 16; ++level) same_as_original(store, static_cast<u8>(level), static_cast<unsigned>(seed));
        return failures ? 1 : 0;
    }
    for (const int length : {5, 20, 30, 60}) {
        const int original = lost_taps(store, false, length), responsive = lost_taps(store, true, length);
        std::printf("jump taps of %2d ms lost out of 11: original %d, responsive %d\n", length, original, responsive);
        check(responsive == 0, "a tap of " + std::to_string(length) + " ms counts");
        if (length == 5) check(original > 0, "the original loses short taps");
    }
    for (const int early : {1, 2, 3}) {
        const Rejump o = rejump(store, false, early, false), r = rejump(store, true, early, false);
        std::printf("tap %d frames before landing: original %d, responsive %d frames to the jump, slowest %d\n", early, o.frames, r.frames, r.slowest);
        check(o.frames < 0 && r.frames >= 0, "a jump asked for " + std::to_string(early) + " frames early is made");
    }
    const Rejump long_before = rejump(store, true, 6, false);
    check(long_before.frames < 0, "a tap long before the landing is forgotten");
    const Rejump held = rejump(store, false, 2, true), held_responsive = rejump(store, true, 2, true);
    std::printf("jump key held through the landing: original after %d frames, slowest speed %d; responsive after %d, slowest %d\n", held.frames, held.slowest,
                held_responsive.frames, held_responsive.slowest);
    check(held.frames == held_responsive.frames && held_responsive.slowest > held.slowest, "a held jump comes on the original's frame, without slowing the run");
    directions(store);
    attacks(store);
    upward_strikes(store);
    for (int level = 0; level < 16; ++level) same_as_original(store, static_cast<u8>(level), 1);
    demo(store);
    std::printf("runtime_controls: %s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
