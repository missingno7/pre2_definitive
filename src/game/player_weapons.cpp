// Player attacks: the attack state, the weapon overlay (attack_render / attack_tail), the
// projectile launch, FindFreeProjectileSlot and UpdatePlayerProjectiles with the kind handlers
// (recon c/player.c; MODULE3; player.md 4).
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

// The dispatch CX of UpdatePlayer (0 at its only call site): subtracted from the overlay X on
// the FallCounter path.
constexpr u16 kDispatchCx = 0;

u16 projectile_script_word(u16 index) {
    if (index >= kProjectileScripts.size()) unreachable_quirk("projectile script read outside its heap");
    return kProjectileScripts[index];
}

const WeaponRecord& weapon_record(const Sim& g) {
    const u8 w = g.st.game.player_weapon_type;
    if (w >= kWeapons.size()) unreachable_quirk("PlayerWeaponType past the weapon table");
    return kWeapons[w];
}

// attack_tail (loc_60AE): PlayerSprite, RenderSlots and PlayerRenderY. `cx` is subtracted from
// the X, `word` is the word the original reads at [bx+si+6] (STATE_MAP.md open question 2).
void attack_tail(Sim& g, u16 sprite, u16 cx, u16 word) {
    const PlayerSlot& p = g.st.slots.player;
    set_player_sprite(g, sprite);
    g.st.slots.attack.x = w16(p.x + sar16(p.vel_x, 4) - cx);
    g.st.slots.attack.y = w16(p.y + sar16(p.vel_y, 4) - word);
}

// attack_render (loc_6081): the overlay row whose key is the body frame (frame & 1FFFh); its
// frame, dx (negated and mirrored when the body frame is mirrored) and dy. No match: nothing is
// written (the 55AAh terminator).
void attack_render(Sim& g, const WeaponRecord& wr) {
    const PlayerSlot& p = g.st.slots.player;
    const u16 key = p.frame & kFrameNumberMask;
    const u8 dh = p.flags();
    for (unsigned r = wr.first_row; r < static_cast<unsigned>(wr.first_row + wr.row_count); ++r) {
        const tables::WeaponOverlayRow& row = kWeaponOverlayRows[r];
        if (row.body_key != key) continue;
        u16 sp = row.overlay_frame;
        u16 cxm = w16(row.dx);
        if ((dh & 0x80) != 0) {
            sp = with_hi8(sp, static_cast<u8>(hi8(sp) | 0x80));
            cxm = neg16(cxm);
        }
        // bx = 8 * row, si = the weapon's row base: [bx+si+6] is the row's dy (no straddle)
        attack_tail(g, sp, cxm, w16(row.dy));
        return;
    }
}

// FindFreeProjectileSlot (MODULE3): the lowest projectile slot with frame FFFFh. Returns the
// projectile index 0..3, or kProjectileSlots (CF set, SI = 4F76h = trail slot 0) when all are
// in use.
unsigned find_free_projectile_slot(const Sim& g) {
    for (unsigned n = 0; n < kProjectileSlots; ++n) {
        if (g.st.slots.projectiles[n].frame == kSlotFree) return n;
    }
    return kProjectileSlots;
}

// ApplyProjectileHeavy / ApplyProjectileLight (MODULE3): kind 0 VelY += 20h, kind 1 VelY -= 10h.
void apply_projectile_heavy(ProjectileSlot& ps) { ps.vel_y = w16(ps.vel_y + 0x20); }
void apply_projectile_light(ProjectileSlot& ps) { ps.vel_y = w16(ps.vel_y - 0x10); }

void run_projectile_kind_handler(ProjectileSlot& ps) {
    if (ps.kind >= tables::kProjectileKindHandlers.size()) {
        unreachable_quirk("projectile kind past ProjectileKindHandlers");
    }
    switch (tables::kProjectileKindHandlers[ps.kind]) {
    case ProjectileKindHandler::ApplyProjectileHeavy: apply_projectile_heavy(ps); return;
    case ProjectileKindHandler::ApplyProjectileLight: apply_projectile_light(ps); return;
    case ProjectileKindHandler::Invalid_0022:
        // quirk: kind 2 calls the data word 0022h (inside WeaponOverlayRows); no shipped weapon
        // has kind 2 (WeaponFlags 01h / 03h give kinds 0 / 1)
        unreachable_quirk("projectile kind 2: call to data word 0022h");
    case ProjectileKindHandler::Invalid_003A:
        // quirk: kind 3 calls the data word 003Ah; no shipped weapon has kind 3
        unreachable_quirk("projectile kind 3: call to data word 003Ah");
    }
}

// The word [bx+si+6] of the FallCounter tail (STATE_MAP.md open question 2): bx = 5 * weapon,
// si = the player record (melee weapons) or trail slot 0 (4F76h, the failed projectile search).
u16 fall_tail_word(const Sim& g, u8 weapon, bool si_is_trail0) {
    const RenderSlots& sl = g.st.slots;
    if (!si_is_trail0) {
        if (weapon == 0) return sl.player.vel_x;                                   // 4F22h
        if (weapon == 1) return make16(sl.player.current_anim_id, player_anim_ptr_low_byte(g));  // 4F27h
    } else {
        if (weapon == 2) return make16(0, sl.trail[0].blink);                      // 4F86h: +10h never written
        if (weapon == 3) return make16(hi8(sl.trail[1].y), lo8(sl.trail[1].frame));  // 4F8Bh
    }
    unreachable_quirk("attack tail: weapon / record combination without a throw flag match");
}

}  // namespace

// UpdatePlayerStateAttack (MODULE3): states 3, 6 and 7, and ContinueAttackAnim.
void update_player_state_attack(Sim& g, u8 al, u8 seq) {
    GameState& s = g.st;
    PlayerSlot& p = s.slots.player;
    set_player_anim(g, al, seq);
    advance_player_anim(g);
    apply_player_friction(g);
    s.per_life.player_action_ticks = sat_inc8(s.per_life.player_action_ticks);
    const WeaponRecord& wr = weapon_record(g);
    const u8 weapon = s.game.player_weapon_type;
    u8 pw = wr.power;
    if (s.per_life.charge_level != 0) pw = static_cast<u8>(pw << 2);
    s.game.player_attack_power = pw;
    const u8 lock = static_cast<u8>((s.per_life.frame_flags_raw & 0x40) ^ 0x40);
    s.per_life.attack_anim_lock = lock;
    if (lock != 0) {
        attack_render(g, wr);
        return;
    }
    // the release frame
    s.per_life.attack_recovery_timer = wr.recovery_time;
    u16 sound = 5;
    if (weapon != 0) {
        sound = 0;
        if (weapon != 1) sound = 0x0A;
    }
    start_sound_effect(g, sound, AudioSource{AudioSourceKind::Player, false, s16(p.x), s16(p.y)});
    u16 dy = 0;
    const u8 ca = p.current_anim_id;
    if (ca != 6) {
        dy = 0xFFE0;
        if (ca != 3) {
            dy = 0xFFD0;
            maybe_emit_player_trail(g);
        }
    }
    if (s.per_life.player_on_platform == 0) p.vel_y = w16(p.vel_y + dy);

    bool si_is_trail0 = false;
    if ((wr.flags & 1) != 0) {
        const u8 kind = static_cast<u8>((wr.flags >> 1) & 3);
        const unsigned n = find_free_projectile_slot(g);
        if (n < kProjectileSlots) {
            if (wr.launch >= kProjectileLaunches.size()) unreachable_quirk("throwing weapon without launch words");
            const tables::ProjectileLaunch& launch = kProjectileLaunches[wr.launch];
            ProjectileSlot& ps = s.slots.projectiles[n];
            ps.kind = kind;
            ps.script = launch.script;                          // +0Ch: the script start
            u16 ax2 = projectile_script_word(launch.script.index);   // the first frame word
            u16 cxp = w16(launch.vel_x);
            const u16 b2 = w16(launch.vel_y);
            ps.vel_y = b2;
            const u8 dhf = lo8(p.facing) & 0x80;
            if (dhf != 0) {
                ax2 = with_hi8(ax2, static_cast<u8>(hi8(ax2) | dhf));
                cxp = neg16(cxp);
            }
            write_slot_frame(g, kSlotProjectile0 + n, ps, ax2);
            ps.vel_x = cxp;
            // quirk: the origin is the overlay position written on the previous frame (player.md 4.4)
            ps.x = w16(s.slots.attack.x + sar16(cxp, 4));
            ps.y = w16(s.slots.attack.y + sar16(b2, 4));
            // the tail with BX = VelY sar 4, SI = the slot, CX = VelX sar 4 (STATE_MAP.md open
            // question 2): [si + (VelY sar 4) + 6] is the slot's Y (-4) or frame word (-2)
            const i16 bx = s16(sar16(b2, 4));
            u16 word = 0;
            if (bx == -4) word = ps.y;
            else if (bx == -2) word = ps.frame;
            else unreachable_quirk("projectile launch VelY other than -40h / -20h");
            attack_tail(g, kSlotFree, sar16(cxp, 4), word);
            return;
        }
        si_is_trail0 = true;   // the failed search leaves SI = 4F76h
    }
    if (s.per_life.fall_counter != 0) {
        attack_tail(g, kSlotFree, kDispatchCx, fall_tail_word(g, weapon, si_is_trail0));
        return;
    }
    attack_render(g, wr);
}

// UpdatePlayerProjectiles (MODULE3 cs:6210).
void update_player_projectiles(Sim& g) {
    for (unsigned n = 0; n < kProjectileSlots; ++n) {
        ProjectileSlot& ps = g.st.slots.projectiles[n];
        if (ps.frame == kSlotFree) continue;
        if ((ps.flags() & kFlagsDrawn) == 0) {
            write_slot_frame(g, kSlotProjectile0 + n, ps, kSlotFree);
            continue;
        }
        ps.x = w16(ps.x + sar16(ps.vel_x, 4));
        ps.y = w16(ps.y + sar16(ps.vel_y, 4));
        u16 index = ps.script.index;
        u16 ax = projectile_script_word(index);
        if (s16(ax) < 0) {
            index = w16(index + s16(ax) / 2);
            ax = projectile_script_word(index);
        }
        ps.script = ProjectileScriptRef{w16(index + 1)};
        ps.frame = make16(lo8(ax), static_cast<u8>(hi8(ax) | (hi8(ps.vel_x) & 0x80)));
        run_projectile_kind_handler(ps);
    }
}

}  // namespace pre2
