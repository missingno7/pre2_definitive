// The play flow's screen transitions: the closing bands (original: ClearStaggeredBlocks) and the
// column reveal (RevealLevelColumns) around a level entry, a respawn or a cave, and the iris that
// closes on the hero at the end of a level (RunIrisClose). recon c/render.c, c/level.c
// EnterLevelView; effects.md 7, timing.md 7.
//
// The pixel work (block clears, column copies, blackout spans, the page copy) is the renderer's: the
// Scene transition records describe it (game/scene.hpp). What stays here is the state each loop
// keeps and changes, and the retrace waits that pace it.
#include "game/present.hpp"
#include "game/sim.hpp"
#include "game/tables/math.hpp"
#include "runtime/play.hpp"

namespace pre2::play {

namespace {

// The closing bands: 9 bands of 10 scan lines, each followed by two retraces. The cursors count in
// display bytes (40 per scan line), as the original's; only the band number is used.
constexpr u16 kBandBytes = 10 * 40;
constexpr u16 kBandsFirstOffset = 6640;
constexpr u16 kBandsOffsetStep = 800;

// The column reveal: 10 steps, from the middle outward, each followed by two retraces.
constexpr u16 kRevealFirstBase = 20;
constexpr u16 kRevealBaseStep = 2;
constexpr u16 kRevealOffsetStep = 4;
constexpr u16 kRevealEndOffset = 40;

// The iris: a circle round the hero that shrinks from radius 230, a little faster every 20 frames.
constexpr u16 kIrisStartRadius = 230;
constexpr u16 kIrisStartSpeed = 4;
constexpr u16 kIrisSpeedPeriod = 20;
constexpr u16 kIrisLastAngle = 64;          // a quarter turn of the sine table, both ends included
constexpr u16 kIrisNoPointAbove = 2000;     // larger than any row
constexpr u16 kIrisMinBottomRow = 240;

// One step of the wipe, before its two retrace waits.
void wipe_step(Sim& g) {
    PlayFlowState& f = g.st.flow;
    if (f.wipe == WipeKind::StaggeredBlocks) {
        // Two rows of twenty blocks of band `step` cleared on the picture shown.
        record_staggered_blocks_step(g, static_cast<u16>(f.wipe_column_base / kBandBytes + 1));
    } else {
        // Two columns of the new picture copied onto the picture shown.
        record_column_reveal_step(g, static_cast<u16>(f.wipe_column_offset / kRevealOffsetStep + 1));
    }
}

// After the two waits: the next step. Returns true when the wipe goes on.
bool wipe_continue(Sim& g) {
    PlayFlowState& f = g.st.flow;
    if (f.wipe == WipeKind::StaggeredBlocks) {
        f.wipe_column_base = static_cast<u16>(f.wipe_column_base + kBandBytes);
        const u16 offset = f.wipe_column_offset;
        f.wipe_column_offset = static_cast<u16>(offset - kBandsOffsetStep);
        return offset >= kBandsOffsetStep;
    }
    f.wipe_column_base = static_cast<u16>(f.wipe_column_base - kRevealBaseStep);
    f.wipe_column_offset = static_cast<u16>(f.wipe_column_offset + kRevealOffsetStep);
    return f.wipe_column_offset < kRevealEndOffset;
}

// The iris outline of one frame: points on the lower-right quarter of the circle (angles 0..64),
// kept while each is above the one before and above the bottom row. Returns the number kept.
// Over these angles the table values are 0..64 and the radius is 1..230, so the original's
// unsigned byte multiply and arithmetic shift of the 16-bit product are plain arithmetic.
unsigned iris_points(Sim& g) {
    PlayFlowState& f = g.st.flow;
    unsigned kept = 0;
    f.iris_prev_point_y = kIrisNoPointAbove;
    f.iris_angle_index = 0;
    const int radius = f.iris_radius;
    for (;;) {
        const u16 angle = f.iris_angle_index;
        const u16 y = static_cast<u16>(((tables::kCosineTable[angle] * radius) >> 6) + f.iris_center_y);
        if (static_cast<i16>(y) < static_cast<i16>(f.iris_prev_point_y) && static_cast<i16>(y) < static_cast<i16>(f.iris_bottom_row)) {
            f.iris_prev_point_y = y;
            f.iris_point_y[kept] = y;
            f.iris_point_x[kept] = static_cast<u16>(((tables::kSineTable[angle] * radius) >> 6) + f.iris_center_x);
            ++kept;
        }
        ++f.iris_angle_index;
        if (f.iris_angle_index > kIrisLastAngle) break;
    }
    return kept;
}

// The scan of one iris frame, from the bottom row up: the span edge moves to each point's X at its
// row. The black spans either side are pixel work (Transition::iris_passes); here only the walk's
// final state is kept (IrisSpanX, IrisScanRow). Returns the row word the walk compares after the
// frame's last point (for IrisPass::stale_row).
u16 iris_scan(Sim& g, unsigned points) {
    PlayFlowState& f = g.st.flow;
    // quirk (effects.md 7): the entry after the last point written this frame is stale (an
    // earlier frame's point, or 0); when it matches a scan row, the walk ends there instead of
    // at row 0.
    const u16 stale_row = f.iris_point_y[points];
    int remaining = static_cast<int>(points);
    std::size_t next = 0;
    f.iris_span_x = f.iris_center_x;
    f.iris_scan_row = f.iris_bottom_row;
    for (;;) {
        if (f.iris_point_y[next] == f.iris_scan_row) {
            if (--remaining < 0) break;
            f.iris_span_x = f.iris_point_x[next];
            ++next;
        }
        --f.iris_scan_row;
        if (f.iris_scan_row == 0) break;
    }
    return stale_row;
}

}  // namespace

// ---- the closing bands and the column reveal -----------------------------------------------------

// Original: ClearStaggeredBlocks, up to its first step. The vertical fine scroll is reset.
void begin_staggered_blocks(Sim& g) {
    PlayFlowState& f = g.st.flow;
    g.st.per_life.follow.fine_scroll = 0;
    f.wipe = WipeKind::StaggeredBlocks;
    f.wipe_phase = WipePhase::Step;
    f.wipe_column_base = 0;   // relative to the page shown
    f.wipe_column_offset = kBandsFirstOffset;
}

// Original: RevealLevelColumns, up to its first step.
void begin_reveal_columns(Sim& g) {
    PlayFlowState& f = g.st.flow;
    f.wipe = WipeKind::RevealColumns;
    f.wipe_phase = WipePhase::Step;
    f.wipe_column_base = kRevealFirstBase;
    f.wipe_column_offset = 0;
}

// Both wipes: a step, then two retrace waits (timing.md 7: 9 bands = 18 retraces, 10 reveal steps
// = 20).
Pace step_wipe(Sim& g) {
    PlayFlowState& f = g.st.flow;
    for (;;) {
        switch (f.wipe_phase) {
        case WipePhase::Step:
            wipe_step(g);
            f.wipe_phase = WipePhase::Retrace1;
            return Pace::Retrace;
        case WipePhase::Retrace1:
            f.wipe_phase = WipePhase::Retrace2;
            return Pace::Retrace;
        case WipePhase::Retrace2:
            f.wipe_phase = WipePhase::Step;
            if (wipe_continue(g)) break;
            f.wipe = WipeKind::None;
            return Pace::Done;
        }
    }
}

// ---- entering the level view ---------------------------------------------------------------------

// Original: EnterLevelView, up to its first wait: a camera cut, then the closing bands.
void begin_enter_view(Sim& g) {
    note_camera_cut(g, CameraCut::Respawn);
    begin_staggered_blocks(g);
    g.st.flow.enter_view = EnterViewPhase::Clear;
}

// The bands, then the view itself (present enter_level_view: the camera, the tile ring, the entry
// pan, the overlay and the first picture), then the column reveal.
Pace step_enter_view(Sim& g) {
    PlayFlowState& f = g.st.flow;
    if (f.enter_view == EnterViewPhase::Clear) {
        const Pace p = step_wipe(g);
        if (p != Pace::Done) return p;
        enter_level_view(g);
        begin_reveal_columns(g);
        f.enter_view = EnterViewPhase::Reveal;
    }
    const Pace p = step_wipe(g);
    if (p != Pace::Done) return p;
    f.enter_view = EnterViewPhase::Clear;
    return Pace::Done;
}

// ---- the iris --------------------------------------------------------------------------------------

// Original: RunIrisClose, up to its first frame: the picture shown is copied to the draw page
// (record_iris_start), every render slot from 2 on is emptied, and the circle is centred on the
// hero (screen coordinates, 16 pixels above the hero's position).
void begin_iris_close(Sim& g) {
    GameState& s = g.st;
    PlayFlowState& f = s.flow;
    // The original's second fill reaches one slot past the table (effects.md 7): padding, no state.
    for (unsigned slot = kSlotProjectile0; slot < kSlotCount; ++slot) set_slot_frame(g, slot, kSlotFree);

    f.iris_center_x = static_cast<u16>(s.slots.player.x - camera_px_x(s));
    f.iris_center_y = static_cast<u16>(s.slots.player.y - s.camera.camera_row * 16 - 16 - s.per_life.follow.fine_scroll);
    // The scan starts at twice the centre's row, at least at row 240 (an unsigned compare).
    const u16 bottom = static_cast<u16>(f.iris_center_y << 1);
    f.iris_bottom_row = bottom < kIrisMinBottomRow ? kIrisMinBottomRow : bottom;

    f.iris_radius = kIrisStartRadius;
    f.iris_speed = kIrisStartSpeed;
    f.iris_speed_counter = 0;
    f.iris = IrisPhase::Frame;
    record_iris_start(g, static_cast<i16>(f.iris_center_x), static_cast<i16>(f.iris_center_y), f.iris_bottom_row);
}

// A frame per step: the outline, the scan, the speed-up, the sprites, the page flip, a retrace
// wait (timing.md 7: 48 frames), the palette fade step, then the smaller radius. The iris ends
// when the radius was at most the speed (a signed compare).
Pace step_iris_close(Sim& g, const FlowHooks& hooks) {
    PlayFlowState& f = g.st.flow;
    for (;;) {
        switch (f.iris) {
        case IrisPhase::Start:
            begin_iris_close(g);
            break;
        case IrisPhase::Frame: {
            const unsigned points = iris_points(g);
            const u16 stale_row = iris_scan(g, points);
            ++f.iris_speed_counter;
            if (f.iris_speed_counter >= kIrisSpeedPeriod) {
                f.iris_speed_counter = 0;
                ++f.iris_speed;
            }
            record_iris_frame(g, f.iris_radius, stale_row, static_cast<u16>(kIrisStartRadius - f.iris_radius));
            nested_sprite_pass(g, hooks);
            flip_display_page(g);
            f.iris = IrisPhase::Retrace;
            return Pace::Retrace;
        }
        case IrisPhase::Retrace: {
            step_palette_fade(g);
            const u16 old_radius = f.iris_radius;
            f.iris_radius = static_cast<u16>(old_radius - f.iris_speed);
            if (static_cast<i16>(old_radius) <= static_cast<i16>(f.iris_speed)) {
                f.iris = IrisPhase::Start;
                return Pace::Done;
            }
            f.iris = IrisPhase::Frame;
            break;
        }
        }
    }
}

}  // namespace pre2::play
