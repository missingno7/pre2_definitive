// Player attacks: the attack state, the club sprite, the projectile throw and the projectiles'
// flight (recon c/player.c UpdatePlayerStateAttack, FindFreeProjectileSlot,
// UpdatePlayerProjectiles and the kind handlers; player.md 4).
#include <optional>

#include "game/player.hpp"
#include "game/player_internal.hpp"
#include "game/script.hpp"
#include "game/sound.hpp"

namespace pre2 {

namespace {

using tables::kProjectileLaunches;
using tables::kProjectileScripts;
using tables::kWeaponOverlayRows;
using tables::kWeapons;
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
    return kProjectileScripts.at(static_cast<std::size_t>(index));
}

// The swung weapon for the body frame being shown, at the player's position after this frame's
// move: the weapon's row for that frame gives the sprite and its offset (mirrored when the body
// is). No row for the frame: the sprite stays hidden (Original: the overlay search of
// UpdatePlayerStateAttack, ending at the 0x55AA word).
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
        set_player_overlay(g, frame);
        g.st.slots.overlay.x = p.x + pixel_step(p.vel_x) - offset_x;
        g.st.slots.overlay.y = p.y + pixel_step(p.vel_y) - row.dy;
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

// A thrown axe (kind 0) falls ever faster, a double axe (kind 1) rises ever faster (Original:
// ApplyProjectileHeavy, ApplyProjectileLight).
i16 projectile_pull(u8 kind) { return kind == 0 ? 32 : -16; }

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
    // quirk: the throw starts where the weapon was shown last, on an earlier frame of the swing
    // (player.md 4.4). A release that hides the weapon stores a stray position there in the
    // original. No throw starts from it: the next swing shows the weapon again first
    // (game_tables_agree).
    ps.x = s.slots.overlay.x + pixel_step(vel_x);
    ps.y = s.slots.overlay.y + pixel_step(launch.vel_y);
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
    const WeaponRecord& weapon = kWeapons.at(s.game.player_weapon_type);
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
    if (s.per_life.player.fall_counter == 0) show_club(g, weapon);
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
        ps.vel_y += projectile_pull(ps.kind);
    }
}

}  // namespace pre2
