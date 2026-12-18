// The minotaur: the boss of level 9 (bosses.md 4; recon c/objects.c RunLevel9Script,
// EmitLevel9Sparkles, DrawLevel9Panel).
//
// The minotaur is a picture in the level's background, a panel of tiles. A script of one byte
// per frame chooses which of its pictures (glyphs) the panel shows, drops hazards (the drift and
// falling particles; blues: a rock and a chandelier) and plays a sound; a schedule chains the
// scripts. A thrown weapon in the panel's hit window costs it one of its 24 energy points; at 0
// it shows its defeated picture and leaves four sparkles, and touching one ends the level.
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

constexpr u16 kStartEnergy = 24;
constexpr u8 kStartHitCycle = 3;       // the first hit completes a cycle of four
constexpr u8 kDefeatedGlyph = 2;       // in no script: the defeated picture

// The hit window: a thrown weapon whose position is inside it hits.
constexpr int kWindowLeft = 185;
constexpr int kWindowTop = 30;
constexpr int kWindowSize = 50;

// Script bytes: 00h..7Fh show a glyph and end the frame; 80h..FCh jump back; and three opcodes.
constexpr u8 kOpDriftParticle = 0xFF;
constexpr u8 kOpFallingParticle = 0xFE;
constexpr u8 kOpSound = 0xFD;
constexpr u8 kJumpBit = 0x80;

constexpr u16 kSparkleFrame = 0x2137;  // drawn bit already set

// Draws panel picture `glyph` (Original: DrawLevel9Panel): the 6 x 7 tiles of the level map
// block at column 20 + 6 * glyph, shown in the fixed view. Only the picture changes: the present
// module records it into the scene.
void draw_panel(Sim& g, u8 glyph) { record_level9_panel(g, glyph); }

// The four sparkles at the hit window's corner (Original: EmitLevel9Sparkles): a fan of single
// particles, like the pickup fans of the other bosses.
void emit_sparkles(Sim& g) {
    struct Velocity {
        i16 x, y;
    };
    constexpr Velocity kFan[] = {{32, -160}, {-32, -160}, {16, -176}, {-16, -176}};
    Scratch& sc = g.st.scratch;
    sc.effect_origin_x = kWindowLeft;
    sc.effect_origin_y = kWindowTop;
    for (const Velocity& v : kFan) {
        sc.effect_frame = kSparkleFrame;
        spawn_effect_burst(g, v.x, v.y, 1);
    }
}

u8 script_byte(u16 index) {
    if (index >= tables::kLevel9Scripts.size()) unreachable_quirk("Level9ScriptPtr outside Level9Scripts");
    return tables::kLevel9Scripts[index];
}

const tables::Level9ScheduleEntry& schedule_entry(u16 index) {
    if (index >= tables::kLevel9Schedule.size()) unreachable_quirk("Level9ScheduleCursor outside Level9Schedule");
    return tables::kLevel9Schedule[index];
}

// The next script of the schedule; the last entry moves back to the first.
void start_next_scheduled_script(Level9State& l9) {
    u16 index = l9.level9_schedule_cursor.index;
    const tables::Level9ScheduleEntry* entry = &schedule_entry(index);
    if (entry->script == tables::kLevel9ScheduleWrap) {
        index = static_cast<u16>(index + entry->count);   // the wrap entry's count is a move in entries
        entry = &schedule_entry(index);
    }
    l9.level9_script_ptr = entry->script;
    l9.level9_repeats_left = static_cast<u8>(entry->count);   // a byte
    l9.level9_schedule_cursor = Level9ScheduleRef{static_cast<u16>(index + 1)};
}

// The first thrown weapon inside the hit window hits (the club is not tested). The weapon is not
// destroyed and there is no cooldown: it hits again every frame it stays inside.
void check_weapon_hits(Sim& g) {
    Level9State& l9 = g.st.level9;
    for (const ProjectileSlot& p : g.st.slots.projectiles) {
        if (p.is_free()) continue;
        // The original compares the position unsigned (a negative one is far right / below).
        if (as_unsigned(p.x) < kWindowLeft || as_unsigned(p.x) >= kWindowLeft + kWindowSize) continue;
        if (as_unsigned(p.y) < kWindowTop || as_unsigned(p.y) >= kWindowTop + kWindowSize) continue;
        l9.level9_script_ptr = tables::kLevel9ScriptHit;
        // The energy is the word's low byte (the high byte is kept): down by one, not below 0.
        const unsigned energy = l9.level9_boss_energy & 0xFFu;
        const unsigned left = energy == 0 ? 0 : energy - 1;
        l9.level9_boss_energy = static_cast<u16>((l9.level9_boss_energy & 0xFF00u) | left);
        if (left == 0) emit_sparkles(g);
        l9.level9_hit_cycle = static_cast<u8>((l9.level9_hit_cycle + 1) & 3);
        if (l9.level9_hit_cycle == 0) l9.level9_script_ptr = tables::kLevel9ScriptEveryFourthHit;
        return;
    }
}

// Runs the script from Level9ScriptPtr up to the next glyph, which the panel shows.
void run_script(Sim& g) {
    Level9State& l9 = g.st.level9;
    u16 cursor = l9.level9_script_ptr.index;
    for (;;) {
        const u8 op = script_byte(cursor);
        // quirk: the three opcodes advance only the local cursor; Level9ScriptPtr stays on the
        // opcode, so the glyph after it shows again next frame (bosses.md 4.2).
        if (op == kOpDriftParticle) {
            spawn_drifting_rock(g);
            ++cursor;
            continue;
        }
        if (op == kOpFallingParticle) {
            spawn_falling_chandelier(g);
            ++cursor;
            continue;
        }
        if (op == kOpSound) {
            start_sound_effect(g, boss_detail::kSoundMinotaur);
            ++cursor;
            continue;
        }
        if (!(op & kJumpBit)) {
            ++l9.level9_script_ptr.index;
            draw_panel(g, op);
            return;
        }
        // A jump back (bytes 80h..FCh: -128..-4), one repeat used up (not below 0).
        // quirk: the original skips the decrement for byte 03h, which a jump byte never is.
        if (l9.level9_repeats_left != 0) --l9.level9_repeats_left;
        cursor = static_cast<u16>(cursor + (op - 256));
        l9.level9_script_ptr.index = cursor;
    }
}

}  // namespace

// Original: RunLevel9Script.
void run_level9_script(Sim& g) {
    Level9State& l9 = g.st.level9;
    if (l9.level9_script_ptr == kLevel9NotStarted) {
        l9.level9_schedule_cursor = Level9ScheduleRef{0};
        l9.level9_boss_energy = kStartEnergy;
        l9.level9_repeats_left = 0;
        l9.level9_hit_cycle = kStartHitCycle;
    }
    boss_detail::set_gauge_sprites(g, l9.level9_boss_energy / 4u);   // 6 sprites at full energy
    if (l9.level9_boss_energy == 0) {
        draw_panel(g, kDefeatedGlyph);
        return;
    }
    if (l9.level9_repeats_left == 0) start_next_scheduled_script(l9);
    check_weapon_hits(g);
    run_script(g);
}

}  // namespace pre2
