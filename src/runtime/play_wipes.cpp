// The play flow's screen transitions: ClearStaggeredBlocks (with ClearBlock16x10), RevealLevelColumns,
// EnterLevelView's frame around the present module's body, and RunIrisClose (recon c/render.c,
// c/level.c EnterLevelView; effects.md 7, timing.md 7).
//
// The pixel work (block clears, column copies, blackout spans, the page copy) is the renderer's: the
// Scene transition records describe it (game/scene.hpp). What stays here is the state each loop
// keeps and changes, and the retrace waits that pace it.
#include "core/int.hpp"
#include "game/present.hpp"
#include "game/sim.hpp"
#include "game/tables/math.hpp"
#include "runtime/play.hpp"

namespace pre2::play {

namespace {

constexpr u16 kStaggeredBandStride = 0x190;   // 10 scanlines of 40 bytes
constexpr u16 kStaggeredFirstOffset = 0x19F0;
constexpr u16 kStaggeredOffsetStep = 0x320;
constexpr u16 kRevealFirstBase = 0x14;
constexpr u16 kRevealEndOffset = 0x28;

constexpr u16 kIrisStartRadius = 0xE6;
constexpr u16 kIrisStartSpeed = 4;
constexpr u16 kIrisSpeedPeriod = 0x14;
constexpr u16 kIrisPrevPointStart = 0x7D0;
constexpr u16 kIrisLastAngle = 0x40;
constexpr u16 kIrisMinBottomRow = 0xF0;

// One step of the loop body before its two retrace waits.
void wipe_step(Sim& g) {
    PlayFlowState& f = g.st.flow;
    if (f.wipe == WipeKind::StaggeredBlocks) {
        // ClearStaggeredBlocks (cs:30C6): two rows of twenty ClearBlock16x10 (no state; the
        // renderer clears band `step` of the shown image), then the transition record.
        record_staggered_blocks_step(g, static_cast<u16>(f.wipe_column_base / 400u + 1u));
    } else {
        // RevealLevelColumns (cs:3054): CopyColumnStrip at base and base + offset (no state).
        record_column_reveal_step(g, static_cast<u16>(f.wipe_column_offset / 4u + 1u));
    }
}

// The loop tail after the two waits. Returns true when the loop runs again.
bool wipe_continue(Sim& g) {
    PlayFlowState& f = g.st.flow;
    if (f.wipe == WipeKind::StaggeredBlocks) {
        f.wipe_column_base = static_cast<u16>(f.wipe_column_base + kStaggeredBandStride);
        const u16 off = f.wipe_column_offset;
        f.wipe_column_offset = static_cast<u16>(off - kStaggeredOffsetStep);
        return off >= kStaggeredOffsetStep;   // jae after the sub: no borrow
    }
    f.wipe_column_base = static_cast<u16>(f.wipe_column_base - 2);
    f.wipe_column_offset = static_cast<u16>(f.wipe_column_offset + 4);
    return f.wipe_column_offset < kRevealEndOffset;   // jb: unsigned
}

// The 65 boundary points of one iris frame (cs:31F4..3253): IrisPointX/Y, IrisPrevPointY,
// IrisAngleIndex. Returns the number of points kept (BP).
u16 iris_points(Sim& g) {
    PlayFlowState& f = g.st.flow;
    u16 bp = 0;
    std::size_t n = 0;
    f.iris_prev_point_y = kIrisPrevPointStart;
    f.iris_angle_index = 0;
    for (;;) {
        const u16 bx = f.iris_angle_index;
        const u8 r = lo8(f.iris_radius);   // mul byte ptr IrisRadius
        // The tables are read as unsigned bytes (mov al, [bx+table]; mul): the signed table
        // value's byte times the radius's low byte, then sar ax, 6.
        const u16 p = static_cast<u16>(static_cast<u8>(tables::kCosineTable[bx]) * r);
        const u16 y = static_cast<u16>(sar16(p, 6) + f.iris_center_y);
        if (s16(y) < s16(f.iris_prev_point_y) && s16(y) < s16(f.iris_bottom_row)) {
            f.iris_prev_point_y = y;
            f.iris_point_y[n] = y;
            const u16 q = static_cast<u16>(static_cast<u8>(tables::kSineTable[bx]) * r);
            f.iris_point_x[n] = static_cast<u16>(sar16(q, 6) + f.iris_center_x);
            ++n;
            ++bp;
        }
        f.iris_angle_index = static_cast<u16>(f.iris_angle_index + 1);
        if (f.iris_angle_index > kIrisLastAngle) break;   // jbe: unsigned
    }
    return bp;
}

// The scanline walk of one iris frame (cs:3259..32AE): IrisSpanX and IrisScanRow as the walk leaves
// them. The four BlackoutSpan calls per row are pixel work (Transition::iris_passes). Returns the
// word the walk compares after the frame's last point (IrisPointY[count]), for IrisPass::stale_row.
u16 iris_scan(Sim& g, u16 bp) {
    PlayFlowState& f = g.st.flow;
    // quirk (effects.md 7): the entry after the last point written this frame is stale (an
    // earlier frame's point, or the image value 0); when it matches a scan row, the walk ends
    // there (BP goes negative) instead of at row 0.
    const u16 stale_row = f.iris_point_y[bp];
    std::size_t n = 0;
    f.iris_span_x = f.iris_center_x;
    f.iris_scan_row = f.iris_bottom_row;
    for (;;) {
        if (f.iris_point_y[n] == f.iris_scan_row) {
            bp = static_cast<u16>(bp - 1);
            if (s16(bp) < 0) break;   // js loc_32B0
            f.iris_span_x = f.iris_point_x[n];
            ++n;
        }
        f.iris_scan_row = static_cast<u16>(f.iris_scan_row - 1);
        if (f.iris_scan_row == 0) break;
    }
    return stale_row;
}

}  // namespace

// ---- ClearStaggeredBlocks / RevealLevelColumns ---------------------------------------------------

// ClearStaggeredBlocks (MODULE2 cs:30C6) head: FineScroll = 0; WipeColumnBase = DisplayPage
// (kept relative to the page: 0), WipeColumnOffset = 19F0h.
void begin_staggered_blocks(Sim& g) {
    PlayFlowState& f = g.st.flow;
    g.st.per_life.fine_scroll = 0;
    f.wipe = WipeKind::StaggeredBlocks;
    f.wipe_phase = WipePhase::Step;
    f.wipe_column_base = 0;
    f.wipe_column_offset = kStaggeredFirstOffset;
}

// RevealLevelColumns (MODULE2 cs:3054) head: WipeColumnBase = 14h, WipeColumnOffset = 0.
void begin_reveal_columns(Sim& g) {
    PlayFlowState& f = g.st.flow;
    f.wipe = WipeKind::RevealColumns;
    f.wipe_phase = WipePhase::Step;
    f.wipe_column_base = kRevealFirstBase;
    f.wipe_column_offset = 0;
}

// Both loops: one step, WaitVerticalRetrace twice (timing.md 7: 9 bands = 18 R, 10 steps = 20 R).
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

// ---- EnterLevelView ------------------------------------------------------------------------------

// EnterLevelView (MODULE2 cs:3AF2) head: the camera cut, then ClearStaggeredBlocks.
void begin_enter_view(Sim& g) {
    note_camera_cut(g, CameraCut::Respawn);
    begin_staggered_blocks(g);
    g.st.flow.enter_view = EnterViewPhase::Clear;
}

// The wipe, the body (present enter_level_view: camera 0, the ring, the fixed-step camera, the
// entry pan, the overlay redraw and the ring window copy), then RevealLevelColumns.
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

// ---- RunIrisClose --------------------------------------------------------------------------------

// RunIrisClose (MODULE2 cs:316F) up to its first frame: the page copy (record_iris_start), render
// slots 2.. emptied, the centre, the bottom row, radius E6h, speed 4.
void begin_iris_close(Sim& g) {
    GameState& s = g.st;
    PlayFlowState& f = s.flow;
    // Two fills of the frame words from slot 2: 71h records, then 73h. The second reaches slots
    // 115 and 116; "slot 116" (ds:5736) is padding after the table (effects.md 7): no state.
    for (unsigned slot = kSlotProjectile0; slot < kSlotCount; ++slot) set_slot_frame(g, slot, kSlotFree);

    // IrisCenterX = -(CameraCol * 16 - PlayerX) (the camera's pixel X: view.hpp camera_px_x).
    f.iris_center_x = neg16(static_cast<u16>(camera_px_x(s) - s.slots.player.x));
    // IrisCenterY = -(CameraRow * 16 - PlayerY) - 10h - FineScroll (byte sub, then sbb ah, 0).
    u16 ay = neg16(static_cast<u16>(static_cast<u16>(s.camera.camera_row << 4) - s.slots.player.y));
    ay = static_cast<u16>(ay - 0x10);
    const u8 fs = s.per_life.fine_scroll;
    const u8 lo = lo8(ay);
    const unsigned borrow = lo < fs ? 1u : 0u;
    ay = make16(static_cast<u8>(lo - fs), static_cast<u8>(hi8(ay) - borrow));
    f.iris_center_y = ay;
    // IrisBottomRow = max(2 * IrisCenterY, F0h), unsigned.
    u16 bottom = static_cast<u16>(ay << 1);
    if (bottom < kIrisMinBottomRow) bottom = kIrisMinBottomRow;
    f.iris_bottom_row = bottom;

    f.iris_radius = kIrisStartRadius;
    f.iris_speed = kIrisStartSpeed;
    f.iris_speed_counter = 0;
    f.iris = IrisPhase::Frame;
    record_iris_start(g, s16(f.iris_center_x), s16(f.iris_center_y), f.iris_bottom_row);
}

// One frame per loop iteration: the points, the blackout walk, the speed step, DrawSpriteObjects,
// FlipDisplayPage, WaitVerticalRetrace (timing.md 7: R-paced, 48 iterations), StepPaletteFade,
// then the radius step and the loop test (jle: signed old radius <= speed).
Pace step_iris_close(Sim& g, const FlowHooks& hooks) {
    PlayFlowState& f = g.st.flow;
    for (;;) {
        switch (f.iris) {
        case IrisPhase::Start:
            begin_iris_close(g);
            break;
        case IrisPhase::Frame: {
            const u16 bp = iris_points(g);
            const u16 stale_row = iris_scan(g, bp);
            f.iris_speed_counter = static_cast<u16>(f.iris_speed_counter + 1);
            if (f.iris_speed_counter >= kIrisSpeedPeriod) {
                f.iris_speed_counter = 0;
                f.iris_speed = static_cast<u16>(f.iris_speed + 1);
            }
            record_iris_frame(g, f.iris_radius, stale_row, static_cast<u16>(kIrisStartRadius - f.iris_radius));
            nested_sprite_pass(g, hooks);
            flip_display_page(g);
            f.iris = IrisPhase::Retrace;
            return Pace::Retrace;
        }
        case IrisPhase::Retrace: {
            step_palette_fade(g);
            const u16 speed = f.iris_speed;
            const u16 old = f.iris_radius;
            f.iris_radius = static_cast<u16>(old - speed);
            if (s16(old) <= s16(speed)) {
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
