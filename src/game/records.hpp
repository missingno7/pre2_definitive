// Runtime-only records of the game state: typed references that replace the original DATA
// pointers, the 116 render slots, and the small pools (rope dots, flies, the tree's leaves, boss
// pose, input log, pristine bank). Layout sources: include/RECORDS.INC,
// entities.md 4 and 10, effects.md 1 and 5, bosses.md 2-4, input.md 6. docs/STATE_MAP.md maps
// every original label and record offset to these fields.
#pragma once

#include <array>
#include <cstddef>

#include "assets/level_records.hpp"
#include "core/int.hpp"
#include "game/tables/player.hpp"
#include "game/tables/refs.hpp"

namespace pre2 {

// ---- references ---------------------------------------------------------------------------
//
// One convention (docs/TABLE_MAP.md "Reference types"): a reference is an element index in the
// unit of the thing it points into. Script-heap references are the generated tables:: types
// (original pointer p -> (p - base) / unit; a jump word w moves a word-heap index by s16(w) / 2,
// a byte-heap index by s8(b)). The remaining references are defined here. STATE_MAP.md lists the
// conversion, range and sentinel of every pointer-valued field.

using tables::BossAnimRef;          // kBossAnimScripts, byte index
using tables::CreatureScriptRef;       // kCreatureScripts, word index
using tables::GameOverPathRef;      // kGameOverOrbitPaths, word index
using tables::Level9ScriptRef;      // kLevel9Scripts, byte index
using tables::PlayerAnimRef;        // kPlayerAnimScripts, word index
using tables::ProjectileScriptRef;  // kProjectileScripts, word index
using tables::WindScriptRef;        // kWindScripts, word index

struct SpawnerRef {         // a creature's spawner: index into LevelBlock::entities.records (list order)
    u16 index = 0;
    friend constexpr bool operator==(SpawnerRef, SpawnerRef) = default;
};
struct PickupRef {           // a pool slot's link: index into LevelBlock::pickups
    u16 index = kNone;
    static constexpr u16 kNone = 0xFFFF;   // the original 0xFFFF
    friend constexpr bool operator==(PickupRef, PickupRef) = default;
};
struct TerrainRef {          // a terrain slot's link: index into LevelBlock::platforms
    u16 index = 0;
    static constexpr u16 kNone = 0xFFFF;   // the original 0xFFFF (ResetRenderSlots' level-5 fill)
    friend constexpr bool operator==(TerrainRef, TerrainRef) = default;
};
struct Level9ScheduleRef {   // entry index into tables::kLevel9Schedule (4-byte entries; wrap -6)
    u16 index = 0;
    friend constexpr bool operator==(Level9ScheduleRef, Level9ScheduleRef) = default;
};
struct VScrollStepRef {      // start index into tables::kVScrollStepReadWindow
    u16 index = kCoarse;
    static constexpr u16 kFine = 0;      // VScrollStepTable
    static constexpr u16 kCoarse = 132;  // VScrollCoarseStepTable (image value)
    friend constexpr bool operator==(VScrollStepRef, VScrollStepRef) = default;
};
struct AnimPhaseRef {        // tile-animation phase table number: 0..2 (AnimPhaseTables[n]);
    u8 index = 0;            // the advance wraps at 3 (the original compares with AnimTileFlags)
    static constexpr u8 kPhaseCount = 3;
    friend constexpr bool operator==(AnimPhaseRef, AnimPhaseRef) = default;
};

// State-only sentinels the tables do not name (STATE_MAP.md "Pointer-valued fields").
inline constexpr BossAnimRef kNoBossAnim{0xFFFF};          // BossAnimPtr/BossAnimLatch 0x0000 ("none")
inline constexpr Level9ScriptRef kLevel9NotStarted{0xFFFF};  // Level9ScriptPtr 0xFFFF (ResetLevelState)
inline constexpr ProjectileScriptRef kNoProjectileScript{0xFFFF};  // the slot's script word is 0 after ResetRenderSlots


// ---- render slots (116 x 12h; entities.md 4, game-state.md 5) --------------------
//
// One typed record per slot group, each deriving from the common header. Draw order is slot
// 115 down to 0; group capacities and allocation order are gameplay. Only the fields a group's
// code (or a documented cross-group reader) uses are stored; STATE_MAP.md lists them all.

// ---- the sprite frame word ----------------------------------------------------------------
//
// What a render slot shows, in one 16-bit word (the trace's and the DS image's RS_FRAME):
// the sprite frame number in bits 0..12, then three flags: drawn (set by the last sprite pass
// that placed the sprite inside the window), flash (a request the next pass consumes: drawn white
// once) and mirror. All sixteen bits set mark a free slot, so a free slot also reads as drawn,
// flashing and mirrored; the code tests is_free first wherever that matters. The words are kept
// as u16 (the tables, the script heaps and the trace hold them so); these name the bits.
inline constexpr u16 kSlotFree = 0xFFFF;          // the frame word of an empty slot
inline constexpr u16 kFrameNumberMask = 0x1FFF;
inline constexpr u16 kFrameDrawn = 0x2000;        // drawn by the last DrawSpriteObjects pass
inline constexpr u16 kFrameFlash = 0x4000;        // flash request, consumed by the draw
inline constexpr u16 kFrameMirror = 0x8000;
inline constexpr u16 kFrameFlags = kFrameDrawn | kFrameFlash | kFrameMirror;

constexpr u16 frame_number(u16 word) { return static_cast<u16>(word & kFrameNumberMask); }
constexpr bool frame_drawn(u16 word) { return (word & kFrameDrawn) != 0; }
constexpr bool frame_flashing(u16 word) { return (word & kFrameFlash) != 0; }
constexpr bool frame_mirrored(u16 word) { return (word & kFrameMirror) != 0; }
constexpr u16 mirror_bit(bool mirrored) { return mirrored ? kFrameMirror : u16{0}; }
constexpr u16 flash_flipped(u16 word) { return static_cast<u16>(word ^ kFrameFlash); }   // a free slot's word too
constexpr u16 mirror_flipped(u16 word) { return static_cast<u16>(word ^ kFrameMirror); }
// `word` with its frame number replaced by `number` (bits 0..12); the flags stay.
constexpr u16 with_frame_number(u16 word, u16 number) {
    return static_cast<u16>((word & kFrameFlags) | (number & kFrameNumberMask));
}
// `word` showing frame `number`, mirrored or not; its drawn and flash bits stay.
constexpr u16 with_pose(u16 word, u16 number, bool mirrored) {
    return static_cast<u16>((word & (kFrameDrawn | kFrameFlash)) | mirror_bit(mirrored) | (number & kFrameNumberMask));
}

struct SlotHeader {
    i16 x = 0;      // world X pixels (left of the map is negative)
    i16 y = 0;      // world Y pixels, bottom anchor (above the map is negative)
    u16 frame = 0;  // the frame word above; kSlotFree = free
    u8 blink = 0;   // blink countdown, ticked by DrawSpriteObjects

    constexpr bool is_free() const { return frame == kSlotFree; }
    constexpr u16 frame_number() const { return pre2::frame_number(frame); }
    constexpr bool drawn() const { return frame_drawn(frame); }
    constexpr bool flashing() const { return frame_flashing(frame); }
    constexpr bool mirrored() const { return frame_mirrored(frame); }
    constexpr void request_flash() { frame = static_cast<u16>(frame | kFrameFlash); }
    // The sprite pass: every slot it visits loses the drawn bit; one it places in the window
    // gets it back and its flash request is consumed.
    constexpr void clear_drawn() { frame = static_cast<u16>(frame & ~kFrameDrawn); }
    constexpr void mark_drawn() { frame = static_cast<u16>((frame | kFrameDrawn) & ~kFrameFlash); }
    friend constexpr bool operator==(const SlotHeader&, const SlotHeader&) = default;
};

// Slot 0: the player's overlay, a sprite drawn over the body: the swung weapon, or the hang
// glider and the upper body that holds it.
struct PlayerOverlaySlot : SlotHeader {};  // x = RenderSlots, y = PlayerRenderY, frame = PlayerSprite, blink = PlayerOverlayBlink

// The player's states and animations (player.md 2, 3, 9). A state is what the input asks for
// (tables::kInputAnimTable: 0..7; Hurt while the hurt timer is high); it selects the state's
// handler (tables::kStateHandlers, kGliderStateHandlers) and is also the animation id of its
// script (tables::kAnimSeqPtrTable index) and, mostly, the key the script runs under (AnimKey).
// The handlers choose a few animations of their own (10h..13h); in glider mode a state's script
// is the one at glider_script(state).
enum class PlayerAnim : u8 {
    Idle = 0,           // standing; also the refused jump and the crouched walk's overspeed
    Run = 1,            // Left or Right
    Jump = 2,           // Up
    Attack = 3,         // Fire
    CrouchWalk = 4,     // Down with Left or Right: walking crouched, charging the club
    Crouch = 5,         // Down
    JumpAttack = 6,     // Up + Fire
    CrouchAttack = 7,   // Down + Fire
    Hurt = 8,           // the hurt timer is still high (not from the input)
    OutOfBreath = 0x10,
    IdleFidget = 0x11,
    Skid = 0x12,
    LookAround = 0x13,
    GliderScripts = 0x20,   // the first glider script: glider_script(state)
    // A key no state has (the glider pickup writes it): the next state's script starts afresh
    // (unless it is the hurt state's speed key FFh, a speed of -1).
    Restart = 0xFF,
};
constexpr u8 index_of(PlayerAnim a) { return static_cast<u8>(a); }
constexpr PlayerAnim glider_script(PlayerAnim state) {
    return static_cast<PlayerAnim>(index_of(PlayerAnim::GliderScripts) + index_of(state));
}

// CurrentAnimId: the key the running player script runs under. The same key on the next frame
// lets the script continue; another restarts it (set_player_anim). A state or an animation id
// is a key (the conversion is implicit), but a key need not be one of them, so there is no
// conversion back: quirk: the crouched walk and the hurt state run their script under a speed
// instead of their state (AnimKey::speed): the crouched walk's speed before its acceleration
// (0..32), the low byte of the hurt state's speed after friction. The script restarts whenever
// that speed changes (player.md 3), and a speed equal to another id counts as that id (the
// camera's shake reads 20h, the crouched walk at full speed).
struct AnimKey {
    u8 value = 0;   // the byte the original stores (and the trace prints)

    constexpr AnimKey() = default;
    constexpr AnimKey(PlayerAnim a) : value(index_of(a)) {}   // implicit: every id is a key
    static constexpr AnimKey speed(u8 speed) {
        AnimKey k;
        k.value = speed;
        return k;
    }
    friend constexpr bool operator==(AnimKey, AnimKey) = default;
};
// SubAnimKey when no idle variation runs (0: no variation is keyed Idle).
inline constexpr PlayerAnim kNoIdleVariation = PlayerAnim::Idle;

// Body frames the game names (the frame number of PlayerSlot::frame; docs/GLOSSARY.md).
inline constexpr u8 kFrameIdleFist = 0x0A;      // the idle fidget's raised fist (anim 11h: 09h, 0Ah, 08h)
inline constexpr u8 kFrameFalling = 0x0C;
inline constexpr u8 kFrameFallingLong = 0x0D;   // from the 12th frame of falling
inline constexpr u8 kFrameCrouchWalk = 0x15;

// Slot 1: the player record. blink is PlayerHurtTimer.
struct PlayerSlot : SlotHeader {
    i16 vel_x = 0;              // PlayerVelX: 1/16 px per frame, + = right
    u8 motion_shift = 0;        // MotionShift
    i16 facing = 0;             // PlayerFacing: +1 right, -1 left, 0 not chosen yet in this life
    AnimKey current_anim_id = PlayerAnim::Idle;      // CurrentAnimId: the key the script runs under
    PlayerAnimRef anim_cursor = tables::kNoPlayerAnim;  // PlayerAnimPtr (0x0000 -> kNoPlayerAnim)
    i16 vel_y = 0;              // PlayerVelY: 1/16 px per frame, + = down
    PlayerAnim sub_anim_key = kNoIdleVariation;      // SubAnimKey: the idle variation's key (10h..13h)
};

// Slots 2..5: thrown weapons ("followers").
struct ProjectileSlot : SlotHeader {
    i16 vel_x = 0;              // 1/16 px per frame; its sign is the mirror source
    u8 kind = 0;                // ProjectileKindHandlers index
    ProjectileScriptRef script = kNoProjectileScript;  // written at the launch; the tally and the
                                                       // game-over screen reuse the slot without it
    i16 vel_y = 0;              // 1/16 px per frame, + = down
};

// Slots 6..10: the dust puffs, a ring (PopupRingHead) that the player's runs, skids and landings
// and the weapons' hits on secrets fill. Header only.
struct DustSlot : SlotHeader {};

// Slots 11..22: the creatures (entities.md 4).
struct CreatureSlot : SlotHeader {
    SpawnerRef owner{};          // no sentinel; valid while the slot is live
    i16 vel_x = 0;              // 1/16 px per frame; -1 = face left, no X step (kFaceLeft)
    i16 vel_y = 0;              // 1/16 px per frame, + = down
    CreatureScriptRef script{};
    u8 state = 0;               // FFh dying; >= 0Ah committed
    u8 hit_points = 0;
    u8 hit_counter = 0;         // bits 0..1 stomps, 2..5 pogo bounces

    constexpr bool faces_left() const { return vel_x < 0; }   // the mirror bit (the facing byte's bit 7)
};
inline constexpr u8 kCreatureDying = 0xFF;
inline constexpr u8 kCreatureCommitted = 0x0A;

// Slots 23..54 (burst particles) and 55..74 (effect draw list, rebuilt per frame by
// BuildEffectDrawList; also the exit-tally flights). One type for both groups because
// ProcessPlayerContacts walks all 52 with this layout and the tally reuses vel_y.
struct PoolSlot : SlotHeader {
    i16 vel_x = 0;              // 1/16 px per frame
    PickupRef link{};           // the pickup (draw list) or kNone (particles)
    i16 life = 0;               // particle lifetime in frames; never written for the draw list
    i16 vel_y = 0;              // 1/16 px per frame; tally flight fall speed
};

// Slots 75..90: score popups (SpawnDebrisElement / TickDebrisSlots).
struct PopupSlot : SlotHeader {
    u16 life = 0;               // freed when it reaches exactly 0
};

// Slots 91..97: visible platforms (+ 0xFFFF terminator); 98..102: the tree's leaves (level 5),
// each showing its TreeLeaf record (the slot the player is tested against).
struct TerrainSlot : SlotHeader {
    TerrainRef link{};          // written by UpdateTerrainEntities, never read back
};

// Slots 103..107: boss parts / level-5 parts. Slots 108..115: gauge. Header only.
struct BossPartSlot : SlotHeader {};
struct GaugeSlot : SlotHeader {};

inline constexpr unsigned kSlotCount = 116;
inline constexpr unsigned kSlotOverlay = 0;
inline constexpr unsigned kSlotPlayer = 1;
inline constexpr unsigned kSlotProjectile0 = 2;
inline constexpr unsigned kProjectileSlots = 4;
inline constexpr unsigned kSlotDust0 = 6;
inline constexpr unsigned kDustSlots = 5;
inline constexpr unsigned kSlotCreature0 = 11;
inline constexpr unsigned kCreatureSlots = 12;
inline constexpr unsigned kSlotPool0 = 23;          // particles 23..54, draw list 55..74
inline constexpr unsigned kParticleSlots = 32;
inline constexpr unsigned kDrawListSlots = 20;
inline constexpr unsigned kPoolSlots = kParticleSlots + kDrawListSlots;   // the 52-record contact walk
inline constexpr unsigned kSlotDrawList0 = kSlotPool0 + kParticleSlots;   // 55
inline constexpr unsigned kSlotPopup0 = 75;
inline constexpr unsigned kPopupSlots = 16;
inline constexpr unsigned kSlotTerrain0 = 91;       // terrain 91..97, the tree's leaves 98..102
inline constexpr unsigned kTerrainDrawSlots = 7;
inline constexpr unsigned kLeafSlots = 5;
inline constexpr unsigned kTerrainSlots = kTerrainDrawSlots + kLeafSlots;
inline constexpr unsigned kSlotLeaf0 = kSlotTerrain0 + kTerrainDrawSlots;  // 98
inline constexpr unsigned kSlotBossPart0 = 103;
inline constexpr unsigned kBossPartSlots = 5;
inline constexpr unsigned kSlotGauge0 = 108;
inline constexpr unsigned kGaugeSlots = 8;

// ---- the true-widescreen simulation's pool extensions (docs/WIDESCREEN_SIMULATION.md) --------
//
// pre2_recon c/pools.c: in the optional widescreen simulation the creatures, burst particles,
// effect draw list (pickup/source projections), score pop-ups, rope dots (one-pass points) and
// terrain projections grow past their original capacities up to these maxima. The original
// records keep their slots and order; the extension records follow them in role order and get
// render slot numbers 116.. (one block per role, in the order below), so a record's slot number
// stays its identity (scene.hpp). The classic simulation never touches the extensions.
inline constexpr unsigned kWideCreatureMax = 128;
inline constexpr unsigned kWideParticleMax = 256;
inline constexpr unsigned kWideDrawListMax = 70;    // every authored effect source
inline constexpr unsigned kWidePopupMax = 128;
inline constexpr unsigned kWidePointMax = 256;
inline constexpr unsigned kWideTerrainMax = 16;     // every authored platform

inline constexpr unsigned kSlotWideCreature0 = kSlotCount;                                       // 116
inline constexpr unsigned kSlotWideParticle0 = kSlotWideCreature0 + (kWideCreatureMax - kCreatureSlots);         // 232
inline constexpr unsigned kSlotWideDrawList0 = kSlotWideParticle0 + (kWideParticleMax - kParticleSlots);  // 456
inline constexpr unsigned kSlotWidePopup0 = kSlotWideDrawList0 + (kWideDrawListMax - kDrawListSlots);     // 506
inline constexpr unsigned kSlotWideTerrain0 = kSlotWidePopup0 + (kWidePopupMax - kPopupSlots);            // 618
inline constexpr unsigned kWideSlotCount = kSlotWideTerrain0 + (kWideTerrainMax - kTerrainDrawSlots);     // 627

// What a render slot holds. The widescreen extension slots (116..626) continue the roles of the
// growable pools.
enum class SlotRole : u8 { Overlay, Player, Projectile, Dust, Creature, Particle, DrawList, Popup, Terrain, Leaf, BossPart, Gauge };

// A render slot's role and its record's index among that role's records: the original records
// first, the widescreen extension's after them (slot 116 holds creature 12). The inverse of
// pools.hpp's *_slot_number.
struct SlotPlace {
    SlotRole role;
    unsigned index;
};

constexpr SlotPlace role_of(unsigned slot) {
    if (slot >= kSlotCount) {
        if (slot < kSlotWideParticle0) return {SlotRole::Creature, kCreatureSlots + (slot - kSlotWideCreature0)};
        if (slot < kSlotWideDrawList0) return {SlotRole::Particle, kParticleSlots + (slot - kSlotWideParticle0)};
        if (slot < kSlotWidePopup0) return {SlotRole::DrawList, kDrawListSlots + (slot - kSlotWideDrawList0)};
        if (slot < kSlotWideTerrain0) return {SlotRole::Popup, kPopupSlots + (slot - kSlotWidePopup0)};
        return {SlotRole::Terrain, kTerrainDrawSlots + (slot - kSlotWideTerrain0)};
    }
    if (slot == kSlotOverlay) return {SlotRole::Overlay, 0};
    if (slot == kSlotPlayer) return {SlotRole::Player, 0};
    if (slot < kSlotDust0) return {SlotRole::Projectile, slot - kSlotProjectile0};
    if (slot < kSlotCreature0) return {SlotRole::Dust, slot - kSlotDust0};
    if (slot < kSlotPool0) return {SlotRole::Creature, slot - kSlotCreature0};
    if (slot < kSlotDrawList0) return {SlotRole::Particle, slot - kSlotPool0};
    if (slot < kSlotPopup0) return {SlotRole::DrawList, slot - kSlotDrawList0};
    if (slot < kSlotTerrain0) return {SlotRole::Popup, slot - kSlotPopup0};
    if (slot < kSlotLeaf0) return {SlotRole::Terrain, slot - kSlotTerrain0};
    if (slot < kSlotBossPart0) return {SlotRole::Leaf, slot - kSlotLeaf0};
    if (slot < kSlotGauge0) return {SlotRole::BossPart, slot - kSlotBossPart0};
    return {SlotRole::Gauge, slot - kSlotGauge0};
}

struct WideSlots {
    std::array<CreatureSlot, kWideCreatureMax - kCreatureSlots> creatures{};
    std::array<PoolSlot, kWideParticleMax - kParticleSlots> particles{};
    std::array<PoolSlot, kWideDrawListMax - kDrawListSlots> draw_list{};
    std::array<PopupSlot, kWidePopupMax - kPopupSlots> popups{};
    std::array<TerrainSlot, kWideTerrainMax - kTerrainDrawSlots> terrain{};
};

struct RenderSlots {
    PlayerOverlaySlot overlay{};                                      // 0
    PlayerSlot player{};                                      // 1
    std::array<ProjectileSlot, kProjectileSlots> projectiles{};   // 2..5
    std::array<DustSlot, kDustSlots> dust{};                  // 6..10
    std::array<CreatureSlot, kCreatureSlots> creatures{};        // 11..22
    std::array<PoolSlot, kPoolSlots> pool{};                  // 23..74
    std::array<PopupSlot, kPopupSlots> popups{};              // 75..90
    std::array<TerrainSlot, kTerrainSlots> terrain{};         // 91..102
    std::array<BossPartSlot, kBossPartSlots> boss_parts{};    // 103..107
    std::array<GaugeSlot, kGaugeSlots> gauge{};               // 108..115
    WideSlots wide{};                                         // 116..626 (widescreen simulation only)

    PoolSlot& particle(unsigned i) { return pool[i]; }
    PoolSlot& draw_list(unsigned i) { return pool[kParticleSlots + i]; }
    TerrainSlot& leaf(unsigned i) { return terrain[kTerrainDrawSlots + i]; }

    // Common header of slot 0..115 (and of the widescreen extension slots 116..626), for the
    // generic walks (DrawSpriteObjects, visibility, hitbox tests on mixed groups, whole-table
    // fills).
    SlotHeader& header(unsigned slot) {
        const auto [role, i] = role_of(slot);
        switch (role) {
        case SlotRole::Overlay: return overlay;
        case SlotRole::Player: return player;
        case SlotRole::Projectile: return projectiles[i];
        case SlotRole::Dust: return dust[i];
        case SlotRole::Creature: return i < kCreatureSlots ? creatures[i] : wide.creatures[i - kCreatureSlots];
        case SlotRole::Particle: return i < kParticleSlots ? particle(i) : wide.particles[i - kParticleSlots];
        case SlotRole::DrawList: return i < kDrawListSlots ? draw_list(i) : wide.draw_list[i - kDrawListSlots];
        case SlotRole::Popup: return i < kPopupSlots ? popups[i] : wide.popups[i - kPopupSlots];
        case SlotRole::Terrain: return i < kTerrainDrawSlots ? terrain[i] : wide.terrain[i - kTerrainDrawSlots];
        case SlotRole::Leaf: return leaf(i);
        case SlotRole::BossPart: return boss_parts[i];
        case SlotRole::Gauge: break;
        }
        return gauge[i];
    }
    const SlotHeader& header(unsigned slot) const { return const_cast<RenderSlots*>(this)->header(slot); }
};

// ---- bodies of slots reused by screens (class X) ------------------------------------------
//
// The level-intro scene and the game-over screen use slots with layouts of their own. Their
// headers stay in RenderSlots (drawn by the same pass); the body bytes they use live here.
// No gameplay routine reads these bytes before ResetRenderSlots clears them (STATE_MAP.md
// "Render slot aliasing").

struct IntroSpriteBody {        // slots 2..9 in RunLevelIntroScene (RenderSlot2Owner..State)
    u16 owner = 0;              // written 0, not read
    bool faces_left = false;    // the word 0 or -1; bit 7 of its byte mirrors the frame
    CreatureScriptRef script{};    // kIntroSceneCreatureScript at setup (StepSpriteAnimation)
    i16 hop_vel = 0;            // walk-off hop velocity, 1/16 px per frame (y: negative is up)
};
struct GameOverItemBody {       // slots 31..33 (pool 8..10) in RunGameOverScreen
    i16 dy = 0;                 // orbit Y offset, pixels
    u8 phase = 0;               // orbit phase
    GameOverPathRef path{};     // kGameOverOrbitPath0..2
};
struct ScreenSlotBodies {
    std::array<IntroSpriteBody, 8> intro{};          // slots 2..9
    std::array<u16, 8> game_over_letter_sway{};      // slots 1..8
    std::array<GameOverItemBody, 3> game_over_items{};  // slots 31..33
};

// ---- rope dots: DebrisRecord, 20 x 6 (entities.md 10) ----------------------------------------

struct RopeDot {
    i16 x = 0;         // anchor X; kRopeDotFree (-1)
    i16 y = 0;         // anchor Y
    u8 angle = 0;      // 256 per turn (DEBRIS_KIND)
    i8 distance = 0;   // px from the anchor (DEBRIS_PHASE)

    constexpr bool is_free() const;
};
inline constexpr std::size_t kRopeDotCount = 20;
inline constexpr i16 kRopeDotFree = -1;   // the X of a free rope dot
constexpr bool RopeDot::is_free() const { return x == kRopeDotFree; }

// ---- the tree's falling leaves: L5Projectile, 5 x 0Bh (bosses.md 3.2) ----------------------
//
// The only writer is the tree's leaf drop (boss_level5.cpp); render slots kSlotLeaf0.. show them.

struct TreeLeaf {
    i16 x = 0;
    i16 y = 0;
    u16 frame = 0;       // base frame; kSlotFree = free (the mirror slot shows it)
    i16 vel_y = 0;       // 1/16 px per frame
    i16 drift = 0;
    i8 drift_step = 0;

    constexpr bool is_free() const { return frame == kSlotFree; }
};
inline constexpr std::size_t kTreeLeafCount = 5;

// ---- flies, 20 x 8 (effects.md 1); also wall-impact markers --------------------------

struct Fly {
    i16 x = 0;        // 1/8 px; kFlyFree
    i16 y = 0;        // 1/8 px
    i8 vel_x = 0;     // 1/8 px per frame
    i8 vel_y = 0;
    i8 timer = 0;     // retarget timer (stale on creation)
    u8 flee = 0;      // low 3 bits

    constexpr bool is_free() const;
};
inline constexpr std::size_t kFlyCount = 20;
inline constexpr i16 kFlyFree = 0x55AA;   // the X of a free fly (ResetLevelState's fill)
constexpr bool Fly::is_free() const { return x == kFlyFree; }

inline constexpr std::size_t kFlakeCount = 256;   // FlakeTable, words

// ---- boss pose: BossPart0..4, 5 x 6 (bosses.md 2.6) -----------------------------------------

struct BossPose {
    i16 x = 0;       // BossPartNX
    i16 y = 0;       // BossPartNY
    u16 frame = 0;   // BossPartNFrame; 0x8000 mirror (BossPartNFrameHi = high byte)

    constexpr u8 frame_high() const { return hi8(frame); }
};
inline constexpr std::size_t kBossPoseCount = 5;
inline constexpr u8 kBossPartUnset = 0xFF;   // Boss*PartSlot before the first PlaceBossParts (original 0x0000)

// ---- input log (input.md 6) ----------------------------------------------------------------

struct InputLogEntry {
    u8 value = 0;   // bits 0 L, 1 R, 2 U, 3 D, 4 fire, 5 look
    u8 count = 0;   // InputLogCounts: held for count + 1 polls
};
// Entries 0..1021 hold input; entry 1022 is the end word (0x55AA in every recorded log). Entry
// 1023 is DemoExpertFlag/DemoStartLevel, kept as separate fields.
inline constexpr std::size_t kInputLogEntries = 1023;
inline constexpr u16 kInputLogEnd = 0x55AA;
inline constexpr u16 kInputLogRecordLimit = 0x7FC;   // InputLogCursor bound (byte offset)

// ---- pristine bank (SavePristineTriggerRows / RestoreSceneryMap; triggers.md 3) ----------

struct PristineBlock {
    u16 map_offset = 0;    // top-left cell of the saved rectangle
    u8 rows = 0;           // rows + steps
    u8 cols = 0;
    std::array<u8, 256> cells{};   // row-major, rows * cols used
};
inline constexpr std::size_t kPristineBlockCount = assets::kProximityTriggerCount;

}  // namespace pre2
