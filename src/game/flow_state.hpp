// PlayFlowState: state of the runtime play flow (owner W2-6): the lifecycle machine of
// LevelStart / MainFrameLoop / UpdateLevelState and the multi-frame sequences it runs (iris
// close, staggered-block wipe, column reveal, death bounce, exit walk and tally, pause, in-game
// credits, checkpoint restart, game-over path). Fields are added by the owner; STATE_MAP.md rows
// "PlayFlowState" list the original labels that belong here (the Iris* workspace, the wipe
// cursors CS WipeColumnBase / WipeColumnOffset).
#pragma once

namespace pre2 {

struct PlayFlowState {};

}  // namespace pre2
