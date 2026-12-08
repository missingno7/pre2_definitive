// Scene: the presentation output of one simulation step (docs/ARCHITECTURE.md "Drawing routines
// that carry gameplay"). Plain immutable data: the renderer turns a Scene plus the decoded assets
// into the original 320x200 indexed picture, any number of times, without ever seeing GameState.
//
// This header is also the RECORDING CONTRACT for the simulation: every field says which routine
// fills it and at which point of the tick. The facts are those the reconstruction's capture
// records (pre2_recon 314aa21: native/frame.h, native/draw_game.c, native/enh_capture.c); here the
// simulation records them natively at the original call sites.
//
// ---- The two images ------------------------------------------------------------------------
// The original composes each frame into an image that is not on screen and shows it at the next
// FlipDisplayPage (from PresentFrame, RunIrisClose, the tally loops). Several routines edit the
// image that IS on screen (ClearStaggeredBlocks, RevealLevelColumns, the HUD strip copies), and
// the HUD strip is only redrawn when a field changed, so each of the two images keeps its own
// HUD. The simulation therefore keeps two image records as presentation state (each a
// GameplayScene plus the Transition edits applied to that image), called here the COMPOSING
// image and the SHOWN image, records each drawing routine into the record of the image the
// original draws into, swaps the roles at every FlipDisplayPage, and publishes Scene::game and
// Scene::transition = the SHOWN record (with the header fields of the step) whenever the picture on
// screen may have changed: after each PresentFrame / FlipDisplayPage, after each step of a
// transition loop (iris frame, wipe step, reveal step) and after a HUD copy to the shown image.
// The renderer never needs the other record: whatever the original reads back from a previous
// image (iris, wipe, reveal) is described inside the published record and Scene::transition.
//
// ---- Identity of sprites (docs/REUSE.md section 2) -------------------------------------------
// Every render slot (and later every pool record of the true-widescreen variant) carries a u32
// generation in the simulation. SceneSprite::id = (gen << 11) | slot. The generation of a slot is
// incremented, in the routine that does it, when:
//   (a) a record is handed out: any allocator (AllocDebrisRecord, the child/burst/pop-up/point
//       allocators, SpawnFireflyAtPlayer is not a slot), and any write that turns a frame word of
//       FFFFh (empty) into a frame, even if the record is never drawn;
//   (b) the record is freed (frame word set to FFFFh), so a later reuse of the slot cannot keep
//       the identity even if the original never drew the empty state;
//   (c) the owner changes: child slots 11..22 (record +6, EntityRef), the effect draw list slots
//       55..74 (record +9, SourceRef; BuildEffectDrawList rewrites them every frame: bump only
//       when the source differs from the previous occupant's) and the terrain slots 91..97
//       (record +9, TerrainRef);
//   (d) ResetRenderSlots (level start, checkpoint respawn) and LoadLevel: every slot.
//   (e) slot 0, the player's overlay, is the exception to (a) and (b): the player update frees
//       and rewrites it every frame, so its generation is incremented by the sprite pass when
//       the slot is occupied and was free at the previous pass (the overlay appeared), and by
//       nothing else. An overlay present in consecutive passes keeps its identity.
// Animation (frame changes, blink, flash, mirror) never bumps. Cave/room cuts keep identities.
// A presenter interpolates only between sprites of equal id (gen included).
#pragma once

#include <array>
#include <cstddef>
#include <memory>
#include <vector>

#include "assets/types.hpp"
#include "core/int.hpp"
#include "core/logical_time.hpp"
#include "game/scene_screens.hpp"

namespace pre2 {

// ---- geometry and capacities --------------------------------------------------------------------

inline constexpr int kScreenWidth = 320;      // the original output
inline constexpr int kScreenHeight = 200;
inline constexpr int kViewWidth = 320;        // the simulation's play field (sprite window)
inline constexpr int kViewHeight = 176;
inline constexpr int kHudTop = 176;           // screen row of HUD strip row 0
inline constexpr int kHudHeight = 24;         // rows 176..199 (the art covers 23; row 23 is only cleared/copied)
inline constexpr int kMaxSceneWidth = 2048;   // the widest presentation (render kMaxPresentWidth)
inline constexpr int kMarginReach = kMaxSceneWidth - kViewWidth;   // margin sources recorded this far beside the window
inline constexpr int kMarginReachY = 176;     // and this far above and below it (a presentation camera of its own)
inline constexpr int kPaintColumns = 20;      // the tile window the original keeps drawn
inline constexpr int kPaintRows = 12;

// Every render slot once (116; the widescreen simulation up to 627) + the margin records no slot
// holds (70 sources, 16 terrain entities, 157 entity records): at most 359 / 870.
inline constexpr std::size_t kMaxSceneSprites = 1024;
// 255 flakes x 3 + the particles (20; the widescreen simulation's point pool up to 256) + 20 fireflies.
inline constexpr std::size_t kMaxSceneDots = 255 * 3 + 256 + 20;
inline constexpr std::size_t kMaxForegroundTiles = 116 * 16;   // 116 slots x 4 rows x 4 neighbours
inline constexpr std::size_t kMaxHudElements = 256;
inline constexpr std::size_t kMaxPanelGlyphs = 64;        // tally panel: two text lines and their numbers
inline constexpr std::size_t kMaxIrisPasses = 64;         // RunIrisClose runs 48 frames, about half per image
inline constexpr std::size_t kMaxIrisSprites = 2;         // RunIrisClose empties every slot but 0 and 1

inline constexpr unsigned kSpriteIdSlotBits = 11;
constexpr u32 sprite_id(u32 generation, u32 slot) { return (generation << kSpriteIdSlotBits) | slot; }

// World objects of the level file that a sprite shows (SceneSprite::object): the authored record
// behind a render slot, so that a widescreen margin representation and the regular sprite that
// takes over from it can be matched (docs/WIDESCREEN.md). 0 = no authored record (the player,
// weapons, particles, pop-ups, boss parts). Within one image at most one sprite carries a key.
enum class WorldObjectKind : u32 { None = 0, EffectSource = 1, Terrain = 2, Entity = 3 };
inline constexpr unsigned kWorldObjectKindShift = 24;
constexpr u32 world_object(WorldObjectKind kind, u32 index) {
    return (static_cast<u32>(kind) << kWorldObjectKindShift) | index;
}
constexpr WorldObjectKind world_object_kind(u32 key) { return static_cast<WorldObjectKind>(key >> kWorldObjectKindShift); }
constexpr u32 world_object_index(u32 key) { return key & ((1u << kWorldObjectKindShift) - 1u); }

// A margin sprite that shows an authored record not held by any render slot (effect source,
// terrain entity, entity record: present_sprites.cpp) has slot kMarginSlotBase + ordinal and id
// kMarginIdBit | ordinal, gen = level_epoch. A margin sprite of a render slot keeps the slot's
// own slot, id and gen.
inline constexpr u16 kMarginSlotBase = 0xF000;
inline constexpr u32 kMarginIdBit = 0x80000000u;

// A fixed-capacity list (no allocation in the simulation; copies are plain memory copies).
template <class T, std::size_t N>
struct StaticList {
    std::array<T, N> items{};
    std::size_t count = 0;

    static constexpr std::size_t capacity() { return N; }
    std::size_t size() const { return count; }
    bool empty() const { return count == 0; }
    bool full() const { return count == N; }
    void clear() { count = 0; }
    // Returns false (and drops the value) when full: the capacities above are the proven maxima.
    bool push_back(const T& v) {
        if (count == N) return false;
        items[count++] = v;
        return true;
    }
    T& operator[](std::size_t i) { return items[i]; }
    const T& operator[](std::size_t i) const { return items[i]; }
    T* begin() { return items.data(); }
    T* end() { return items.data() + count; }
    const T* begin() const { return items.data(); }
    const T* end() const { return items.data() + count; }
};

// ---- world -------------------------------------------------------------------------------------

// An immutable snapshot of the level map (tile ids, 256 columns). Rows are shared between
// snapshots: when the simulation changes cells (cell changes, proximity reveals, bridge dips,
// scenery restore) it publishes a new snapshot that copies only the changed rows. A snapshot is
// published only when the map changed; scenes hold it by shared_ptr and never see the live map.
struct MapSnapshot {
    using Row = std::array<u8, 256>;
    int rows = 0;                                   // MapRows
    std::vector<std::shared_ptr<const Row>> row;    // `rows` entries

    u8 at(int column, int r) const { return (*row[static_cast<std::size_t>(r)])[static_cast<std::size_t>(column)]; }
};

// What one cell of the 20x12 tile window last received: the original keeps the window drawn and
// only updates the cells a routine touches, so the picture is NOT a function of map + animation:
// a cell loaded at the edge by scrolling shows the raw tile until the next animation pass,
// AnimateTiles redraws 11 rows while edge loads fill 12, DrawLevel9Panel paints tiles that are
// not in the map at those cells, and a restored backdrop patch keeps the backdrop origin of the
// moment it was restored.
struct TilePaint {
    bool valid = false;     // the cell received a tile since the window was (re)built
    u8 tile = 0;            // the tile id drawn (already remapped by the animation phase in force then)
    u8 tile_class = 0;      // TileClassTable class of the draw: 0 opaque, 1 backdrop only, >= 2 masked
    i16 backdrop_x = 0;     // classes >= 1: backdrop picture pixel shown at the cell's top-left
    i16 backdrop_y = 0;
};

enum class SpritePass : u8 {
    Black = 0,    // PlanePassMode 0: blink-off, the coverage is cleared to colour 0 only
    Normal = 1,   // PlanePassMode 1: clear + four colour planes
    Flash = 2,    // PlanePassMode 10h: white silhouette (clipped draws also clear and run four passes)
};

// One sprite as the sprite pass drew it. Draw order = list order (slot 115 first, slot 0 last).
struct SceneSprite {
    u16 slot = 0;           // render slot 0..115 (1 = the player)
    u32 id = 0;             // sprite_id(gen, slot)
    u32 gen = 0;
    u16 frame = 0;          // frame word & 1FFFh
    bool mirror = false;    // frame word bit 15
    SpritePass pass = SpritePass::Normal;
    bool screen_space = false;   // frame 309 (boss gauge): placed without the camera
    bool margin_only = false;    // margin source: not drawn by the sprite pass (a render slot culled by
                                 // any of its window tests, so wholly outside the window; or a record
                                 // no render slot holds, at least partly outside it); drawn behind
                                 // the regular sprites. Margin sprites trail the list as one run.
    bool attached = false;       // placed by the player's pose, not by a motion of its own (slot 0, the
                                 // player's overlay, regular or margin): a presenter moves it with
                                 // the player's sprite
    u32 object = 0;         // world_object() of the authored record shown, 0 = none
    i16 world_x = 0;        // record +0 / +2 (anchor; Y is the bottom anchor)
    i16 world_y = 0;
    i16 screen_x = 0;       // left column and top row as the pass placed them (SpriteScreenX,
    i16 screen_y = 0;       // SpriteTopRow): camera, FineScroll and ShakeRows already applied
};

enum class DotKind : u8 { Particle, Firefly, Flake };

// A single OR-plotted pixel in the composed image (screen coordinates of the play field).
struct SceneDot {
    i16 x = 0;
    i16 y = 0;
    u8 or_colour = 15;      // ORed into the pixel: 15, or 14 for fireflies with an even timer
    DotKind kind = DotKind::Particle;
    u16 before_sprite = 0;  // number of sprites recorded when it was plotted: it is drawn before
                            // that sprite; == sprite count: after the foreground tiles
    bool margin_only = false;   // margin point: a record the routine did not plot because it lies
                                // outside the simulation's window (view_width x view_height; x, y
                                // relative to that window), within reach_x / reach_y of it; drawn
                                // only outside it, after the foreground
};

// One DrawForegroundTile call that passed its in-image gate.
struct ForegroundTile {
    u8 column = 0;          // world cell (map column, map row)
    u8 row = 0;
    u8 tile = 0;            // map tile id (the graphic is TileForegroundGraphic[tile] of FRONT.SQZ)
};

// ---- HUD strip ---------------------------------------------------------------------------------

// Opaque art copied by the HUD routines (colour 0 included). Sources: ALLFONTS.SQZ and sprite
// frames; the numbers are the reconstruction's HUD element kinds.
enum class HudArt : u8 {
    Background = 0,   // DrawStatusBarBackground: the 320x23 strip art at (0, 0)
    BonusBox = 1,     // ClearBonusLetterRow: strip art columns 264..311 at (264, 0), 48x23
    Glyph = 2,        // BlitHudGlyph: 16x12 glyph `index` (0..9 digits, 10/11 pips, 12..16 BONUS)
    Digit = 3,        // BlitHudDigit: 16x11 digit `index`
    SpriteGlyph = 4,  // BlitHudSpriteGlyph: 16x11 planes of sprite frame F1h + (i8)index
    Clear = 6,        // colour 0
};

// The field owning an element (UpdateHud's destinations), for layouts that move whole fields.
// Spans: lives 0..64, score 64..192, energy 192..256, BONUS 256..320; the background art is the
// whole strip.
enum class HudField : u8 { Lives, Score, Energy, Bonus, Strip };
inline constexpr std::array<int, 5> kHudFieldX = {0, 64, 192, 256, 320};

struct HudElement {
    HudArt art = HudArt::Clear;
    u8 index = 0;
    HudField field = HudField::Strip;
    i16 x = 0, y = 0;                  // art origin in strip coordinates (y 0 = screen row 176)
    i16 x0 = 0, y0 = 0, x1 = 0, y1 = 0;  // visible part (half-open), inside the art and the strip
};

// Everything the HUD strip (screen rows 176..199) of one image shows: opaque draws painted in
// list order over colour 0. The list is complete: an empty list is a black strip. The helpers
// keep it bounded by dropping elements that a later draw covers entirely (pixel-exact, because
// every HUD draw is opaque).
//
// Recording (into the record of the image the original writes; a destination offset d of the
// original, relative to its image, is strip x = (d % 40) * 8, y = d / 40 - 176):
//   DrawStatusBarBackground: composing.hud.draw(Background, 0, 0, 0), then the copy of its 23
//       rows: shown.hud.copy(composing.hud, 0, 0, 320, 23).
//   ClearBonusLetterRow: draw(BonusBox, 0, 264, 0). BlitHudGlyph / BlitHudDigit /
//       BlitHudSpriteGlyph with a destination in rows 176..199: draw(Glyph / Digit / SpriteGlyph,
//       index, x, y). UpdateHud's final copy when HudDirtyCount != 0: shown.hud.copy(composing.hud,
//       0, 0, 320, 23) (23 rows: row 23 keeps its own content).
//   ClearDrawPage / a full clear of an image / SetLevelVideoMode (both images): hud.reset().
//   Any whole-image copy (RunIrisClose's copy of the composing image to the shown one): the whole
//       record is copied, HUD included.
// Ordinary level entry resets both images (mode 0Dh); bonus levels skip that, so their HUD
// survives the load (LevelStart).
struct HudStrip {
    StaticList<HudElement, kMaxHudElements> elements;

    void reset() { elements.clear(); }

    static constexpr int art_width(HudArt a) { return a == HudArt::Background ? 320 : a == HudArt::BonusBox ? 48 : 16; }
    static constexpr int art_height(HudArt a) {
        return a == HudArt::Background || a == HudArt::BonusBox ? 23 : a == HudArt::Glyph ? 12 : 11;
    }
    static constexpr HudField field_of(int x0, int x1) {
        const int c = (x0 + x1) / 2;
        int f = 0;
        while (f + 1 < 4 && c >= kHudFieldX[static_cast<std::size_t>(f + 1)]) ++f;
        return static_cast<HudField>(f);
    }

    // An opaque art draw with its origin at strip (x, y).
    bool draw(HudArt art, u8 index, int x, int y) {
        HudElement e;
        e.art = art;
        e.index = index;
        e.x = static_cast<i16>(x);
        e.y = static_cast<i16>(y);
        e.x0 = static_cast<i16>(x);
        e.y0 = static_cast<i16>(y);
        e.x1 = static_cast<i16>(x + art_width(art));
        e.y1 = static_cast<i16>(y + art_height(art));
        e.field = art == HudArt::Background ? HudField::Strip : field_of(x, x + art_width(art));
        return append(e);
    }
    // Colour 0 over a rectangle (half-open).
    bool clear(int x0, int y0, int x1, int y1) {
        HudElement e;
        e.art = HudArt::Clear;
        e.x = static_cast<i16>(x0);
        e.y = static_cast<i16>(y0);
        e.x0 = static_cast<i16>(x0);
        e.y0 = static_cast<i16>(y0);
        e.x1 = static_cast<i16>(x1);
        e.y1 = static_cast<i16>(y1);
        e.field = field_of(x0, x1);
        return append(e);
    }
    // The rectangle of `from` copied to the same place of this strip.
    bool copy(const HudStrip& from, int x0, int y0, int x1, int y1) {
        if (&from == this) return true;
        bool ok = clear(x0, y0, x1, y1);
        for (const HudElement& src : from.elements) {
            HudElement e = src;
            e.x0 = static_cast<i16>(e.x0 > x0 ? e.x0 : x0);
            e.y0 = static_cast<i16>(e.y0 > y0 ? e.y0 : y0);
            e.x1 = static_cast<i16>(e.x1 < x1 ? e.x1 : x1);
            e.y1 = static_cast<i16>(e.y1 < y1 ? e.y1 : y1);
            ok = append(e) && ok;
        }
        return ok;
    }

private:
    bool append(HudElement e) {
        if (e.x0 < 0) e.x0 = 0;
        if (e.y0 < 0) e.y0 = 0;
        if (e.x1 > kScreenWidth) e.x1 = kScreenWidth;
        if (e.y1 > kHudHeight) e.y1 = kHudHeight;
        if (e.x0 >= e.x1 || e.y0 >= e.y1) return true;
        std::size_t kept = 0;
        for (std::size_t i = 0; i < elements.count; ++i) {
            const HudElement& o = elements.items[i];
            const bool covered = o.x0 >= e.x0 && o.x1 <= e.x1 && o.y0 >= e.y0 && o.y1 <= e.y1;
            if (!covered) elements.items[kept++] = o;
        }
        elements.count = kept;
        return elements.push_back(e);
    }
};

// A text/number glyph drawn into the play field of a cleared image (the exit tally panel:
// RenderTallyPanel, RenderTallyPercent, DrawHudText). Screen coordinates of its top-left; a
// destination offset d of the original is x = (d % 40) * 8, y = d / 40.
struct PanelGlyph {
    HudArt art = HudArt::Digit;   // Digit, SpriteGlyph (letters, '%') or Glyph
    u8 index = 0;
    i16 x = 0;
    i16 y = 0;
};

// ---- the gameplay picture ------------------------------------------------------------------------

enum class Surface : u8 {
    World,     // the play field composed from the level (CopyRingWindowToPage and what follows)
    Cleared,   // an image cleared to colour 0 (ClearDrawPage, SetLevelVideoMode) with whatever was
               // drawn on it since: the exit sequence's tally panel, its sprites, nothing at all
};

enum class CameraCut : u8 {
    None,
    Room,      // TryCaveTrigger (identities kept)
    Respawn,   // EnterLevelView from LevelStart / RestartFromCheckpoint (identities reset)
    Level,     // LoadLevel (level_epoch bumped, identities reset)
};

// What a camera of the presentation's own needs to know about the player (render/follow_camera.hpp).
// Presentation only: nothing in the simulation reads it. Recorded by DrawSpriteObjects for every
// World image it draws into (the frozen iris image too), from the state the pass itself draws (so
// x, y equal the world_x, world_y of the slot-1 sprite when that sprite is in the list). Reset by
// CopyRingWindowToPage; a Cleared image has none.
struct CameraSubject {
    bool present = false;   // the player's record (slot 1) is occupied
    i16 x = 0;              // PlayerX, PlayerY: the record position (Y = the feet)
    i16 y = 0;
    // AirborneFlag == 2 after this tick's UpdatePlayerCollision: FinishPlayerLanding ran (a landing
    // on a ground tile, or the platform branch with PlayerOnPlatform, vertical rides included).
    // False in the air (1), on the hard-landing bounce (0), above the map (FFh).
    bool grounded = false;
    bool flying = false;    // PlayerAltModeFlag != 0 (alt mode, the hang-glider)
    // The player is not under control: a nested Bounce / Exit / GameOver sequence (the death
    // bounce, the level exit and its iris, the game-over path), or RespawnState, EndSignal or
    // LevelEndMode set (the tick that requested them).
    bool held = false;
    // The idle look-around (UpdatePlayerStateIdle loc_5D83; input_look = keypad 5, or left and
    // right held together, while standing still off a platform) asked for a pan in this tick:
    // +1 facing right, -1 facing left, whether or not the simulation's own window still had room
    // for it (its column test). 0 when the pan is disabled (LevelFlags bit 1, a follow gate).
    i8 look = 0;
};

struct GameplayScene {
    // What the image is. Recorded when the image is started: CopyRingWindowToPage starts a World
    // image (all world lists below emptied, camera fields set); ClearDrawPage and
    // SetLevelVideoMode start a Cleared one (lists emptied, hud.reset()).
    Surface surface = Surface::Cleared;
    bool world_valid() const { return surface == Surface::World; }

    // ---- camera: the values CopyRingWindowToPage used for this image --------------------------
    i32 camera_x = 0;           // CameraCol * 16 (world pixel of the left edge)
    i32 camera_y = 0;           // CameraRow * 16 + FineScroll (world pixel of the top edge)
    u8 fine_scroll = 0;         // FineScroll (normally 0..15; camera.md 4 for larger values)
    i16 shake_rows = 0;         // ShakeRows used by this image (written by the PREVIOUS tick's
                                // UpdateCameraShake): world and sprites moved down, top rows black
    u16 view_width = kViewWidth;
    u16 view_height = kViewHeight;
    // Set on the first World image composed into EACH of the two images after the cut
    // (TryCaveTrigger: Room; EnterLevelView: Respawn; LoadLevel: Level). Suppresses interpolation.
    CameraCut camera_cut = CameraCut::None;
    u8 level_flags = 0;         // LevelFlags as is (2: no horizontal follow, 4: forced vertical scroll)
    u8 room = 0;                // ScrollFollowGate (set by TryCaveTrigger)
    u16 camera_limit_column = 0;    // CameraRightLimitCol (conditional, not a hard clamp: camera.md)
    u16 camera_limit_row = 0;       // max(MapRows - 11, 0) (ScrollViewDown)
    // The lowest row the simulation's camera may rest at while the player is where he is at this
    // image's sprite pass: camera_limit_row, or less while the level's camera band holds the view
    // up (UpdateVerticalCamera, CameraBandTopRow: camera.md 3). Recorded by DrawSpriteObjects:
    // min(CameraBandTopRow + 1, camera_limit_row) while PlayerY <= (CameraBandTopRow + 11) * 16
    // (unsigned) and LevelFlags bit 2 is clear, else camera_limit_row. A camera of the
    // presentation's own shows no row below (camera_band_row + 11) * 16 + 15.
    u16 camera_band_row = 0;
    bool foreground_enabled = false;   // OptionBits bit 1 (FRONT.SQZ loaded)

    // ---- the camera subject and the coverage of the lists -------------------------------------
    CameraSubject subject;
    // How far beyond the simulation's window (camera_x, camera_y, view_width x view_height) the
    // sprite and dot lists are COMPLETE: every occupied render slot and every authored record of
    // the margin classes (present_sprites.cpp) whose sprite touches the window grown by reach_x
    // to the left and right and reach_y up and down is in `sprites` (regular or margin_only), and
    // every particle and firefly point in it is in `dots`. 0, 0: only the window itself (margin
    // capture off or partial, a frozen image). A presentation camera never shows the world
    // outside it. Set by DrawSpriteObjects when its capture ran completely
    // (GameConfig::MarginSources::All, a World image not frozen by the iris); 0, 0 from
    // CopyRingWindowToPage, for Cleared images, for the frozen iris image (RunIrisClose start)
    // and for an image reframed to the 320 stage (view_stage). Classes the capture does not
    // represent (entity kinds 0, 10, 11, 12 before their spawn, snow flakes) are not covered.
    u16 reach_x = 0;
    u16 reach_y = 0;

    // ---- tiles ------------------------------------------------------------------------------
    // The newest map snapshot at CopyRingWindowToPage (needed outside the 20x12 window only:
    // widescreen margins, a cell never painted).
    std::shared_ptr<const MapSnapshot> map;
    // AnimRemapPtr as a phase 0..2 ((ptr - 6688h) / 100h): the animation table in force at
    // CopyRingWindowToPage (only used outside the painted window).
    u8 anim_phase = 0;
    // The tile window at CopyRingWindowToPage, cell (c, r) = paints[r * 20 + c] = world cell
    // (CameraCol + c, CameraRow + r). The simulation keeps this grid as presentation state,
    // indexed like the original's ring (it rotates with ColumnRing/RowRing), and copies it out in
    // camera order here. Writers, each at its call: BlitTileCell (via DrawTileRow, DrawTileColumn,
    // AnimateTiles, RedrawOverlayTiles, EnterLevelView) sets {valid, tile, class}; class 0 -> 0,
    // masked -> its class (>= 2); RestoreTileBackdrop sets {valid, tile 0, class 1, backdrop_x =
    // 16 * c, backdrop_y = 16 * r - FineScroll} (the BackdropCursor - 40 * FineScroll source)
    // and a masked tile drawn after it keeps that origin; DrawLevel9Panel sets the 6x7 cells
    // c = 12..17, r = 0..6 to {valid, map tile at column 20 + 6 * panel + c - 12, class 0}.
    // EnterLevelView / LoadLevel invalidate the grid before refilling it.
    std::array<TilePaint, kPaintColumns * kPaintRows> paints{};

    // ---- sprites, points, foreground ------------------------------------------------------------
    // DrawSpriteObjects (draw_object, at loc_28B6, i.e. only for a slot that passed the culls and
    // reached the blitter, BLACK passes included): one entry per blit. The list is emptied at
    // the start of each DrawSpriteObjects call of this image. A World image's pass then appends
    // the margin sprites (margin_only) as one trailing run in the same slot order
    // (present_sprites.cpp record_margin_sources; reach_x / reach_y above).
    StaticList<SceneSprite, kMaxSceneSprites> sprites;
    // Every plotted point, in plot order, recorded as it is plotted (before its record moves on
    // or is freed):
    //   UpdateEffectParticles: after the move, before X = FFFFh: (X - CameraCol*16,
    //     Y - sbyte(FineScroll) - CameraRow*16) when both are unsigned < (320, 176); colour 15.
    //   UpdateFireflies: (X/8 - CameraCol*16, Y/8 - CameraRow*16) when unsigned < (320, 176);
    //     colour 15 for an odd timer, 14 for an even timer (bit 0 of the pixel is kept).
    //   UpdateWindAndFlakes: flake byte a (0..6999 after the wrap), mask m = 02h << cl on row 0
    //     and 03h << cl on the next row for the first SnowWind - SnowWind/2 flakes: one dot per
    //     set bit (80h >> i) at (a % 40 * 8 + i, a / 40 [+ 1]); colour 15.
    // (320, 176: the widescreen simulation's width_px, height_px.) A particle or firefly point
    // outside those bounds is recorded as a margin point (margin_only, signed coordinates) when it
    // lies within reach_x / reach_y of the window (GameConfig::MarginSources::All).
    // before_sprite = sprites.size() at the plot, the trailing margin sprites not counted.
    StaticList<SceneDot, kMaxSceneDots> dots;
    // DrawForegroundOverSprites: each DrawForegroundTile call that passes its gate (destination
    // inside rows 0..159 of the image), in call order. Drawn at (column*16 - camera_x,
    // row*16 - camera_y) without ShakeRows (quirk, rendering.md 4).
    StaticList<ForegroundTile, kMaxForegroundTiles> foreground;
    // Cleared images only: the glyphs drawn into the play field (exit tally panel), in order;
    // drawn before the sprites.
    StaticList<PanelGlyph, kMaxPanelGlyphs> panel;

    // ---- HUD ----------------------------------------------------------------------------------
    // The HUD strip of this image (see HudStrip for the writers). Part of the image record, not
    // of the game values: score/energy changes appear only when UpdateHud redraws and copies.
    HudStrip hud;
};

// ---- transitions ---------------------------------------------------------------------------------

enum class TransitionKind : u8 {
    None = 0,
    Iris = 1,             // RunIrisClose (exit sequence)
    ColumnReveal = 2,     // RevealLevelColumns (level entry, respawn, cave)
    StaggeredBlocks = 3,  // ClearStaggeredBlocks (level end, death, cave, warp)
    PaletteFade = 4,      // a front-end palette fade (gameplay fades are in Scene::palette only)
    MapScroll = 5,        // world-map scroll (front end)
};
enum class TransitionPhase : u8 { Closing = 0, Covered = 1, Opening = 2 };

// One iris frame as applied to the image it drew into.
struct IrisPass {
    u16 radius = 0;       // IrisRadius of the frame (its low byte is the multiplier)
    u16 stale_row = 0;    // the word the scan compares after the frame's last point
                          // (IrisPointY[count]): a stale point of an earlier frame or of
                          // BuildDecorList's list, which can end the scan early (effects.md 7)
};

// The transition in progress for the published image. The destructive ones edit an image that
// is described by Scene::game; the renderer regenerates the edits from the fields below:
//
// Iris: Scene::game = the image RunIrisClose copied to both images at its start (the composing
//   image of the tick that reached the exit: its world, sprites, dots, foreground and HUD),
//   frozen for the whole iris. iris_passes = the frames applied to the published image, oldest
//   first (the two images alternate, so each holds every other frame; RunIrisClose appends one
//   entry per loop iteration to the composing image's list before its DrawSpriteObjects).
//   Each pass blacks out, over all 200 rows, everything outside the quarter-circle walk of its
//   radius around (centre_x, centre_y) down from iris_bottom_row, with BlackoutSpan's byte
//   arithmetic. iris_sprites = that image's latest post-blackout sprite pass (slots 0 and 1).
//   step = frames done (230 - radius in the reconstruction's numbering), centre_x/y =
//   IrisCenterX/Y, radius = IrisRadius, iris_bottom_row = IrisBottomRow.
// StaggeredBlocks: Scene::game = the image on screen when ClearStaggeredBlocks started (the
//   shown record, untouched); step = completed band steps 1..9: step k blacks rows 10k..10k+9
//   and 166-10k..175-10k across the play field. The HUD rows are not touched.
// ColumnReveal: Scene::game = the composing record (the newly drawn world being copied in) BUT
//   with hud = the shown record's HUD (the reveal copies play-field columns only); step =
//   completed steps 1..10: step k copied the 16-pixel columns 10-k and 10+k (column 0 is never
//   copied). The rest of the play field is colour 0: every RevealLevelColumns call follows a
//   completed ClearStaggeredBlocks of the same shown image (EnterLevelView, TryCaveTrigger).
// The simulation sets kind/step at each step of those loops, then publishes; it clears the
// transition when the shown image is replaced by a flip (after the iris the shown images stay
// blackened: kind stays Iris with the final passes until the next image is shown).
struct Transition {
    TransitionKind kind = TransitionKind::None;
    TransitionPhase phase = TransitionPhase::Closing;
    u16 step = 0;
    u16 steps = 0;              // 48 iris (nominal), 10 reveal, 9 staggered blocks
    i16 centre_x = 0;           // iris centre (screen pixels, no shake); MapScroll: scroll x
    i16 centre_y = 0;           // MapScroll: scroll y
    i16 radius = 0;
    u16 iris_bottom_row = 0;
    StaticList<IrisPass, kMaxIrisPasses> iris_passes;
    StaticList<SceneSprite, kMaxIrisSprites> iris_sprites;
};

// ---- the scene ---------------------------------------------------------------------------------

enum class SceneKind : u8 { None, Gameplay, Screen };

// How the DAC reached Scene::palette from the palette of the scene before it (presentation only;
// nothing in the simulation reads it; set by Game::collect_scene from StepOutput::palette_cut,
// which the DAC writers of the simulation raise for instantaneous writes). Fade: only steps of a
// fade that continues the earlier state (the presenter may blend between the two palettes over
// the time between the publications, entry by entry); Cut: anything else (mode set, palette
// load, a fade's first step when the DAC did not hold the state it steps away from, fades
// disabled by the original's option). Meaningless when the two palettes are equal.
enum class PaletteChange : u8 { Cut = 0, Fade = 1 };

// What a fade in progress will do next, for presenting it continuously (presentation only; set by
// the simulation's fade routines from the same rules they run, completed with the time by
// Game::collect_scene; nothing in the simulation reads it). For each palette entry that the
// fade will still change: the colour it will have at its next change and in how many retraces
// after the publication that change is published (1 = at the first retrace after it, counted
// from `first_at`, the time of that retrace; the clock grid is exact). 0 = the entry will not
// change again.
struct PaletteAhead {
    std::array<assets::Rgb6, 256> next{};
    std::array<u16, 256> retraces{};
    LogicalTime first_at{};
};

struct Scene {
    SceneKind kind = SceneKind::None;
    u32 sim_frame = 0;      // MainFrameLoop iterations since start-up (the frame that produced it)
    u32 sim_step = 0;       // DrawSpriteObjects calls since start-up, nested loops included
                            // (death bounce, cave pass, iris, tally): distinct (sim_frame,
                            // sim_step) = distinct views
    u8 level = 0;           // the level LoadLevel loaded (its assets): CurrentLevel runs ahead of
                            // it during the exit / warp sequences
    u32 level_epoch = 0;    // incremented by every LoadLevel (selects the level assets)
    bool blank = false;     // DisableVideoOutput in force: the output shows black
    // The DAC as the original holds it when this picture is shown: SetLevelPalette,
    // StepPaletteFade (it runs after the flip: the faded entries belong to the next published
    // scene), front-end fades. Gameplay uses entries 0..15.
    std::array<assets::Rgb6, 256> palette{};
    PaletteChange palette_change = PaletteChange::Cut;
    std::shared_ptr<const PaletteAhead> palette_ahead;   // a retrace-paced fade in progress, else null
    Transition transition;
    GameplayScene game;     // kind == Gameplay
    ScreenScene screen;     // kind == Screen
};

}  // namespace pre2
