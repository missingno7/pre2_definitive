// parse_level_state: the state block of a level file (kStateBlockSize bytes) as typed records
// (level_records.hpp; level-format.md section 5, docs/STATE_MAP.md "Record offsets").
//
// Every field is read with explicit little-endian loads at its original offset. Bytes no routine
// reads (proximity +9, terrain +8 / +0Eh of the falling kind / +9 of the directional kind, kind 12
// +0Eh) are skipped. The values are the file's: LoadLevel's run-time fix-ups are simulation.
#include <cstddef>
#include <span>
#include <string>

#include "assets/error.hpp"
#include "assets/level.hpp"
#include "assets/sprites.hpp"

namespace pre2::assets {

namespace {

// A read cursor over one section of the block. `base` is the section's offset inside the state
// block; messages report block offsets (docs/STATE_MAP.md gives the original's address of each).
struct Reader {
    std::span<const u8> bytes;   // the whole record or section
    std::size_t base = 0;        // block offset of bytes[0]

    u8 u8_at(std::size_t o) const { return bytes[o]; }
    u16 u16_at(std::size_t o) const { return static_cast<u16>(bytes[o] | (bytes[o + 1] << 8)); }
    // Two's-complement reads of the signed fields (positions, speeds, distances).
    i8 i8_at(std::size_t o) const { return static_cast<i8>(u8_at(o)); }
    i16 i16_at(std::size_t o) const { return static_cast<i16>(u16_at(o)); }
    Reader sub(std::size_t o, std::size_t n) const { return Reader{bytes.subspan(o, n), base + o}; }
};

std::string hex(std::size_t v) {
    static const char* digits = "0123456789ABCDEF";
    std::string s;
    do {
        s.insert(s.begin(), digits[v & 15]);
        v >>= 4;
    } while (v != 0);
    return s + "h";
}

[[noreturn]] void fail(const LevelFile& /*level*/, const std::string& what) {
    throw AssetError(AssetError::Kind::Corrupt, "level state block", what);
}

Reader section_reader(const LevelFile& level, StateSection s) {
    const StateSectionInfo& info = state_section_info(s);
    return Reader{level.section(s), info.offset};
}

// ---- tables and header -------------------------------------------------------------------------

LevelTileTables parse_tile_tables(const LevelFile& level) {
    LevelTileTables t;
    const Reader side = section_reader(level, StateSection::SideTileClass);
    const Reader ground = section_reader(level, StateSection::GroundType);
    const Reader flags = section_reader(level, StateSection::TileFlags);
    for (std::size_t i = 0; i < kTileIdCount; ++i) {
        const u8 side_class = side.u8_at(i);
        const u8 ground_contact = ground.u8_at(i);
        const u8 tile_flags = flags.u8_at(i);
        if (side_class >= kSideContactCount || ground_contact >= kGroundContactCount ||
            (tile_flags & kTileFlagCeilingMask) >= kCeilingContactCount) {
            fail(level, "tile " + hex(i) + ": contact class outside the supported dispatch tables");
        }
        t.side_tile_class_table[i] = side_class;
        t.ground_type_table[i] = ground_contact;
        t.tile_flags_table[i] = tile_flags;
    }
    if ((t.tile_flags_table.back() & kTileFlagDip) != 0)
        fail(level, "tile FFh: a bridge dip requires a following tile");
    return t;
}

LevelHeader parse_header(const LevelFile& level) {
    LevelHeader h;
    h.camera_band_top_row = section_reader(level, StateSection::CameraBandTopRow).u16_at(0);
    h.level_start_x = section_reader(level, StateSection::LevelStartX).i16_at(0);
    h.level_start_y = section_reader(level, StateSection::LevelStartY).i16_at(0);
    h.camera_right_limit_col = section_reader(level, StateSection::CameraRightLimitCol).u16_at(0);
    h.level_flags = LevelFlags{section_reader(level, StateSection::LevelFlags).u8_at(0)};
    return h;
}

// ---- fixed-stride records ----------------------------------------------------------------------

CaveTrigger parse_cave_trigger(const Reader& r) {
    CaveTrigger c;
    c.source_tile = r.u16_at(0);
    c.camera = r.u16_at(2);
    c.dest = r.u16_at(4);
    c.gate = r.u8_at(6);
    return c;
}

ProximityTrigger parse_proximity_trigger(const Reader& r) {
    ProximityTrigger p;
    p.map_offset = r.u16_at(0);
    p.cols = r.u8_at(2);
    p.rows = r.u8_at(3);
    p.state = r.u16_at(4);
    p.steps = r.u8_at(8);   // +9 is read by no routine
    return p;
}

CellChange parse_cell_change(const Reader& r) {
    CellChange c;
    c.camouflage_tile = r.u8_at(0);
    c.saved_tile = r.u8_at(1);
    c.timer_flags = r.u8_at(2);
    c.cell = r.u16_at(3);
    return c;
}

Pickup parse_pickup(const Reader& r) {
    Pickup e;
    e.x = r.i16_at(0);
    e.y = r.i16_at(2);
    e.frame = r.u16_at(4);
    e.sway = r.i8_at(6);
    return e;
}

FallingPlatform parse_terrain_falling(const Reader& r) {
    FallingPlatform f;
    f.fall_speed = r.u8_at(0x07);   // +8 unread
    f.reload = r.u8_at(0x09);
    f.state = r.u8_at(0x0A);
    f.displacement = r.i16_at(0x0B);
    f.delay = r.u8_at(0x0D);        // +0Eh unread
    return f;
}

MovingPlatform parse_terrain_directional(const Reader& r) {
    MovingPlatform d;
    d.target = r.u16_at(0x07);      // +9 unread
    d.period = r.u16_at(0x0A);
    d.counter = r.u16_at(0x0C);
    d.cur_speed = r.i8_at(0x0E);
    return d;
}

Platform parse_platform(const Reader& r) {
    Platform t;
    t.x = r.i16_at(0);
    t.y = r.i16_at(2);
    t.sprite = r.u16_at(4);
    t.flags = r.u8_at(6);
    if ((t.flags & kPlatformMotionMask) == kPlatformFalling) {
        t.motion = parse_terrain_falling(r);
    } else {
        t.motion = parse_terrain_directional(r);
    }
    return t;
}

BossBlock parse_boss(const Reader& r) {
    BossBlock b;
    b.boss_min_x = r.i16_at(0);
    b.boss_max_x = r.i16_at(2);
    b.boss_level_factor = r.u8_at(4);
    b.boss_energy = r.i16_at(5);
    b.boss_state = r.u8_at(7);
    b.boss_x = r.i16_at(8);
    b.boss_y = r.i16_at(10);
    return b;
}

// ---- entity list -------------------------------------------------------------------------------

// Kind parameters at +0Dh.. of the record (the record is `stride` bytes long, already checked to
// hold the kind's stride).
SpawnerParams parse_spawner_params(u8 kind, const Reader& r) {
    switch (kind) {
    case 0: return KindDropper{};
    case 1: return KindPassive{};
    case 2: return KindRopeBob{r.i8_at(0x0D), r.i8_at(0x0E)};
    case 3: return KindRopeWalker{r.u8_at(0x0D)};
    case 4: return KindPendulum{r.u8_at(0x0D), r.u8_at(0x0E), r.u8_at(0x0F), r.u8_at(0x10)};
    case 5: return KindPouncer{r.u8_at(0x0D), r.u8_at(0x0E), r.u8_at(0x0F)};
    case 6:
        return KindWanderer{r.u8_at(0x0D), r.i8_at(0x0E), r.i8_at(0x0F),
                            r.i8_at(0x10), r.i16_at(0x11), r.i16_at(0x13)};
    case 7: return KindDiver{r.u8_at(0x0D), r.i8_at(0x0E)};
    case 8: return KindHopper{r.u8_at(0x0D), r.i8_at(0x0E), r.i8_at(0x0F), r.u8_at(0x10)};
    case 9: return KindPatroller{r.i16_at(0x0D), r.i16_at(0x0F), r.i8_at(0x11), r.u8_at(0x12)};
    case 10: return KindCharger{r.u8_at(0x0D)};
    case 11: return KindAmbusher{r.i8_at(0x0D), r.i8_at(0x0E), r.i8_at(0x0F)};
    default: return KindRoller{r.i8_at(0x0D)};   // 12; +0Eh unread
    }
}

Spawner parse_spawner(const Reader& r, u8 kind) {
    Spawner e;
    e.stride = r.u8_at(0);
    e.expert_only = (r.u8_at(1) & kSpawnerExpertOnly) != 0;
    e.sprite = r.u16_at(2);
    e.flags = r.u8_at(4);
    e.hp = r.u8_at(5);
    e.period = r.u8_at(6);
    e.timer = r.u8_at(7);
    e.score_class = r.i8_at(8);
    e.x = r.i16_at(9);
    e.y = r.i16_at(0x0B);
    e.params = parse_spawner_params(kind, r);
    return e;
}

// Walks the arena exactly like UpdateObjects: from its start, each record advances by its stride
// byte; a stride >= kSpawnerEndStride ends the list.
SpawnerList parse_spawner_list(const LevelFile& level) {
    const Reader arena = section_reader(level, StateSection::Spawners);
    SpawnerList list;
    std::size_t pos = 0;
    for (;;) {
        if (pos >= arena.bytes.size()) {
            fail(level, "entity list runs past the arena (" + hex(kSpawnerArenaBytes) + " bytes) after " +
                            std::to_string(list.count) + " records without an end stride");
        }
        const u8 stride = arena.u8_at(pos);
        if (stride >= kSpawnerEndStride) break;
        const std::string where = "entity record " + std::to_string(list.count) + " at block offset " +
                                  hex(arena.base + pos) + " (arena +" + hex(pos) + ")";
        if (list.count >= kSpawnerCapacity) {
            fail(level, where + ": more than " + std::to_string(kSpawnerCapacity) + " records");
        }
        if (stride < 0x0D) {
            // The original never advances on a zero stride; below 0Dh the common header does not fit.
            fail(level, where + ": stride " + hex(stride) + " is shorter than the 0Dh-byte common header");
        }
        if (pos + stride > arena.bytes.size()) {
            fail(level, where + ": stride " + hex(stride) + " runs past the end of the arena");
        }
        const u8 kind = static_cast<u8>(arena.u8_at(pos + 1) & kSpawnerKindMask);
        if (kind >= kSpawnerKindCount) {
            fail(level, where + ": kind " + hex(arena.u8_at(pos + 1)) + " has no parameter type (kind & 7Fh >= 13)");
        }
        if (stride < kSpawnerKindStride[kind]) {
            fail(level, where + ": stride " + hex(stride) + " is shorter than kind " + std::to_string(kind) +
                            " needs (" + hex(kSpawnerKindStride[kind]) + ")");
        }
        // A stride longer than the kind's still fits the types: the extra bytes are not kept.
        list.records[list.count] = parse_spawner(arena.sub(pos, stride), kind);
        ++list.count;
        pos += stride;
    }
    return list;
}

}  // namespace

LevelStateBlock parse_level_state(const LevelFile& level) {
    if (level.state.size() != kStateBlockSize) {
        fail(level, "state block has " + std::to_string(level.state.size()) + " bytes, expected " +
                        std::to_string(kStateBlockSize));
    }
    LevelStateBlock s;
    s.tables = parse_tile_tables(level);

    LevelBlock& b = s.block;
    b.header = parse_header(level);

    const Reader fg = section_reader(level, StateSection::TileForegroundGraphic);
    for (std::size_t i = 0; i < kTileIdCount; ++i) b.tile_foreground_graphic[i] = fg.u16_at(2 * i);

    const Reader cave = section_reader(level, StateSection::CaveTriggers);
    for (std::size_t i = 0; i < kCaveTriggerCount; ++i) b.cave_triggers[i] = parse_cave_trigger(cave.sub(7 * i, 7));

    const Reader prox = section_reader(level, StateSection::ProximityTriggers);
    for (std::size_t i = 0; i < kProximityTriggerCount; ++i) {
        const Reader record = prox.sub(0x0A * i, 0x0A);
        const ProximityTrigger trigger = parse_proximity_trigger(record);
        if (trigger.map_offset != kProximityUnused) {
            // The rows a rising block leaves behind are known for this fill cursor only.
            if (record.u16_at(6) != 0xFFFF) fail(level, "proximity trigger " + std::to_string(i) + ": unknown fill cursor");
            const u8 rows = trigger.saved_rows();
            if (rows == 0 || trigger.cols == 0 || unsigned{rows} * trigger.cols > ProximityTrigger::kSavedCellCount) {
                fail(level, "proximity trigger " + std::to_string(i) + ": saved rectangle outside the supported size");
            }
        }
        b.proximity_triggers[i] = trigger;
    }

    b.spawners = parse_spawner_list(level);

    const Reader banks = section_reader(level, StateSection::SpriteBanks);
    b.sprite_banks.sprite_bank_a = banks.u16_at(0);
    b.sprite_banks.sprite_bank_b = banks.u16_at(2);

    const Reader cells = section_reader(level, StateSection::CellChanges);
    for (std::size_t i = 0; i < kCellChangeCount; ++i) b.cell_changes[i] = parse_cell_change(cells.sub(5 * i, 5));

    const Reader solid = section_reader(level, StateSection::TileSolidProps);
    for (std::size_t i = 0; i < kTileIdCount; ++i) b.tile_solid_props[i] = solid.u8_at(i);

    const Reader src = section_reader(level, StateSection::Pickups);
    for (std::size_t i = 0; i < kPickupCount; ++i) b.pickups[i] = parse_pickup(src.sub(7 * i, 7));

    const Reader terr = section_reader(level, StateSection::Platforms);
    for (std::size_t i = 0; i < kPlatformCount; ++i) {
        const Platform platform = parse_platform(terr.sub(0x0F * i, 0x0F));
        const u16 word = b.sprite_banks.pickup_or_platform_frame(platform.sprite);
        if (!platform.is_free() && (word & kSpriteFrameIndexMask) >= sprite_frame_count()) {
            fail(level, "platform " + std::to_string(i) + ": rebased frame outside the sprite sheet");
        }
        b.platforms[i] = platform;
    }

    b.boss = parse_boss(section_reader(level, StateSection::Boss));
    if (b.boss.boss_state != 0 && b.boss.boss_state != kBossInactive) fail(level, "the gorilla is not asleep at the start");
    return s;
}

}  // namespace pre2::assets
