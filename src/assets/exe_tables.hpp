// Metadata tables taken from the original program image (generated; see gen/gen_exe_tables.py).
// Internal to the asset layer: the typed public views are in level.hpp, sprites.hpp, pictures.hpp.
#pragma once

namespace pre2::assets::exe {

extern const unsigned char kFrameSize[920];   // 460 frames: width, height
extern const unsigned char kFrameHot[920];    // 460 frames: hot X, raw hot Y
extern const unsigned char kLevelPalettes[768];
extern const unsigned char kStartupPalette[48];
extern const unsigned char kGameOverPalette[48];
extern const unsigned char kWorldMapPalette[48];
extern const unsigned char kMapScreenPalette[48];
extern const unsigned char kFadeTargetPalette[48];
extern const unsigned char kPresentMorphPalette[768];
extern const unsigned char kLevelMusicSlot[16];
extern const unsigned char kLevelMapRows[16];
extern const unsigned char kBackFileChar[16];
extern const unsigned char kWarpLevel[10];
extern const unsigned short kMapNode[20];
extern const unsigned short kScript[9];
extern const unsigned short kScriptFirst[17];

}  // namespace pre2::assets::exe
