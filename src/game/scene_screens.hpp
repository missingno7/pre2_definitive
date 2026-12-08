// The presentation output of a front-end screen (pictures, menu, world map, credits, intro, game
// over). Extension point of game/scene.hpp: Scene::screen is valid when Scene::kind is
// SceneKind::Screen.
//
// Owned by the front-end engineer, who fills this struct with the semantic state of each screen
// (kind, picture, text layers, pan, reveal progress, ...; docs/REUSE.md 1.2 and 5 "Front-end
// screens") and adds its renderer to src/render/. It must stay plain copyable data that depends
// only on core/ and assets/ headers, with no reference into GameState.
#pragma once

namespace pre2 {

struct ScreenScene {};

}  // namespace pre2
