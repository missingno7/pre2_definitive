// The level-9 script and panel (recon c/objects.c RunLevel9Script, EmitLevel9Sparkles,
// DrawLevel9Panel, MODULE3 cs:6ADD..6CA6; bosses.md 4).
#include "game/boss.hpp"

#include "core/trap.hpp"
#include "game/boss_internal.hpp"
#include "game/effects.hpp"
#include "game/objects.hpp"
#include "game/sim.hpp"
#include "game/sound.hpp"
#include "game/tables/boss.hpp"

namespace pre2 {
namespace {

// DrawLevel9Panel (cs:6C0D): panel picture `glyph` (6 x 7 tiles of the level map block at
// column 14h + 6 * glyph) into the tile ring. VRAM only: no game state changes; the picture is
// recorded into the Scene by the present module.
void draw_level9_panel(Sim& g, u8 glyph) { record_level9_panel(g, glyph); }

// EmitLevel9Sparkles (cs:6BDB): four single particles, frame 2137h, at (B9h, 1Eh).
void emit_level9_sparkles(Sim& g) {
    Scratch& sc = g.st.scratch;
    sc.effect_origin_x = 0x00B9;
    sc.effect_origin_y = 0x001E;
    u16 ax = 0x20;
    u16 dx = 0xFF60;
    for (int i = 0; i < 4; ++i) {
        sc.effect_frame = 0x2137;
        dx = spawn_effect_burst(g, ax, dx, 1);
        ax = neg16(ax);
        if (!(s16(ax) < 0)) {
            ax = w16(ax - 0x10);
            dx = w16(dx - 0x10);
        }
    }
}

u8 level9_script_byte(u16 index) {
    if (index >= tables::kLevel9Scripts.size()) unreachable_quirk("Level9ScriptPtr outside Level9Scripts");
    return tables::kLevel9Scripts[index];
}

const tables::Level9ScheduleEntry& level9_schedule_entry(u16 index) {
    if (index >= tables::kLevel9Schedule.size()) unreachable_quirk("Level9ScheduleCursor outside Level9Schedule");
    return tables::kLevel9Schedule[index];
}

}  // namespace

// RunLevel9Script (cs:6ADD). (The original sets ES = A000h here and leaves it; in this routine
// only DrawLevel9Panel's VRAM reads use it: recon c/objects.c:1725.)
void run_level9_script(Sim& g) {
    Level9State& l9 = g.st.level9;
    if (l9.level9_script_ptr == kLevel9NotStarted) {
        l9.level9_schedule_cursor = Level9ScheduleRef{0};
        l9.level9_boss_energy = 0x18;
        l9.level9_repeats_left = 0;
        l9.level9_hit_cycle = 3;
    }
    boss_detail::set_gauge_sprites(g, sar16(l9.level9_boss_energy, 2));
    if (l9.level9_boss_energy == 0) {
        draw_level9_panel(g, 2);
        return;
    }

    if (l9.level9_repeats_left == 0) {
        u16 bx = l9.level9_schedule_cursor.index;
        const tables::Level9ScheduleEntry* e = &level9_schedule_entry(bx);
        if (e->script == tables::kLevel9ScheduleWrap) {
            bx = w16(bx + e->count);   // the wrap word is a relative move in entries
            e = &level9_schedule_entry(bx);
        }
        l9.level9_script_ptr = e->script;
        l9.level9_repeats_left = lo8(e->count);
        l9.level9_schedule_cursor = Level9ScheduleRef{w16(bx + 1)};
    }

    // The hit window: thrown weapons only, record point inside (B9h..EAh, 1Eh..4Fh). The weapon
    // is not freed.
    for (unsigned n = 0; n < kProjectileSlots; ++n) {
        const ProjectileSlot& p = g.st.slots.projectiles[n];
        if (p.frame == kSlotFree) continue;
        if (w16(p.x - 0xB9) >= 0x32) continue;
        if (w16(p.y - 0x1E) >= 0x32) continue;
        l9.level9_script_ptr = tables::kLevel9ScriptHit;
        const u8 nv = sat_dec8(lo8(l9.level9_boss_energy));
        l9.level9_boss_energy = with_lo8(l9.level9_boss_energy, nv);
        if (nv == 0) emit_level9_sparkles(g);
        l9.level9_hit_cycle = static_cast<u8>((l9.level9_hit_cycle + 1) & 3);
        if (l9.level9_hit_cycle == 0) l9.level9_script_ptr = tables::kLevel9ScriptEveryFourthHit;
        break;
    }

    u16 bx = l9.level9_script_ptr.index;
    for (;;) {
        const u8 al = level9_script_byte(bx);
        // quirk: the opcodes FFh/FEh/FDh advance only the local cursor; Level9ScriptPtr stays on
        // the opcode, so its +1 below shows the following glyph again next frame (bosses.md 4.2).
        if (al == 0xFF) {
            spawn_drift_particle(g);
            bx = w16(bx + 1);
            continue;
        }
        if (al == 0xFE) {
            spawn_falling_particle(g);
            bx = w16(bx + 1);
            continue;
        }
        if (al == 0xFD) {
            start_sound_effect(g, 2);
            bx = w16(bx + 1);
            continue;
        }
        if (!(al & 0x80)) {
            l9.level9_script_ptr.index = w16(l9.level9_script_ptr.index + 1);
            draw_level9_panel(g, al);
            return;
        }
        // quirk: the original skips the decrement for byte 03h, which a jump byte never is.
        l9.level9_repeats_left = sat_dec8(l9.level9_repeats_left);
        bx = w16(bx + sx8(al));
        l9.level9_script_ptr.index = bx;
    }
}

}  // namespace pre2
