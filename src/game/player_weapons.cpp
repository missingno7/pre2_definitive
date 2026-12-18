// Player attacks: the attack state, the club sprite, the projectile throw and the projectiles'
// flight (recon c/player.c UpdatePlayerStateAttack, FindFreeProjectileSlot,
// UpdatePlayerProjectiles and the kind handlers; player.md 4).
#include "core/trap.hpp"
#include "game/player.hpp"
#include "game/player_internal.hpp"
#include "game/sound.hpp"

namespace pre2 {

namespace {

using tables::kProjectileLaunches;
using tables::kProjectileScripts;
using tables::kWeaponOverlayRows;
using tables::kWeapons;
using tables::ProjectileKindHandler;
using tables::ProjectileScriptRef;
using tables::WeaponRecord;

// The attack states (InputAnimTable values, also the attack animation keys).
constexpr u8 kStateAttack = 3;       // Fire standing
constexpr u8 kStateJumpAttack = 6;   // Up + Fire

// Script flag of the frame on which the swing lands (bit 6 of the frame word's high byte).
constexpr u8 kReleaseFrameFlag = 0x40;

// The hop of the release frame: standing attack, other attacks (the crouch attack); the jump
// attack has none.
constexpr i16 kStandingAttackHop = -32;
constexpr i16 kCrouchAttackHop = -48;

// The attack sound of each weapon: the club 5, the hammer 0, the thrown axes 10.
u16 attack_sound(u8 weapon) {
    if (weapon == kWeaponClub) return 5;
    if (weapon == kWeaponHammer) return 0;
    return 10;
}

u16 projectile_script_word(int index) {
    if (index < 0 || index >= static_cast<int>(kProjectileScripts.size())) {
        unreachable_quirk("projectile script read outside its heap");
    }
    return kProjectileScripts[static_cast<std::size_t>(index)];
}

const WeaponRecord& current_weapon(const Sim& g) {
    const u8 w = g.st.game.player_weapon_type;
    if (w >= kWeapons.size()) unreachable_quirk("PlayerWeaponType past the weapon table");
    return kWeapons[w];
}

// Shows the player sprite `frame` (or hides it with kSlotFree) at the player's position after
// this frame's move, minus the offset (Original: the attack tail of UpdatePlayerStateAttack).
// The position is written even when the sprite is hidden: the next throw starts there.
void place_player_sprite(Sim& g, u16 frame, i16 offset_x, i16 offset_y) {
    const PlayerSlot& p = g.st.slots.player;
    set_player_sprite(g, frame);
    g.st.slots.attack.x = p.x + pixel_step(p.vel_x) - offset_x;
    g.st.slots.attack.y = p.y + pixel_step(p.vel_y) - offset_y;
}

// The club sprite for the body frame being shown: the weapon's row for that frame gives the
// sprite and its offset (mirrored when the body is). No row for the frame: the sprite stays
// hidden (Original: the overlay search of UpdatePlayerStateAttack, ending at the 0x55AA word).
void show_club(Sim& g, const WeaponRecord& weapon) {
    const PlayerSlot& p = g.st.slots.player;
    const u16 body_key = p.frame & kFrameNumberMask;
    for (unsigned r = weapon.first_row; r < static_cast<unsigned>(weapon.first_row + weapon.row_count); ++r) {
        const tables::WeaponOverlayRow& row = kWeaponOverlayRows[r];
        if (row.body_key != body_key) continue;
        u16 frame = row.overlay_frame;
        i16 offset_x = row.dx;
        if (body_mirrored(p)) {
            frame |= kFrameMirror;
            offset_x = -offset_x;
        }
        place_player_sprite(g, frame, offset_x, row.dy);
        return;
    }
}

// Original: FindFreeProjectileSlot. The lowest free projectile slot, or kProjectileSlots when
// all four are in flight.
unsigned find_free_projectile_slot(const Sim& g) {
    for (unsigned n = 0; n < kProjectileSlots; ++n) {
        if (g.st.slots.projectiles[n].frame == kSlotFree) return n;
    }
    return kProjectileSlots;
}

// Original: ApplyProjectileHeavy / ApplyProjectileLight. Kind 0 falls ever faster (+32 per
// frame), kind 1 rises ever faster (-16).
void apply_projectile_heavy(ProjectileSlot& ps) { ps.vel_y += 32; }
void apply_projectile_light(ProjectileSlot& ps) { ps.vel_y -= 16; }

void run_projectile_kind_handler(ProjectileSlot& ps) {
    if (ps.kind >= tables::kProjectileKindHandlers.size()) {
        unreachable_quirk("projectile kind past ProjectileKindHandlers");
    }
    switch (tables::kProjectileKindHandlers[ps.kind]) {
    case ProjectileKindHandler::ApplyProjectileHeavy: apply_projectile_heavy(ps); return;
    case ProjectileKindHandler::ApplyProjectileLight: apply_projectile_light(ps); return;
    case ProjectileKindHandler::Invalid_0022:
        // quirk: kind 2 calls the data word 0x0022 (inside WeaponOverlayRows); no shipped weapon
        // has kind 2 (WeaponFlags 01h / 03h give kinds 0 / 1)
        unreachable_quirk("projectile kind 2: call to data word 0x0022");
    case ProjectileKindHandler::Invalid_003A:
        // quirk: kind 3 calls the data word 0x003A; no shipped weapon has kind 3
        unreachable_quirk("projectile kind 3: call to data word 0x003A");
    }
}

// quirk (STATE_MAP.md open question 2): on the release frame while falling, the original hides
// the sprite and takes its Y offset from a word it never meant to read: in the player record
// (a melee weapon) or in trail record 0 (a throwing weapon whose throw found no free slot), at an
// offset set by the weapon number. Each combination reads these bytes (low, high):
//   the club, player: its X speed;
//   the hammer, player: the animation key and the animation cursor's low byte;
//   the axe, trail 0: a byte never written (0) and its blink countdown;
//   the double axe, trail 0 (into trail 1): trail 1's Y high byte and frame low byte.
i16 leftover_y_offset(const Sim& g, u8 weapon, bool throw_failed) {
    const RenderSlots& sl = g.st.slots;
    u16 word = 0;
    if (!throw_failed && weapon == kWeaponClub) word = as_unsigned(sl.player.vel_x);
    else if (!throw_failed && weapon == kWeaponHammer) word = make16(sl.player.current_anim_id, player_anim_cursor_low_byte(g));
    else if (throw_failed && weapon == kWeaponAxe) word = make16(0, sl.trail[0].blink);
    else if (throw_failed && weapon == kWeaponDoubleAxe) word = make16(hi8(as_unsigned(sl.trail[1].y)), lo8(sl.trail[1].frame));
    else unreachable_quirk("attack tail: weapon / record combination without a throw flag match");
    return static_cast<i16>(word);
}

// Launches a projectile from free slot `n` (the throw of the release frame).
void throw_projectile(Sim& g, const WeaponRecord& weapon, unsigned n) {
    GameState& s = g.st;
    const PlayerSlot& p = s.slots.player;
    if (weapon.launch >= kProjectileLaunches.size()) unreachable_quirk("throwing weapon without launch words");
    const tables::ProjectileLaunch& launch = kProjectileLaunches[weapon.launch];
    ProjectileSlot& ps = s.slots.projectiles[n];
    ps.kind = static_cast<u8>((weapon.flags >> 1) & 3);
    ps.script = launch.script;
    u16 frame = projectile_script_word(launch.script.index);   // the script's first word
    i16 vel_x = launch.vel_x;
    ps.vel_y = launch.vel_y;
    if (faces_left(p)) {
        frame |= kFrameMirror;
        vel_x = -vel_x;
    }
    write_slot_frame(g, kSlotProjectile0 + n, ps, frame);
    ps.vel_x = vel_x;
    // quirk: the throw starts from the player sprite's position of the previous frame
    // (player.md 4.4)
    ps.x = s.slots.attack.x + pixel_step(vel_x);
    ps.y = s.slots.attack.y + pixel_step(launch.vel_y);
    // quirk (STATE_MAP.md open question 2): the sprite is hidden; its Y offset is the word the
    // original reads at the projectile's record plus its whole-pixel Y speed plus 6, which for
    // the two shipped speeds (-4, -2 px) is the projectile's Y or its frame word
    const i16 rise_px = pixel_step(launch.vel_y);
    u16 leftover = 0;
    if (rise_px == -4) leftover = as_unsigned(ps.y);
    else if (rise_px == -2) leftover = ps.frame;
    else unreachable_quirk("projectile launch VelY other than -40h / -20h");
    place_player_sprite(g, kSlotFree, pixel_step(vel_x), static_cast<i16>(leftover));
}

}  // namespace

// Original: UpdatePlayerStateAttack. States 3, 6 and 7, and every state while an attack is in
// progress (continue_attack_anim). Each frame steps the attack script; the swing frames show the
// club; the release frame sets the recovery, plays the sound, hops, and throws a projectile
// when the weapon throws and a slot is free.
void update_player_state_attack(Sim& g, u8 key, u8 script) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    set_player_anim(g, key, script);
    advance_player_anim(g);
    apply_player_friction(g);
    s.per_life.player_action_ticks = sat_inc8(s.per_life.player_action_ticks);
    const WeaponRecord& weapon = current_weapon(g);
    const u8 weapon_number = s.game.player_weapon_type;
    // a charged attack hits four times as hard (the power is a byte: it wraps)
    s.game.player_attack_power = s.per_life.charge_level != 0 ? static_cast<u8>(weapon.power << 2) : weapon.power;
    const bool release_frame = (s.per_life.frame_flags_raw & kReleaseFrameFlag) != 0;
    s.per_life.attack_anim_lock = release_frame ? 0 : kReleaseFrameFlag;
    if (!release_frame) {
        show_club(g, weapon);
        return;
    }
    s.per_life.attack_recovery_timer = weapon.recovery_time;
    start_sound_effect(g, attack_sound(weapon_number), AudioSource{AudioSourceKind::Player, false, p.x, p.y});
    i16 hop = 0;
    if (p.current_anim_id != kStateJumpAttack) {
        if (p.current_anim_id == kStateAttack) {
            hop = kStandingAttackHop;
        } else {
            hop = kCrouchAttackHop;
            maybe_emit_player_trail(g);
        }
    }
    if (s.per_life.player_on_platform == 0) p.vel_y += hop;

    const bool throws = (weapon.flags & 1) != 0;
    bool throw_failed = false;
    if (throws) {
        const unsigned n = find_free_projectile_slot(g);
        if (n < kProjectileSlots) {
            throw_projectile(g, weapon, n);
            return;
        }
        throw_failed = true;
    }
    if (s.per_life.fall_counter != 0) {
        place_player_sprite(g, kSlotFree, 0, leftover_y_offset(g, weapon_number, throw_failed));
        return;
    }
    show_club(g, weapon);
}

// Original: UpdatePlayerProjectiles. Each projectile in flight moves, steps its frame script
// (mirrored from its X speed) and applies its kind's vertical pull. A projectile that was not
// drawn last frame (off screen) is removed.
void update_player_projectiles(Sim& g) {
    for (unsigned n = 0; n < kProjectileSlots; ++n) {
        ProjectileSlot& ps = g.st.slots.projectiles[n];
        if (ps.frame == kSlotFree) continue;
        if ((ps.flags() & kFlagsDrawn) == 0) {
            write_slot_frame(g, kSlotProjectile0 + n, ps, kSlotFree);
            continue;
        }
        ps.x += pixel_step(ps.vel_x);
        ps.y += pixel_step(ps.vel_y);
        int index = ps.script.index;
        u16 word = projectile_script_word(index);
        const i16 jump_bytes = static_cast<i16>(word);
        if (jump_bytes < 0) {
            // one jump back, by bytes (two per word); the word it lands on is the frame
            index += jump_bytes / 2;
            word = projectile_script_word(index);
        }
        ps.script = ProjectileScriptRef{static_cast<u16>(index + 1)};
        ps.frame = word | (as_unsigned(ps.vel_x) & kFrameMirror);   // the speed's sign bit
        run_projectile_kind_handler(ps);
    }
}

}  // namespace pre2
