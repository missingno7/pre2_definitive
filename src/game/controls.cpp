// The responsive controls (controls.hpp).
#include "game/controls.hpp"

#include <algorithm>

#include "game/effects.hpp"
#include "game/player.hpp"
#include "game/player_internal.hpp"
#include "game/sim.hpp"

namespace pre2 {

namespace {

constexpr u16 kTicksBetweenPolls = 3;   // the timer ticks of a gameplay frame
// How long an early press is remembered, in gameplay frames (41 ms). Long enough for a press that
// was meant for this landing or this swing, short enough not to surprise.
constexpr u8 kJumpMemory = 4;
constexpr u8 kFireMemory = 6;

constexpr u8 kHorizontal = kInputLeft | kInputRight;
constexpr u8 kVertical = kInputUp | kInputDown;

// What the hero can do this frame, asked with the values the player update is about to read.
struct HeroReadiness {
    bool on_ground = false;
    bool landing_wait = false;   // the frames on the ground before the next jump
    bool swinging = false;       // an attack runs, or its recovery
    bool hurt = false;

    bool can_jump() const { return !landing_wait && !swinging && !hurt; }
    bool can_attack() const { return !swinging && !hurt; }
};

HeroReadiness readiness(const GameState& s) {
    const PlayerLife& pl = s.per_life.player;
    HeroReadiness r;
    r.on_ground = pl.ground_contact == GroundContact::Landed || pl.on_platform;
    r.landing_wait = pl.jump_cooldown != 0;   // set while falling, counted down on the ground
    r.swinging = pl.attack_anim_lock != 0 || pl.attack_recovery_timer != 0;
    r.hurt = s.slots.player.blink >= kHurtStateTimer;
    return r;
}

void forget(ResponsiveControls& c) {
    c.pressed = 0;
    c.looking = false;
    c.jump_frames = c.jump_wait = 0;
    c.fire_wait = c.fire_aim = 0;
}

// Two opposite directions: the newer one counts (the original stops the hero, or ignores a jump
// while Down is still held). Left and Right pressed together by a hero who stands still keep their
// original meaning, the look-around.
u8 without_opposites(ResponsiveControls& c, const GameState& s, u8 inputs, u8 held, u8 pressed) {
    if ((held & kHorizontal) != kHorizontal) c.looking = false;
    else if ((pressed & kHorizontal) != 0)
        c.looking = s.slots.player.vel_x == 0 && s.per_life.player.ground_contact == GroundContact::Landed && !s.per_life.player.on_platform;
    if ((inputs & kHorizontal) == kHorizontal && !c.looking) inputs = static_cast<u8>((inputs & ~kHorizontal) | c.last_horizontal);
    if ((inputs & kVertical) == kVertical) inputs = static_cast<u8>((inputs & ~kVertical) | c.last_vertical);
    return inputs;
}

// A jump asked for too early (while falling, in the frames after a landing, during a swing) is made
// as soon as the hero can, as high as the key was held for. While he waits on the ground the held
// key is kept back: the original answers it by standing still, which would stop a run. Up together
// with an attack is the strike upwards, not a jump.
u8 with_early_jump(ResponsiveControls& c, const GameState& s, const HeroReadiness& hero, u8 inputs, u8 pressed) {
    const bool up = (inputs & kInputUp) != 0;
    const bool strikes = (inputs & kInputFire) != 0 || c.fire_wait != 0;
    if (s.per_life.player.has_glider || (up && strikes)) {   // with the glider Up steers
        c.jump_frames = c.jump_wait = 0;
        return inputs;
    }
    if (hero.can_jump()) {
        if (up) {
            c.jump_frames = c.jump_wait = 0;
            return inputs;
        }
        const bool jumping = s.per_life.player.jump_frame != 0;
        if (c.jump_frames != 0 && (hero.on_ground || jumping)) {
            if (--c.jump_frames == 0) c.jump_wait = 0;
            return static_cast<u8>((inputs & ~kInputDown) | kInputUp);
        }
    } else if (up) {
        if ((pressed & kInputUp) != 0) c.jump_frames = 0, c.jump_wait = kJumpMemory;
        if (c.jump_wait != 0) {   // a press made while he could not jump, still down
            c.jump_frames = std::min<u8>(static_cast<u8>(c.jump_frames + 1), static_cast<u8>(tables::kJumpArcVelTable.size()));
            c.jump_wait = kJumpMemory;
        }
        const bool only_waits = hero.on_ground && !hero.swinging && !hero.hurt;
        return only_waits ? static_cast<u8>(inputs & ~kInputUp) : inputs;   // in the air Up still makes a bounce high
    }
    // Released and not made yet. The wait after a landing does not count: the jump is certain then.
    const bool certain = hero.on_ground && hero.landing_wait;
    if (c.jump_wait != 0 && !certain && --c.jump_wait == 0) c.jump_frames = 0;
    return inputs;
}

// An attack asked for during a swing or its recovery follows as soon as the hero can, upwards or
// low when it was asked for with Up or Down.
u8 with_early_attack(ResponsiveControls& c, const HeroReadiness& hero, u8 inputs, u8 held, u8 pressed) {
    const bool down = (held & kInputFire) != 0;
    if (hero.can_attack()) {
        if (c.fire_wait != 0) {
            inputs |= kInputFire;
            if ((inputs & kVertical) == 0) inputs |= c.fire_aim;
        }
        c.fire_wait = 0;
        return inputs;
    }
    if ((pressed & kInputFire) != 0 || (down && c.fire_wait != 0)) {
        c.fire_wait = kFireMemory;
        c.fire_aim = inputs & kVertical;
    } else if (c.fire_wait != 0) {
        --c.fire_wait;
    }
    return down ? inputs : static_cast<u8>(inputs & ~kInputFire);   // a tap waits: it would restart the swing
}

}  // namespace

void note_input_press(ResponsiveControls& c, u8 input) {
    if (!c.requested) return;
    c.pressed |= input;
    if ((input & kHorizontal) != 0) c.last_horizontal = input & kHorizontal;
    if ((input & kVertical) != 0) c.last_vertical = input & kVertical;
}

u8 responsive_inputs(Sim& g, u8 held) {
    const GameState& s = g.st;
    ResponsiveControls& c = g.st.controls;
    // After a longer gap (a wipe, a screen, a new life) what was pressed meanwhile was not meant
    // for the hero.
    const u16 now = s.clocks.timer_tick_count;
    if (static_cast<u16>(now - c.last_poll_tick) > kTicksBetweenPolls) forget(c);
    c.last_poll_tick = now;

    const u8 pressed = c.pressed;
    c.pressed = 0;
    const HeroReadiness hero = readiness(s);
    u8 inputs = held | pressed;   // a tap shorter than a frame counts for one frame
    inputs = without_opposites(c, s, inputs, held, pressed);
    inputs = with_early_attack(c, hero, inputs, held, pressed);
    return with_early_jump(c, s, hero, inputs, pressed);
}

}  // namespace pre2
