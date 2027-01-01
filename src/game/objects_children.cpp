// Creatures: the terrain response and the behaviour of each creature kind (ChildHandlerTable;
// recon c/objects.c, entities.md 6..7, enemies.md). `c` is the creature's index.
//
// Every behaviour is a small state machine on creature.state: 0 waits for its trigger,
// kCreatureCommitted (0x0A) and above attack, kCreatureDying is the shared death fall
// (update_dying_creature). Most kinds first cull a creature that is far off screen; the culled
// creature's handler still runs to its end that frame, as the original's does.
#include <cstdlib>
#include <variant>

#include "core/trap.hpp"
#include "game/objects_internal.hpp"
#include "game/present.hpp"
#include "game/random.hpp"

namespace pre2 {
namespace objects_detail {

namespace {

bool is_ground(Sim& g, u8 tile) { return g.st.level.tables.ground_type_table[tile] != 0; }

// Whether the creature has wandered past the left edge of the map.
bool left_of_map(const CreatureSlot& creature) { return creature.x < 0; }

}  // namespace

// Walls, climbing, ground and gravity for a creature whose spawner has the terrain flag, after
// its motion step (entities.md 6). Original: UpdateObjectTerrain.
void update_object_terrain(Sim& g, unsigned c) {
    constexpr i16 kClimbSpeed = -16;      // 1 px per frame up
    constexpr i16 kGravity = 16;          // 1 px per frame more each frame
    constexpr i16 kMaxFallSpeed = 0x100;  // falling speeds up while below 16 px per frame
    constexpr i16 kSettleSpeed = 0x20;    // a rebound of 2 px per frame or less settles

    CreatureSlot& creature = creature_slot(g, c);
    assets::Spawner& spawner = spawner_of(g.st, c);
    const u16 foot_cell = cell_at(creature.x, creature.y);
    const u8 foot_tile = g.st.level.tile_at(foot_cell);
    const u8 tile_above_foot = g.st.level.tile_at(cell_above(foot_cell));

    // The wall check reads the cell one column ahead in the direction of motion, one row up. The
    // cell index is 16-bit: a step right from column 255 lands in column 0 of the next row.
    const i16 speed_x = creature.vel_x;
    const int ahead = speed_x > 0 ? 1 : (speed_x == 0 ? 0 : -1);
    const u16 wall_cell = cell_above(static_cast<u16>(foot_cell + ahead));
    const bool wall_ahead = g.st.level.tables.side_tile_class_table[g.st.level.tile_at(wall_cell)] != 0;

    if ((spawner.flags & assets::kSpawnerClimber) && (spawner.flags & assets::kSpawnerClimbing)) {
        if (!wall_ahead) {
            // The wall ends: step up onto it and walk on.
            script_step_back(g, c);
            creature.vel_y = 0;
            clear_flags(spawner.flags, assets::kSpawnerClimbing);
            creature.y -= kTilePx;
        } else {
            // Still climbing: the horizontal step is undone, only the climb speed moves it.
            creature.x -= pixel_step(creature.vel_x);
        }
        return;
    }
    if (wall_ahead) {
        if (spawner.flags & assets::kSpawnerClimber) {
            // Starts climbing, pressed vel_x / 4 pixels into the wall (12 px at the rope walker's 0x30).
            script_step_forward(g, c);
            set_flags(spawner.flags, assets::kSpawnerClimbing);
            creature.vel_y = kClimbSpeed;
            creature.x += speed_x >> 2;
            return;
        }
        // Turns round, and its step this frame goes back the other way.
        creature.vel_x = -creature.vel_x;
        creature.x += pixel_step(creature.vel_x);
    }

    // Ground: a ground tile in the row above the feet (the creature has sunk into it) wins over
    // one at the feet. With neither it falls.
    u8 ground_tile = foot_tile;
    if (is_ground(g, tile_above_foot)) {
        ground_tile = tile_above_foot;
        creature.y -= kTilePx;
    } else if (!is_ground(g, foot_tile)) {
        if (creature.vel_y < kMaxFallSpeed) creature.vel_y += kGravity;
        return;
    }
    // Stands on the ground cell's surface, then bounces back up at half its landing speed
    // unless its spawner forbids it.
    const int surface = creature_slope_offset(g, c, ground_tile);
    creature.y = wrap16((creature.y & ~0x0F) + surface);
    i16 rebound = 0;
    if (!(spawner.flags & assets::kSpawnerNoBounce)) {
        // The reversal is 16-bit: a landing speed of -0x8000 stays -0x8000.
        const i16 bounce = wrap16(-creature.vel_y) >> 1;
        if (bounce > kSettleSpeed || bounce < -kSettleSpeed) rebound = bounce;
    }
    creature.vel_y = rebound;
}

namespace {

// Kind 0, the dropper (the green dinosaur, sprite 160h): placed beside the player out of view
// above, it waits for its spawner's period, drops with gravity, and once landed walks toward the
// player, turned round by walls. Original: UpdateGroundChild.
void update_dropper(Sim& g, unsigned c) {
    constexpr int kTooFarBelow = 176;   // the player has climbed more than a view height above it
    constexpr i16 kWalkSpeed = 0x20;
    enum : u8 { kWaiting = 0, kDropping = 1, kWalking = 2 };
    cull_far_creature(g, c);
    CreatureSlot& creature = creature_slot(g, c);
    assets::Spawner& spawner = spawner_of(g.st, c);
    switch (creature.state) {
    case kWaiting:
        if (!tick_spawner_period(spawner)) return;
        // c/objects.c UpdateGroundChild: the same distance in the widescreen simulation (the
        // view height does not change).
        if (signed_delta(creature.y, g.st.slots.player.y) >= kTooFarBelow) {
            retire_creature(g, c);
            return;
        }
        set_flags(spawner.flags, assets::kSpawnerTerrain);
        creature.state = kDropping;
        return;
    case kDropping:
        if (creature.vel_y != 0) return;   // still falling or bouncing
        creature.state = kWalking;
        creature.vel_x = directed(kWalkSpeed, !(creature.x < player_x(g)));
        script_step_forward(g, c);
        return;
    case kWalking:
        return;
    default:
        update_dying_creature(g, c);
    }
}

// Kind 1: a passive animated sprite that cannot be touched; it only goes away when far. All shipped
// ones show frame 0x13D (a spider web, docs/GLOSSARY.md). Original: CullChildOnly.
void update_passive_creature(Sim& g, unsigned c) { cull_far_creature(g, c); }

// Kind 2, the rope bob (a spider on a thread, 13Eh): hangs on a rope from its spawner point and
// moves down to its depth and back up, over and over. Original: UpdateBobChild.
// quirk: the depth is compared as a signed byte with the low byte of the drop, so a depth or a
// drop of 128 or more wraps; the shipped depths (0x20..0x77) never reach it.
void update_rope_bob(Sim& g, unsigned c) {
    enum : u8 { kLowering = 0, kRising = 1 };
    cull_far_creature(g, c);
    CreatureSlot& creature = creature_slot(g, c);
    const assets::Spawner& spawner = spawner_of(g.st, c);
    const auto& p = std::get<assets::KindRopeBob>(spawner.params);
    if (creature.state > kRising) {
        if (creature.state == kCreatureDying) update_dying_creature(g, c);
        return;
    }
    const i16 drop = wrap16(creature.y - spawner.y);
    spawn_rope_dots(g, spawner, 0, static_cast<u8>(drop));
    if (creature.state == kLowering) {
        creature.vel_y = speed_from_px(p.speed);
        if (p.depth >= static_cast<i8>(drop)) return;   // the drop's low byte, signed
        creature.state = kRising;
        script_step_forward(g, c);
        return;
    }
    creature.vel_y = -speed_from_px(p.speed);
    if (drop >= 0) return;   // not yet above the spawner point
    creature.state = kLowering;
    script_step_back(g, c);
}

// Kind 3, the rope walker (a small spider that grows as it comes down, 16Eh..171h): hangs
// untouchable until the player comes within its range of the spawner point, lowers on a rope to the
// ground, then walks toward the player, climbing walls and dropping off edges. Original:
// UpdateWalkerChild.
void update_rope_walker(Sim& g, unsigned c) {
    constexpr i16 kLowerSpeed = 0x20;
    constexpr i16 kWalkSpeed = 0x30;
    enum : u8 { kHanging = 0, kLowering = 1, kWalking = 2 };
    cull_far_creature(g, c);
    CreatureSlot& creature = creature_slot(g, c);
    assets::Spawner& spawner = spawner_of(g.st, c);
    switch (creature.state) {
    case kHanging:
        if (!tick_spawner_period(spawner)) return;
        if (std::get<assets::KindRopeWalker>(spawner.params).range < tile_distance(spawner.x, g.st.slots.player.x)) return;
        clear_flags(spawner.flags, assets::kSpawnerNoHit);
        creature.state = kLowering;
        creature.vel_y = kLowerSpeed;
        script_step_forward(g, c);
        return;
    case kLowering:
        spawn_rope_dots(g, spawner, 0, static_cast<u8>(creature.y - spawner.y));
        if (!is_ground(g, g.st.level.tile_at(cell_at(creature.x, creature.y)))) return;
        creature.y &= ~0x0F;   // stands on the cell top
        creature.vel_y = 0;
        creature.state = kWalking;
        set_flags(spawner.flags, assets::kSpawnerTerrain | assets::kSpawnerClimber);
        creature.vel_x = directed(kWalkSpeed, player_x(g) < creature.x);
        script_step_forward(g, c);
        return;
    case kWalking:
        if (left_of_map(creature)) creature.vel_x = -creature.vel_x;
        return;
    default:
        update_dying_creature(g, c);
    }
}

// Kind 4, the pendulum (a swinging spider, 13Eh): after its spawner's period it lowers on a rope to
// its radius, swings out to its amplitude, then swings as a pendulum about straight down. It is
// culled by its spawner point, not its own position. Original: UpdateOrbitChild.
void update_pendulum(Sim& g, unsigned c) {
    constexpr i16 kLowerStep = 2;
    constexpr u8 kSwingOutStep = 4;
    enum : u8 { kLowering = 0, kSwingingOut = 1, kSwinging = 2 };
    CreatureSlot& creature = creature_slot(g, c);
    assets::Spawner& spawner = spawner_of(g.st, c);
    auto& p = std::get<assets::KindPendulum>(spawner.params);
    cull_far_creature(g, c, spawner.x, spawner.y);
    switch (creature.state) {
    case kLowering: {
        if (!tick_spawner_period(spawner)) return;
        const u8 drop = static_cast<u8>(creature.y - spawner.y);
        spawn_rope_dots(g, spawner, 0, drop);
        if (p.radius <= drop) {
            creature.state = kSwingingOut;
            return;
        }
        creature.y += kLowerStep;
        return;
    }
    case kSwingingOut:
        swing_pendulum_to_angle(g, c);
        p.angle = static_cast<u8>(p.angle + kSwingOutStep);
        if (p.angle < p.amplitude) return;
        p.angle = p.amplitude;
        creature.state = kSwinging;
        return;
    case kSwinging:
        // The angular rate accelerates back toward angle 0; rate and angle are bytes and wrap.
        swing_pendulum_to_angle(g, c);
        p.rate = static_cast<u8>(p.rate + ((p.angle & 0x80) ? 1 : -1));
        p.angle = static_cast<u8>(p.angle + p.rate);
        return;
    case kCreatureDying:
        update_dying_creature(g, c);
        return;
    default:
        return;
    }
}

// Kind 5, the pouncer (a bee, 14Bh): faces the player until within its X and Y ranges, dives
// diagonally down toward the player's height, then runs on horizontally. Original:
// UpdatePounceChild.
void update_pouncer(Sim& g, unsigned c) {
    constexpr u16 kLevelOff = 8;   // the dive ends within 8 px of the player's height
    constexpr u8 kDiving = kCreatureCommitted;
    constexpr u8 kRunning = kCreatureCommitted + 1;
    cull_far_creature(g, c);
    CreatureSlot& creature = creature_slot(g, c);
    const auto& p = std::get<assets::KindPouncer>(spawner_of(g.st, c).params);
    switch (creature.state) {
    case 0: {
        face_player(g, c);
        if (p.range_x < tile_distance(g.st.slots.player.x, creature.x)) return;
        if (p.range_y < tile_distance(creature.y, g.st.slots.player.y)) return;
        creature.state = kDiving;
        const i16 speed = p.speed * 16;   // an unsigned byte: always down
        creature.vel_y = speed;
        creature.vel_x = directed(speed, faces_left(creature));
        return;
    }
    case kDiving:
        if (pixel_distance(creature.y, g.st.slots.player.y) <= kLevelOff) {
            script_step_forward(g, c);
            creature.state = kRunning;
            creature.vel_y = 0;
        }
        return;
    case kCreatureDying:
        update_dying_creature(g, c);
        return;
    default:
        return;
    }
}

// Kind 6, the wanderer (a bee, 14Bh; the bat 1C5h on level 8): flies about the player in 1/8 px
// steps toward a randomly re-planned point, and flees while the player attacks within 100 px. Its
// own speed fields and position accumulators live in the spawner's parameters. Original:
// UpdateWanderingChild.
void update_wanderer(Sim& g, unsigned c) {
    constexpr u8 kFirstReplan = 0x18;                       // the first plan comes 25 frames after the trigger
    constexpr u32 kFleeRadiusSq = 100 * 100;
    constexpr u32 kCloseRadiusSq = 60 * 60;
    constexpr u16 kFleeUpwardDistance = 48;                 // flee up when the player is this far above or below
    constexpr i8 kFleeUp = -64;                             // 8 px per frame up
    constexpr int kFleeSpeed = 0x40;
    constexpr int kCloseFleeSpeed = 0x68;
    constexpr int kHeadUpMargin = 50;                       // heads up unless more than 50 px above the player
    constexpr int kMaxPlannedSpeedY = 0x20;
    enum : u8 { kWaiting = 0, kWandering = 1 };
    cull_far_creature(g, c);
    CreatureSlot& creature = creature_slot(g, c);
    auto& p = std::get<assets::KindWanderer>(spawner_of(g.st, c).params);
    if (creature.state == kWaiting) {
        face_player(g, c);
        if (p.range < tile_distance(g.st.slots.player.x, creature.x)) return;
        creature.state = kWandering;
        p.replan = kFirstReplan;
        p.vel_x = 0;
        p.vel_y = 0;
        p.acc_x = wrap16(creature.x << 3);
        p.acc_y = wrap16(creature.y << 3);
        return;
    }
    if (creature.state != kWandering) {
        if (creature.state == kCreatureDying) update_dying_creature(g, c);
        return;
    }

    face_player(g, c);
    // The original keeps the squared distance and the planned step in globals that nothing reads
    // after this frame.
    const u16 distance_x = pixel_distance(g.st.slots.player.x, creature.x);
    const u16 distance_y = pixel_distance(g.st.slots.player.y, creature.y);
    const u32 distance_sq = u32{distance_x} * distance_x + u32{distance_y} * distance_y;
    if (distance_sq < kFleeRadiusSq && g.st.per_life.player.attack_anim_lock != 0) {
        // Flee, changing one speed only.
        if (distance_y >= kFleeUpwardDistance) {
            p.vel_y = kFleeUp;
        } else {
            const int flee = distance_sq < kCloseRadiusSq ? kCloseFleeSpeed : kFleeSpeed;
            const bool player_right = signed_delta(g.st.slots.player.x, creature.x) > 0;
            p.vel_x = static_cast<i8>(player_right ? -flee : flee);
        }
    } else {
        --p.replan;
        if (p.replan < 0) {
            // Re-plan. Random draws, in order: seed, wind, wind, seed.
            p.replan = static_cast<i8>((step_random_seed(g) & 0x0F) + 3);
            int step_x = next_wind_random(g) & 0x0F;
            if (player_x(g) < creature.x) step_x = -step_x;
            int step_y = next_wind_random(g) & 0x0F;
            if (player_y(g) < wrap16(creature.y + kHeadUpMargin)) step_y = -step_y;
            const int speed_x = step_random_seed(g) & 0x1F;
            p.vel_x = static_cast<i8>(step_x < 0 ? -speed_x : speed_x);
            // The vertical speed keeps the step's slope: 8 |step_y| / |step_x| (at most 120, so
            // the original's byte divide cannot overflow), capped; 2 for a vertical step.
            int speed_y = 2;
            if (step_x != 0) speed_y = (8 * std::abs(step_y)) / std::abs(step_x);
            if (speed_y >= kMaxPlannedSpeedY) speed_y = kMaxPlannedSpeedY;
            p.vel_y = static_cast<i8>(step_y < 0 ? -speed_y : speed_y);
        }
    }
    // The position comes from the accumulators; the creature's own speed only faces it the
    // player's way (and the motion step does not move a creature that only faces).
    p.acc_x += p.vel_x;
    p.acc_y += p.vel_y;
    creature.x = p.acc_x >> 3;
    creature.y = p.acc_y >> 3;
}

// Kind 7, the diver (a bee, 14Bh; the pterodactyl 192h on level 2): faces the player until within
// its X range, then dives in a straight diagonal line toward the player's side, through walls and
// floors. Original: UpdateLeaperChild.
void update_diver(Sim& g, unsigned c) {
    cull_far_creature(g, c);
    CreatureSlot& creature = creature_slot(g, c);
    const auto& p = std::get<assets::KindDiver>(spawner_of(g.st, c).params);
    switch (creature.state) {
    case 0: {
        face_player(g, c);
        if (p.range_x < tile_distance(g.st.slots.player.x, creature.x)) return;
        creature.state = kCreatureCommitted;
        const i16 speed = speed_from_px(p.speed);
        creature.vel_y = speed;
        // The original tests bits 0x50 of the facing byte, which is 0x00 or 0xFF here.
        creature.vel_x = directed(speed, faces_left(creature));
        script_step_forward(g, c);
        return;
    }
    case kCreatureDying:
        update_dying_creature(g, c);
        return;
    default:
        return;
    }
}

// The hopper's jump toward the player, with terrain and no bounce. Original: HopStart (in
// UpdateHopChild).
void start_hop(Sim& g, unsigned c) {
    CreatureSlot& creature = creature_slot(g, c);
    assets::Spawner& spawner = spawner_of(g.st, c);
    const auto& p = std::get<assets::KindHopper>(spawner.params);
    creature.vel_y = -speed_from_px(p.jump_speed);
    creature.vel_x = directed(speed_from_px(p.speed_x), !(player_x(g) > creature.x));
    creature.state = kCreatureCommitted;
    set_flags(spawner.flags, assets::kSpawnerBusy | assets::kSpawnerTerrain | assets::kSpawnerNoBounce);
    script_step_forward(g, c);
}

// Kind 8, the hopper (the frog 159h, the green dinosaur 15Dh, the sabre-tooth cat 18Ch, the hopping
// blob 155h and the hopping eye stalk 156h): faces the player; after its spawner's period, with the
// player within its X and Y ranges, it hops toward the player, and from then on hops again after
// every landing and period, whatever the distance. Original: UpdateHopChild.
void update_hopper(Sim& g, unsigned c) {
    constexpr u8 kRising = kCreatureCommitted;
    constexpr u8 kFalling = kCreatureCommitted + 1;
    constexpr u8 kLanded = kCreatureCommitted + 2;
    cull_far_creature(g, c);
    CreatureSlot& creature = creature_slot(g, c);
    assets::Spawner& spawner = spawner_of(g.st, c);
    const auto& p = std::get<assets::KindHopper>(spawner.params);
    if (creature.vel_x == 0) face_player(g, c);
    switch (creature.state) {
    case 0:
        if (!tick_spawner_period(spawner)) return;
        if (p.range_x < tile_distance(g.st.slots.player.x, creature.x)) return;
        if (p.range_y >= tile_distance(g.st.slots.player.y, creature.y)) start_hop(g, c);
        return;
    case kRising:
        if (creature.vel_y < 0) return;
        creature.state = kFalling;
        script_step_forward(g, c);
        return;
    case kFalling:
        if (creature.vel_y > 0) return;   // the terrain stops it on landing
        creature.state = kLanded;
        script_step_back(g, c);
        script_step_back(g, c);
        creature.vel_x = 0;
        spawner.timer = 0;
        return;
    case kLanded:
        if (tick_spawner_period(spawner)) start_hop(g, c);
        return;
    case kCreatureDying:
        update_dying_creature(g, c);
        return;
    default:
        return;
    }
}

// Kind 9, the patroller (the bear 139h, the dragonfly 14Fh, the caveman 163h, the vulture 17Eh, the
// penguin 1B9h): paces between its spawner's left and right X, speeding up by 3/16 px per frame
// each frame to its maximum and slowing down the same way after each turn. It is not culled like
// the others: off screen, it is put back (never retired) when 190 px or more from the player's
// height or 480 px beyond either end of its band. Original: UpdatePatrolChild.
void update_patroller(Sim& g, unsigned c) {
    constexpr u16 kFarY = 0xBE;
    constexpr int kAcceleration = 3;
    enum : u8 { kGoingRight = 0, kGoingLeft = 1 };
    CreatureSlot& creature = creature_slot(g, c);
    assets::Spawner& spawner = spawner_of(g.st, c);
    auto& p = std::get<assets::KindPatroller>(spawner.params);
    const i16 left = p.left_x;
    const i16 right = p.right_x;
    if (!creature.view_eligible() && creature.state != kCreatureDying) {
        // c/objects.c UpdatePatrolChild: the widescreen simulation widens the reach by the view's
        // extra width; the vertical distance stays.
        const u16 reach = static_cast<u16>(480 + g.st.view.extra_width_px());
        bool far;
        if (pixel_distance(creature.y, g.st.slots.player.y) >= kFarY)
            far = true;
        else if (player_x(g) < left)
            far = wrap16(player_x(g) + reach) < left;   // both sums wrap at 16 bits
        else
            far = wrap16(right + reach) <= player_x(g);
        if (far) {
            free_creature_slot(g, c);
            clear_flags(spawner.flags, assets::kSpawnerBusy);
            return;
        }
    }
    const int speed = p.speed;
    switch (creature.state) {
    case kGoingRight:
        creature.vel_x = p.speed;
        if (speed + kAcceleration <= p.max_speed) p.speed = static_cast<i8>(speed + kAcceleration);
        if (creature.x > right) creature.state = kGoingLeft;
        return;
    case kGoingLeft:
        creature.vel_x = p.speed;
        if (speed - kAcceleration >= -p.max_speed) p.speed = static_cast<i8>(speed - kAcceleration);
        if (creature.x <= left) creature.state = kGoingRight;
        return;
    case kCreatureDying:
        update_dying_creature(g, c);
        return;
    default:
        return;
    }
}

// Kind 10, the charger (the bear 17Dh, a mound first; the snake 172h; the shelled dinosaur 182h):
// appears on the ground near the player, untouchable, and on its script's charge event charges at
// the player for 30 countdown steps (one every 4th frame, about 120 frames), stops, and goes away
// at its next script event. In the tower level, while the screen shakes, the countdown is held at 1, so a
// charge ends at its next step. Original: UpdateChargerChild.
void update_charger(Sim& g, unsigned c, u8 script_events) {
    constexpr u8 kChargeCountdown = 30;
    constexpr u16 kMovingSpeed = 0x10;   // slower than 1 px per frame: not charging yet
    enum : u8 { kSettling = 0, kLanded = 1, kWindingUp = 2, kStopped = 3 };
    cull_far_creature(g, c);
    CreatureSlot& creature = creature_slot(g, c);
    assets::Spawner& spawner = spawner_of(g.st, c);
    const u8 state = creature.state;
    if (g.st.game.current_level == kLevelTower && g.st.per_life.shake.magnitude != 0 && state != kStopped && state != kCreatureDying)
        spawner.timer = 1;
    switch (state) {
    case kSettling:
        set_flags(spawner.flags, assets::kSpawnerTerrain | assets::kSpawnerNoHit);
        if (creature.vel_y == 0) creature.state = kLanded;
        return;
    case kLanded:
        if (creature.vel_y != 0) {
            creature.state = kSettling;
            return;
        }
        spawner.timer = kChargeCountdown;
        creature.state = kWindingUp;
        script_step_forward(g, c);
        return;
    case kWindingUp:
        if (pixel_distance(creature.vel_x, 0) < kMovingSpeed) {
            if (script_events == 0) return;   // waits for the charge event
            spawner.flags = assets::kSpawnerFall | assets::kSpawnerKeep | assets::kSpawnerBusy | assets::kSpawnerTerrain;
            // The charge speed is an unsigned byte in 1/16 px per frame.
            const i16 speed = std::get<assets::KindCharger>(spawner.params).speed;
            creature.vel_x = directed(speed, !(creature.x < player_x(g)));
        }
        if (g.st.per_life.clock.sprite_pass_counter & 3) return;
        if (--spawner.timer != 0) return;
        creature.state = kStopped;
        creature.vel_y = 0;
        // Stops, still facing the way it charged.
        creature.vel_x = creature.vel_x < 0 ? kFaceLeft : i16{0};
        spawner.flags = assets::kSpawnerKeep | assets::kSpawnerBusy | assets::kSpawnerNoHit | assets::kSpawnerNoBounce;
        script_step_forward(g, c);
        return;
    case kStopped:
        if (script_events != 0) retire_creature(g, c);
        return;
    case kCreatureDying:
        update_dying_creature(g, c);
        return;
    default:
        return;
    }
}

// Kind 11, the ambusher (the flying squirrel, 167h): hidden and untouchable until its script's
// event, then it leaps out toward the player and falls, through the floor, until culled. Original:
// UpdateLeapChild.
void update_ambusher(Sim& g, unsigned c, u8 script_events) {
    constexpr i16 kGravity = 8;   // half a pixel per frame more each frame
    enum : u8 { kHidden = 0, kLeaping = 1 };
    cull_far_creature(g, c);
    CreatureSlot& creature = creature_slot(g, c);
    assets::Spawner& spawner = spawner_of(g.st, c);
    const auto& p = std::get<assets::KindAmbusher>(spawner.params);
    switch (creature.state) {
    case kHidden:
        if (script_events == 0) return;
        creature.state = kLeaping;
        clear_flags(spawner.flags, assets::kSpawnerNoHit);
        creature.vel_x = directed(speed_from_px(p.speed_x), !(player_x(g) > creature.x));
        creature.vel_y = -speed_from_px(p.jump_speed);
        return;
    case kLeaping:
        if (creature.vel_y >= speed_from_px(p.fall_cap)) return;
        creature.vel_y += kGravity;
        return;
    case kCreatureDying:
        update_dying_creature(g, c);
        return;
    default:
        return;
    }
}

// Kind 12, the roller (the caveman 163h, the penguin sliding on its belly 1B8h): launched toward
// the player, it rolls and bounces with the terrain and dies after 154 frames in a row off screen.
// Original: UpdateLaunchedChild.
void update_roller(Sim& g, unsigned c) {
    constexpr u8 kOffScreenLimit = 154;
    enum : u8 { kLaunch = 0, kRolling = 1 };
    CreatureSlot& creature = creature_slot(g, c);
    assets::Spawner& spawner = spawner_of(g.st, c);
    switch (creature.state) {
    case kLaunch: {
        const i8 speed_px = std::get<assets::KindRoller>(spawner.params).speed;
        creature.vel_x = directed(speed_from_px(speed_px), player_x(g) < creature.x);
        creature.state = kRolling;
        return;
    }
    case kRolling:
        // The spawner's timer counts the frames off screen (wrapping, not saturating).
        if (creature.view_eligible()) {
            spawner.timer = 0;
            return;
        }
        ++spawner.timer;
        if (spawner.timer < kOffScreenLimit) return;
        creature.state = kCreatureDying;
        return;
    case kCreatureDying:
        update_dying_creature(g, c);
        return;
    default:
        return;
    }
}

}  // namespace

// The behaviour of a creature's kind (ChildHandlerTable).
void run_creature_handler(Sim& g, tables::CreatureHandler handler, unsigned c, u8 script_events) {
    using tables::CreatureHandler;
    switch (handler) {
    case CreatureHandler::Dropper: update_dropper(g, c); return;
    case CreatureHandler::Passive: update_passive_creature(g, c); return;
    case CreatureHandler::RopeBob: update_rope_bob(g, c); return;
    case CreatureHandler::RopeWalker: update_rope_walker(g, c); return;
    case CreatureHandler::Pendulum: update_pendulum(g, c); return;
    case CreatureHandler::Pouncer: update_pouncer(g, c); return;
    case CreatureHandler::Wanderer: update_wanderer(g, c); return;
    case CreatureHandler::Diver: update_diver(g, c); return;
    case CreatureHandler::Hopper: update_hopper(g, c); return;
    case CreatureHandler::Patroller: update_patroller(g, c); return;
    case CreatureHandler::Charger: update_charger(g, c, script_events); return;
    case CreatureHandler::Ambusher: update_ambusher(g, c, script_events); return;
    case CreatureHandler::Roller: update_roller(g, c); return;
    }
    unreachable_quirk("objects: unknown creature handler");
}

}  // namespace objects_detail
}  // namespace pre2
