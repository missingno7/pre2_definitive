// Objects: the terrain response and the per-frame child handlers of ChildHandlerTable
// (recon c/objects.c cs:698C..7CFF; entities.md 6..7, enemies.md). `c` is the child index.
#include <variant>

#include "core/trap.hpp"
#include "game/objects_internal.hpp"
#include "game/present.hpp"

namespace pre2 {
namespace objects_detail {

namespace {

u8 map_at(Sim& g, u16 cell) { return g.st.level.map[cell]; }
u8 ground_type(Sim& g, u8 tile) { return g.st.level.tables.ground_type_table[tile]; }

// The map cell (row << 8 | col) of a pixel position: both coordinates sar 4, truncated to bytes.
u16 cell_of(u16 x, u16 y) { return make16(lo8(sar16(x, 4)), lo8(sar16(y, 4))); }

}  // namespace

// UpdateObjectTerrain (cs:698C): climb or wall turn (side class of the tile ahead, one row up),
// then the ground probe with the slope offset and the landing bounce.
void update_object_terrain(Sim& g, unsigned c) {
    ChildSlot& ch = child_slot(g, c);
    u16 bx = cell_of(ch.x, ch.y);
    u8 dl = map_at(g, bx);
    u8 dh = map_at(g, static_cast<u16>(bx - 0x100));
    u16 ax = ch.vel_x;
    if (ax != 0) ax = s16(ax) > 0 ? u16{1} : u16{0xFFFF};
    bx = static_cast<u16>(bx + ax);
    const u8 al = g.st.level.tables.side_tile_class_table[map_at(g, static_cast<u16>(bx - 0x100))];
    assets::Entity& owner = entity_at(g, ch.owner);

    if ((owner.flags & assets::kEntClimber) && (owner.flags & assets::kEntClimbing)) {
        if (al == 0) {
            script_step_back(g, c);
            ch.vel_y = 0;
            owner.flags = static_cast<u8>(owner.flags & 0x7F);
            ch.y = static_cast<u16>(ch.y - 0x10);
        } else {
            ch.x = static_cast<u16>(ch.x - sar16(ch.vel_x, 4));
        }
        return;
    }
    if (al != 0) {
        if (owner.flags & assets::kEntClimber) {
            script_step_forward(g, c);
            owner.flags = static_cast<u8>(owner.flags | assets::kEntClimbing);
            ch.vel_y = 0xFFF0;
            ch.x = static_cast<u16>(ch.x + sar16(sar16(ch.vel_x, 1), 1));
            return;
        }
        ch.vel_x = neg16(ch.vel_x);
        ch.x = static_cast<u16>(ch.x + sar16(ch.vel_x, 4));
    }
    // loc_6A21: the ground probe one row up, then at the child's own row.
    ch.y = static_cast<u16>(ch.y - 0x10);
    const u8 t = dl;   // xchg dl, dh
    dl = dh;
    dh = t;
    if (ground_type(g, dl) == 0) {
        ch.y = static_cast<u16>(ch.y + 0x10);
        dl = dh;
        if (ground_type(g, dl) == 0) {
            if (!(s16(ch.vel_y) >= 0x100)) ch.vel_y = static_cast<u16>(ch.vel_y + 0x10);
            return;
        }
    }
    const u16 off = compute_bob_offset(g, c, dl);
    ch.y = static_cast<u16>(ch.y & 0xFFF0);
    ch.y = static_cast<u16>(ch.y + off);
    u16 v = 0;
    if (!(entity_at(g, ch.owner).flags & assets::kEntNoBounce)) {
        const u16 b = sar16(neg16(ch.vel_y), 1);
        v = b;
        if (abs16(b) <= 0x20) v = 0;
    }
    ch.vel_y = v;
}

namespace {

// Child kind 0: ground enemy (cs:7C90).
void update_ground_child(Sim& g, unsigned c) {
    cull_child_far_from_player(g, c);
    ChildSlot& ch = child_slot(g, c);
    assets::Entity& owner = entity_at(g, ch.owner);
    const u8 st = ch.state;
    if (st == 0) {
        if (tick_entity_timer(owner)) return;
        const u16 dy = static_cast<u16>(ch.y - g.st.slots.player.y);
        // c/objects.c UpdateGroundChild: B0h (ground_child_drop 176) in both simulations: the
        // view height does not change.
        if (s16(dy) >= s16(0xB0)) {
            child_death(g, c);
            return;
        }
        owner.flags = static_cast<u8>(owner.flags | assets::kEntTerrain);
        ch.state = 1;
        return;
    }
    if (st == 1) {
        if (ch.vel_y != 0) return;
        ch.state = 2;
        u16 v = 0x20;
        if (!(s16(ch.x) < s16(g.st.slots.player.x))) v = neg16(v);
        ch.vel_x = v;
        script_step_forward(g, c);
        return;
    }
    if (st == 2) return;
    child_fall_or_die(g, c);
}

// Child kind 1: despawn only (cs:7C8C).
void cull_child_only(Sim& g, unsigned c) { cull_child_far_from_player(g, c); }

// Child kind 2: vertical bob (cs:7C2D).
void update_bob_child(Sim& g, unsigned c) {
    cull_child_far_from_player(g, c);
    ChildSlot& ch = child_slot(g, c);
    const assets::Entity& owner = entity_at(g, ch.owner);
    const auto& p = std::get<assets::KindBob>(owner.params);
    const u8 st = ch.state;
    if (st >= 2) {
        if (st == kChildDying) child_fall_or_die(g, c);
        return;
    }
    spawn_debris_line(g, owner, 0, lo8(static_cast<u16>(ch.y - owner.y)));
    if (st == 0) {
        ch.vel_y = static_cast<u16>(sx8(p.speed) << 4);
        const u16 dy = static_cast<u16>(ch.y - owner.y);
        if (s8(p.depth) >= s8(lo8(dy))) return;
        ch.state = 1;
        script_step_forward(g, c);
        return;
    }
    ch.vel_y = neg16(static_cast<u16>(sx8(p.speed) << 4));
    const u16 dy = static_cast<u16>(ch.y - owner.y);
    if (s16(dy) >= 0) return;
    ch.state = 0;
    script_step_back(g, c);
}

// Child kind 3: falling walker (cs:7B91).
void update_walker_child(Sim& g, unsigned c) {
    cull_child_far_from_player(g, c);
    ChildSlot& ch = child_slot(g, c);
    assets::Entity& owner = entity_at(g, ch.owner);
    const u8 st = ch.state;
    if (st == 0) {
        if (tick_entity_timer(owner)) return;
        const u8 near = lo8(sar16(abs16(static_cast<u16>(owner.x - g.st.slots.player.x)), 4));
        if (std::get<assets::KindWalker>(owner.params).range < near) return;
        owner.flags = static_cast<u8>(owner.flags & 0xEF);
        ch.state = 1;
        ch.vel_y = 0x20;
        script_step_forward(g, c);
        return;
    }
    if (st == 1) {
        spawn_debris_line(g, owner, 0, lo8(static_cast<u16>(ch.y - owner.y)));
        // The ground probe leaves ES = LevelSegment; UpdateObjects' push es / pop es restores it.
        if (ground_type(g, map_at(g, cell_of(ch.x, ch.y))) == 0) return;
        ch.y = static_cast<u16>(ch.y & 0xFFF0);
        ch.vel_y = 0;
        ch.state = 2;
        owner.flags = static_cast<u8>(owner.flags | 0x48);
        u16 v = 0x30;
        if (!(s16(g.st.slots.player.x) >= s16(ch.x))) v = neg16(v);
        ch.vel_x = v;
        script_step_forward(g, c);
        return;
    }
    if (st == 2) {
        if (s16(ch.x) < 0) ch.vel_x = neg16(ch.vel_x);
        return;
    }
    child_fall_or_die(g, c);
}

// Child kind 4: orbit / pendulum (cs:7ADF). Culled at the owner anchor.
void update_orbit_child(Sim& g, unsigned c) {
    ChildSlot& ch = child_slot(g, c);
    assets::Entity& owner = entity_at(g, ch.owner);
    auto& p = std::get<assets::KindOrbit>(owner.params);
    cull_child_at(g, c, owner.x, owner.y);
    const u8 st = ch.state;
    if (st == 0) {
        if (tick_entity_timer(owner)) return;
        const u16 dy = static_cast<u16>(ch.y - owner.y);
        spawn_debris_line(g, owner, 0, lo8(dy));
        if (p.radius <= lo8(dy)) {
            ch.state = 1;
            return;
        }
        ch.y = static_cast<u16>(ch.y + 2);
        return;
    }
    if (st == 1) {
        set_child_orbit_position(g, c);
        p.angle = static_cast<u8>(p.angle + 4);
        const u8 lim = p.amplitude;
        if (p.angle < lim) return;
        p.angle = lim;
        ch.state = 2;
        return;
    }
    if (st == 2) {
        set_child_orbit_position(g, c);
        const u8 d = (p.angle & 0x80) ? u8{1} : u8{0xFF};
        p.rate = static_cast<u8>(p.rate + d);
        p.angle = static_cast<u8>(p.angle + p.rate);
        return;
    }
    if (st == kChildDying) child_fall_or_die(g, c);
}

// Child kind 5: pounce (cs:7A60).
void update_pounce_child(Sim& g, unsigned c) {
    cull_child_far_from_player(g, c);
    ChildSlot& ch = child_slot(g, c);
    const auto& p = std::get<assets::KindPounce>(entity_at(g, ch.owner).params);
    const u8 st = ch.state;
    if (st == 0) {
        u16 v = 1;
        if (s16(ch.x) > s16(g.st.slots.player.x)) v = neg16(v);
        ch.vel_x = v;
        u16 ax = abs16(static_cast<u16>(g.st.slots.player.x - ch.x));
        if (p.range_x < lo8(sar16(ax, 4))) return;
        ax = abs16(static_cast<u16>(ch.y - g.st.slots.player.y));
        if (p.range_y < lo8(sar16(ax, 4))) return;
        ch.state = kChildCommitted;
        ax = static_cast<u16>(p.speed << 4);
        ch.vel_y = ax;
        if (ch.facing() & 0x80) ax = neg16(ax);
        ch.vel_x = ax;
        return;
    }
    if (st == kChildCommitted) {
        if (abs16(static_cast<u16>(ch.y - g.st.slots.player.y)) <= 8) {
            script_step_forward(g, c);
            ch.state = 0x0B;
            ch.vel_y = 0;
        }
        return;
    }
    if (st == kChildDying) child_fall_or_die(g, c);
}

// Child kind 6: wanderer (cs:78EC). Steers in 1/8 px accumulators toward a randomly re-planned
// step, or dodges while the player attacks within 100 px.
void update_wandering_child(Sim& g, unsigned c) {
    cull_child_far_from_player(g, c);
    ChildSlot& ch = child_slot(g, c);
    auto& p = std::get<assets::KindWanderer>(entity_at(g, ch.owner).params);
    const u8 st = ch.state;
    if (st == 0) {
        set_child_dir_to_player(g, c);
        const u8 near = lo8(sar16(abs16(static_cast<u16>(g.st.slots.player.x - ch.x)), 4));
        if (p.range < near) return;
        ch.state = 1;
        p.replan = 0x18;
        p.vel_x = 0;
        p.vel_y = 0;
        p.acc_x = static_cast<u16>(ch.x << 3);
        p.acc_y = static_cast<u16>(ch.y << 3);
        return;
    }
    if (st != 1) {
        if (st == kChildDying) child_fall_or_die(g, c);
        return;
    }
    set_child_dir_to_player(g, c);
    const u16 bp = static_cast<u16>(g.st.slots.player.x - ch.x);
    u32 sq = static_cast<u32>(abs16(bp)) * abs16(bp);
    const u16 cx = abs16(static_cast<u16>(g.st.slots.player.y - ch.y));
    sq += static_cast<u32>(cx) * cx;
    // WanderDistSqLow/High and WanderStepX/Y are scratch written before read (not state).
    if (sq < 0x2710u && g.st.per_life.attack_anim_lock != 0) {
        u8 al = (sq < 0x0E10u) ? u8{0x68} : u8{0x40};
        if (cx >= 0x30) {
            p.vel_y = 0xC0;
        } else {
            if (s16(bp) > 0) al = neg8(al);
            p.vel_x = al;
        }
    } else {
        const u8 left = static_cast<u8>(p.replan - 1);
        p.replan = left;
        if (left & 0x80) {
            u16 seed = step_random_seed(g);
            p.replan = static_cast<u8>((seed & 0x0F) + 3);
            // NextWindRandom starts with mov ah,0, so the ASM's 'and ah,7' term is zero.
            u8 v = static_cast<u8>(next_wind_random(g) & 0x0F);
            if (s16(g.st.slots.player.x) < s16(ch.x)) v = neg8(v);
            const u8 step_x = v;
            v = static_cast<u8>(next_wind_random(g) & 0x0F);
            if (s16(g.st.slots.player.y) < s16(static_cast<u16>(ch.y + 0x32))) v = neg8(v);
            const u8 step_y = v;
            seed = step_random_seed(g);
            u8 e = static_cast<u8>(seed & 0x1F);
            if (s8(step_x) < 0) e = neg8(e);
            p.vel_x = e;
            u8 q;
            if (step_x == 0) {
                q = 2;
            } else {
                u8 chx = step_x;
                if (s8(chx) < 0) chx = neg8(chx);
                const u16 num = static_cast<u16>(abs16(sx8(step_y)) << 3);
                const u16 quo = static_cast<u16>(num / chx);
                // |step_y| <= 15 and |step_x| >= 1: the quotient is at most 120, so the
                // original's DIV overflow (INT 0) cannot happen.
                if (quo > 0xFF) unreachable_quirk("objects: UpdateWanderingChild divide overflow");
                q = static_cast<u8>(quo);
            }
            if (q >= 0x20) q = 0x20;
            if (s8(step_y) < 0) q = neg8(q);
            p.vel_y = q;
        }
    }
    p.acc_x = static_cast<u16>(p.acc_x + sx8(p.vel_x));
    p.acc_y = static_cast<u16>(p.acc_y + sx8(p.vel_y));
    ch.x = sar16(p.acc_x, 3);
    ch.y = sar16(p.acc_y, 3);
}

// Child kind 7: leaper (cs:7898).
void update_leaper_child(Sim& g, unsigned c) {
    cull_child_far_from_player(g, c);
    ChildSlot& ch = child_slot(g, c);
    const auto& p = std::get<assets::KindLeaper>(entity_at(g, ch.owner).params);
    const u8 st = ch.state;
    if (st == 0) {
        u16 v = 1;
        if (s16(ch.x) > s16(g.st.slots.player.x)) v = neg16(v);
        ch.vel_x = v;
        u16 ax = abs16(static_cast<u16>(g.st.slots.player.x - ch.x));
        if (p.range_x < lo8(sar16(ax, 4))) return;
        ch.state = kChildCommitted;
        ax = static_cast<u16>(sx8(p.speed) << 4);
        ch.vel_y = ax;
        // The ASM tests facing & 50h; facing is 00h or FFh here (XVel was just set to +-1).
        if (ch.facing() & 0x50) ax = neg16(ax);
        ch.vel_x = ax;
        script_step_forward(g, c);
        return;
    }
    if (st == kChildCommitted) return;
    if (st == kChildDying) child_fall_or_die(g, c);
}

// Hop start (loc_7827): YVel = -(jump_speed << 4), XVel = +-(speed_x << 4) toward the player,
// owner flags = (flags & D3h) | 2Ch, state 0Ah, script stepped forward.
void hop_start(Sim& g, unsigned c) {
    ChildSlot& ch = child_slot(g, c);
    assets::Entity& owner = entity_at(g, ch.owner);
    const auto& p = std::get<assets::KindHopper>(owner.params);
    ch.vel_y = neg16(static_cast<u16>(sx8(p.jump_speed) << 4));
    u16 hx = static_cast<u16>(sx8(p.speed_x) << 4);
    if (!(s16(g.st.slots.player.x) > s16(ch.x))) hx = neg16(hx);
    ch.vel_x = hx;
    ch.state = kChildCommitted;
    owner.flags = static_cast<u8>((owner.flags & 0xD3) | 0x2C);
    script_step_forward(g, c);
}

// Child kind 8: hop attack (cs:77DE).
void update_hop_child(Sim& g, unsigned c) {
    cull_child_far_from_player(g, c);
    ChildSlot& ch = child_slot(g, c);
    assets::Entity& owner = entity_at(g, ch.owner);
    const auto& p = std::get<assets::KindHopper>(owner.params);
    if (ch.vel_x == 0) {
        u16 v = 1;
        if (!(s16(ch.x) <= s16(g.st.slots.player.x))) v = neg16(v);
        ch.vel_x = v;
    }
    const u8 st = ch.state;
    if (st == 0) {
        if (tick_entity_timer(owner)) return;
        u8 a = lo8(sar16(abs16(static_cast<u16>(g.st.slots.player.x - ch.x)), 4));
        if (p.range_x < a) return;
        a = lo8(sar16(abs16(static_cast<u16>(g.st.slots.player.y - ch.y)), 4));
        if (p.range_y >= a) hop_start(g, c);
        return;
    }
    if (st == kChildCommitted) {
        if (s16(ch.vel_y) < 0) return;
        ch.state = 0x0B;
        script_step_forward(g, c);
        return;
    }
    if (st == 0x0B) {
        if (s16(ch.vel_y) > 0) return;
        ch.state = 0x0C;
        script_step_back(g, c);
        script_step_back(g, c);
        ch.vel_x = 0;
        owner.timer = 0;
        return;
    }
    if (st == 0x0C) {
        if (!tick_entity_timer(owner)) hop_start(g, c);
        return;
    }
    if (st == kChildDying) child_fall_or_die(g, c);
}

// Child kind 9: patrol (cs:773D). Freed (owner busy cleared, never retired) when |Y - PlayerY|
// >= BEh or the player is 1E0h beyond the owner's [left_x, right_x] band; else paces the band.
void update_patrol_child(Sim& g, unsigned c) {
    ChildSlot& ch = child_slot(g, c);
    assets::Entity& owner = entity_at(g, ch.owner);
    auto& p = std::get<assets::KindPatrol>(owner.params);
    if (!(ch.flags() & kFlagsDrawn) && ch.state != kChildDying) {
        bool remove;
        // c/objects.c UpdatePatrolChild: the widescreen simulation widens the band reach by the
        // view's extra width (1E0h + width - 320); the vertical BEh stays.
        const u16 reach = static_cast<u16>(0x1E0 + (g.st.view.variant ? g.st.view.geo.width_px - kClassicViewWidth : 0));
        if (abs16(static_cast<u16>(ch.y - g.st.slots.player.y)) >= 0xBE) {
            remove = true;
        } else {
            u16 ax = p.left_x;
            u16 dx = g.st.slots.player.x;
            if (s16(dx) < s16(ax)) {
                dx = static_cast<u16>(dx + reach);
                remove = !(s16(dx) >= s16(ax));
            } else {
                ax = static_cast<u16>(p.right_x + reach);
                remove = !(s16(ax) > s16(dx));
            }
        }
        if (remove) {
            ch.frame = kSlotFree;
            bump_slot_generation(g, child_render_slot(c));
            owner.flags = static_cast<u8>(owner.flags & 0xFB);
            return;
        }
    }
    const u8 st = ch.state;
    if (st == 0) {
        ch.vel_x = sx8(p.speed);
        const u16 ax = static_cast<u16>(sx8(p.speed) + 3);
        if (!(s16(ax) > static_cast<i16>(p.max_speed))) p.speed = lo8(ax);
        if (!(s16(p.right_x) < s16(ch.x))) return;
        ch.state = 1;
        return;
    }
    if (st == 1) {
        ch.vel_x = sx8(p.speed);
        const u16 ax = static_cast<u16>(sx8(p.speed) - 3);
        if (!(s16(ax) < s16(neg16(p.max_speed)))) p.speed = lo8(ax);
        if (s16(p.left_x) < s16(ch.x)) return;
        ch.state = 0;
        return;
    }
    if (st == kChildDying) child_fall_or_die(g, c);
}

// Child kind 10: charger (cs:7665). Level 5 holds its timer at 1 while the screen shakes.
void update_charger_child(Sim& g, unsigned c) {
    cull_child_far_from_player(g, c);
    ChildSlot& ch = child_slot(g, c);
    assets::Entity& owner = entity_at(g, ch.owner);
    const u8 st = ch.state;
    if (g.st.game.current_level == 5 && g.st.per_life.shake_magnitude != 0 && st != 3 && st != kChildDying)
        owner.timer = 1;
    if (st == 0) {
        owner.flags = static_cast<u8>(owner.flags | 0x18);
        if (ch.vel_y == 0) ch.state = 1;
        return;
    }
    if (st == 1) {
        if (ch.vel_y != 0) {
            ch.state = 0;
            return;
        }
        owner.timer = 0x1E;
        ch.state = 2;
        script_step_forward(g, c);
        return;
    }
    if (st == 2) {
        u16 ax = ch.vel_x;
        if (s16(ax) < 0) ax = neg16(ax);
        if (ax < 0x10) {
            if (g.st.scratch.script_frame_flags == 0) return;
            owner.flags = 0x0F;
            u16 v = std::get<assets::KindCharger>(owner.params).speed;
            if (!(s16(ch.x) < s16(g.st.slots.player.x))) v = neg16(v);
            ch.vel_x = v;
        }
        if (lo8(g.st.per_life.sprite_pass_counter) & 3) return;
        owner.timer = static_cast<u8>(owner.timer - 1);
        if (owner.timer != 0) return;
        ch.state = 3;
        ch.vel_y = 0;
        ch.vel_x = sar16(ch.vel_x, 15);
        owner.flags = 0x36;
        script_step_forward(g, c);
        return;
    }
    if (st == 3) {
        if (g.st.scratch.script_frame_flags != 0) child_death(g, c);
        return;
    }
    if (st == kChildDying) child_fall_or_die(g, c);
}

// Child kind 11: ambush leap (cs:760F), triggered by a script frame flag.
void update_leap_child(Sim& g, unsigned c) {
    cull_child_far_from_player(g, c);
    ChildSlot& ch = child_slot(g, c);
    assets::Entity& owner = entity_at(g, ch.owner);
    const auto& p = std::get<assets::KindAmbush>(owner.params);
    const u8 st = ch.state;
    if (st == 0) {
        if (g.st.scratch.script_frame_flags == 0) return;
        ch.state = 1;
        owner.flags = static_cast<u8>(owner.flags & 0xEF);
        u16 ax = static_cast<u16>(sx8(p.speed_x) << 4);
        if (!(s16(g.st.slots.player.x) > s16(ch.x))) ax = neg16(ax);
        ch.vel_x = ax;
        ch.vel_y = neg16(static_cast<u16>(sx8(p.jump_speed) << 4));
        return;
    }
    if (st == 1) {
        const u16 lim = static_cast<u16>(sx8(p.fall_cap) << 4);
        if (s16(ch.vel_y) >= s16(lim)) return;
        ch.vel_y = static_cast<u16>(ch.vel_y + 8);
        return;
    }
    if (st == kChildDying) child_fall_or_die(g, c);
}

// Child kind 12: horizontal roller (cs:75C4). Dies (state FFh) after 9Ah frames not drawn.
void update_launched_child(Sim& g, unsigned c) {
    ChildSlot& ch = child_slot(g, c);
    assets::Entity& owner = entity_at(g, ch.owner);
    const u8 st = ch.state;
    if (st == 0) {
        u16 ax = sx8(std::get<assets::KindRoller>(owner.params).speed);
        if (s16(g.st.slots.player.x) < s16(ch.x)) ax = neg16(ax);
        ch.vel_x = static_cast<u16>(ax << 4);
        ch.state = static_cast<u8>(ch.state + 1);
        return;
    }
    if (st == 1) {
        if (ch.flags() & kFlagsDrawn) {
            owner.timer = 0;
            return;
        }
        owner.timer = static_cast<u8>(owner.timer + 1);
        if (owner.timer < 0x9A) return;
        ch.state = kChildDying;
        return;
    }
    if (st == kChildDying) child_fall_or_die(g, c);
}

}  // namespace

// ChildHandlerTable dispatch (UpdateObjects).
void run_child_handler(Sim& g, tables::ChildHandler handler, unsigned c) {
    using tables::ChildHandler;
    switch (handler) {
    case ChildHandler::UpdateGroundChild: update_ground_child(g, c); return;
    case ChildHandler::CullChildOnly: cull_child_only(g, c); return;
    case ChildHandler::UpdateBobChild: update_bob_child(g, c); return;
    case ChildHandler::UpdateWalkerChild: update_walker_child(g, c); return;
    case ChildHandler::UpdateOrbitChild: update_orbit_child(g, c); return;
    case ChildHandler::UpdatePounceChild: update_pounce_child(g, c); return;
    case ChildHandler::UpdateWanderingChild: update_wandering_child(g, c); return;
    case ChildHandler::UpdateLeaperChild: update_leaper_child(g, c); return;
    case ChildHandler::UpdateHopChild: update_hop_child(g, c); return;
    case ChildHandler::UpdatePatrolChild: update_patrol_child(g, c); return;
    case ChildHandler::UpdateChargerChild: update_charger_child(g, c); return;
    case ChildHandler::UpdateLeapChild: update_leap_child(g, c); return;
    case ChildHandler::UpdateLaunchedChild: update_launched_child(g, c); return;
    }
    unreachable_quirk("objects: unknown child handler");
}

}  // namespace objects_detail
}  // namespace pre2
