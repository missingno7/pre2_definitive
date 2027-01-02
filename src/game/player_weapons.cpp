// Player attacks: the attack state, the club sprite, the projectile throw and the projectiles'
// flight (recon c/player.c UpdatePlayerStateAttack, FindFreeProjectileSlot,
// UpdatePlayerProjectiles and the kind handlers; player.md 4).
#include <optional>

#include "core/trap.hpp"
#include "game/player.hpp"
#include "game/original_layout.hpp"
#include "game/player_internal.hpp"
#include "game/script.hpp"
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

// Script flag of the frame on which the swing lands (bit 6 of the frame word's high byte).
constexpr u8 kReleaseFrameFlag = 0x40;

// The hop of the release frame: standing attack, other attacks (the crouch attack); the jump
// attack has none.
constexpr i16 kStandingAttackHop = -32;
constexpr i16 kCrouchAttackHop = -48;

// The attack sound of each weapon: the club 5, the hammer 0, the thrown axes 10.
Sfx attack_sound(u8 weapon) {
    if (weapon == kWeaponClub) return Sfx::ClubSwing;
    if (weapon == kWeaponHammer) return Sfx::Bomb;
    return Sfx::Throw;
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

// An airborne release still stores an overlay position. Melee reads the player record and
// a failed throw reads the first dust record. The original applies the weapon's row offset
// to those records. The next launch can use this stored position.
i16 airborne_release_offset(const Sim& g, u8 weapon) {
    const auto& slots = g.st.slots;
    if (weapon == kWeaponClub) return slots.player.vel_x;
    if (weapon == kWeaponHammer)
        return static_cast<i16>(make16(slots.player.current_anim_id.value, player_anim_cursor_low_byte(g)));
    if (weapon == kWeaponAxe) return static_cast<i16>(make16(0, slots.dust[0].blink));
    return static_cast<i16>(make16(hi8(as_unsigned(slots.dust[1].y)), lo8(slots.dust[1].frame)));
}

static_assert(kWeapons.size() == kWeaponDoubleAxe + 1);
static_assert(kWeapons[kWeaponClub].flags == 0 && kWeapons[kWeaponHammer].flags == 0);
static_assert(kWeapons[kWeaponAxe].flags == 1 && kWeapons[kWeaponDoubleAxe].flags == 3);
static_assert(pixel_step(kProjectileLaunches[kWeapons[kWeaponAxe].launch].vel_y) == -4);
static_assert(pixel_step(kProjectileLaunches[kWeapons[kWeaponDoubleAxe].launch].vel_y) == -2);

// Shows the overlay `frame` (or hides it with kSlotFree) at the player's position after
// this frame's move, minus the offset (Original: the attack tail of UpdatePlayerStateAttack).
// The position is written even when the sprite is hidden: the next throw starts there.
void place_player_overlay(Sim& g, u16 frame, i16 offset_x, i16 offset_y) {
    const PlayerSlot& p = g.st.slots.player;
    set_player_overlay(g, frame);
    g.st.slots.overlay.x = p.x + pixel_step(p.vel_x) - offset_x;
    g.st.slots.overlay.y = p.y + pixel_step(p.vel_y) - offset_y;
}

// The club sprite for the body frame being shown: the weapon's row for that frame gives the
// sprite and its offset (mirrored when the body is). No row for the frame: the sprite stays
// hidden (Original: the overlay search of UpdatePlayerStateAttack, ending at the 0x55AA word).
void show_club(Sim& g, const WeaponRecord& weapon) {
    const PlayerSlot& p = g.st.slots.player;
    const u16 body_key = p.frame_number();
    for (unsigned r = weapon.first_row; r < static_cast<unsigned>(weapon.first_row + weapon.row_count); ++r) {
        const tables::WeaponOverlayRow& row = kWeaponOverlayRows[r];
        if (row.body_key != body_key) continue;
        u16 frame = row.overlay_frame;
        i16 offset_x = row.dx;
        if (body_mirrored(p)) {
            frame |= kFrameMirror;
            offset_x = -offset_x;
        }
        place_player_overlay(g, frame, offset_x, row.dy);
        return;
    }
}

// Original: FindFreeProjectileSlot. The lowest free projectile slot, or nothing when all four
// are in flight.
std::optional<unsigned> find_free_projectile_slot(const Sim& g) {
    for (unsigned n = 0; n < kProjectileSlots; ++n) {
        if (g.st.slots.projectiles[n].is_free()) return n;
    }
    return std::nullopt;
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
    case ProjectileKindHandler::Falls: apply_projectile_heavy(ps); return;
    case ProjectileKindHandler::Rises: apply_projectile_light(ps); return;
    case ProjectileKindHandler::Invalid_0022:
        // quirk: kind 2 calls the data word 0x0022 (inside WeaponOverlayRows); no shipped weapon
        // has kind 2 (WeaponFlags 01h / 03h give kinds 0 / 1)
        unreachable_quirk("projectile kind 2: call to data word 0x0022");
    case ProjectileKindHandler::Invalid_003A:
        // quirk: kind 3 calls the data word 0x003A; no shipped weapon has kind 3
        unreachable_quirk("projectile kind 3: call to data word 0x003A");
    }
}

// Launches a projectile from free slot `n` (the throw of the release frame).
void throw_projectile(Sim& g, const WeaponRecord& weapon, unsigned n) {
    GameState& s = g.st;
    const PlayerSlot& p = s.slots.player;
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
    set_slot_frame(g, kSlotProjectile0 + n, frame);
    ps.vel_x = vel_x;
    // quirk: the throw starts from the overlay's position of the previous frame
    // (player.md 4.4)
    ps.x = s.slots.overlay.x + pixel_step(vel_x);
    ps.y = s.slots.overlay.y + pixel_step(launch.vel_y);
    // At -4 px the DOS tail reads the projectile's Y; at -2 px it reads its frame.
    const i16 offset = ps.kind == 0 ? ps.y : static_cast<i16>(ps.frame);
    place_player_overlay(g, kSlotFree, pixel_step(vel_x), offset);
}

}  // namespace

// Original: UpdatePlayerStateAttack. States 3, 6 and 7, and every state while an attack is in
// progress (continue_attack_anim). Each frame steps the attack script; the swing frames show the
// club; the release frame sets the recovery, plays the sound, hops, and throws a projectile
// when the weapon throws and a slot is free.
void update_player_state_attack(Sim& g, AnimKey key, PlayerAnim script) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    set_player_anim(g, key, script);
    advance_player_anim(g);
    apply_player_friction(g);
    s.per_life.player.action_ticks = sat_inc8(s.per_life.player.action_ticks);
    const WeaponRecord& weapon = current_weapon(g);
    const u8 weapon_number = s.game.player_weapon_type;
    // a charged attack hits four times as hard (the power is a byte: it wraps)
    s.game.player_attack_power = s.per_life.player.charge_level != 0 ? static_cast<u8>(weapon.power << 2) : weapon.power;
    const bool release_frame = (s.per_life.player.frame_flags_raw & kReleaseFrameFlag) != 0;
    s.per_life.player.attack_anim_lock = release_frame ? 0 : kReleaseFrameFlag;
    if (!release_frame) {
        show_club(g, weapon);
        return;
    }
    s.per_life.player.attack_recovery_timer = weapon.recovery_time;
    start_sound_effect(g, attack_sound(weapon_number), AudioSource{AudioSourceKind::Player, false, p.x, p.y});
    i16 hop = 0;
    if (p.current_anim_id != PlayerAnim::JumpAttack) {
        if (p.current_anim_id == PlayerAnim::Attack) {
            hop = kStandingAttackHop;
        } else {
            hop = kCrouchAttackHop;
            maybe_emit_dust(g);
        }
    }
    if (!s.per_life.player.on_platform) p.vel_y += hop;

    const bool throws = (weapon.flags & 1) != 0;
    if (throws) {
        if (const std::optional<unsigned> n = find_free_projectile_slot(g)) {
            throw_projectile(g, weapon, *n);
            return;
        }
    }
    if (s.per_life.player.fall_counter != 0) {
        place_player_overlay(g, kSlotFree, 0, airborne_release_offset(g, weapon_number));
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
        if (ps.is_free()) continue;
        if (!ps.view_eligible()) {
            set_slot_frame(g, kSlotProjectile0 + n, kSlotFree);
            continue;
        }
        ps.x += pixel_step(ps.vel_x);
        ps.y += pixel_step(ps.vel_y);
        const ScriptWord step = read_script_step(ps.script.index, FollowJumps::One, projectile_script_word);
        ps.script = ProjectileScriptRef{static_cast<u16>(step.index + 1)};
        ps.frame = step.word | mirror_bit(ps.vel_x < 0);   // the speed's sign bit
        run_projectile_kind_handler(ps);
    }
}

}  // namespace pre2
