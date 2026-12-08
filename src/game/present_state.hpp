// PresentState: presentation bookkeeping kept by the simulation side (owner W2-5b): the displayed
// tile grid model (tile ring, ring rows/columns, the camera the ring was drawn for, redraw
// counters), HUD displayed values and dirty count, display/draw page roles, the composing and
// shown Scene image records and the render-slot generations (game/scene.hpp recording contract).
// Fields are added by the owner; STATE_MAP.md rows "PresentState" list the original labels that
// belong here (HudCache*, ColumnRing, RowRing, PrevCameraCol/Row, ...).
#pragma once

namespace pre2 {

struct PresentState {};

}  // namespace pre2
