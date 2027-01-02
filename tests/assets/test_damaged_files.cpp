// Damaged game files: what the asset layer does with them (assets/music.hpp, assets/integrity.hpp).
//
// The first part makes its own files and needs no game data. With a game folder (argument 1) the
// real files are checked too: each is one of a known release, and a GLACE.TRK with one changed
// bit, which decodes to 43404 bytes instead of 43228, is reported and does not stop the load.
#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "assets/codec.hpp"
#include "assets/error.hpp"
#include "assets/integrity.hpp"
#include "assets/music.hpp"
#include "assets/source.hpp"
#include "assets/store.hpp"

using namespace pre2;
using namespace pre2::assets;

namespace {

int g_failures = 0;

#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            ++g_failures;                                               \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                               \
    } while (0)

// An LZSS file of literals only, whose header declares `declared` bytes.
std::vector<u8> pack(const std::vector<u8>& data, std::size_t declared) {
    std::vector<u8> f = {0xB4, 0x4C, 0xCD, 0x21, 0x9D, 0x89, 0x64, 0x6C, 0x7A, 0, 0, 0, 0, 0,
                         static_cast<u8>((declared >> 16) << 2), static_cast<u8>(declared), static_cast<u8>(declared >> 8)};
    std::size_t word = 0;
    unsigned used = 16;
    auto next_word = [&] {
        word = f.size();
        f.insert(f.end(), {0, 0});
        used = 0;
    };
    next_word();
    // The decoder reads the next word as soon as the 16th bit of the current one is taken.
    auto bit = [&](unsigned b) {
        f[word + used / 8] = static_cast<u8>(f[word + used / 8] | (b << (used % 8)));
        if (++used == 16) next_word();
    };
    for (const u8 b : data) {
        bit(1);
        f.push_back(b);
    }
    bit(0);   // the end code
    bit(0);
    f.push_back(0xFF);
    bit(0);
    return f;
}

template <typename F>
bool throws_corrupt(F f) {
    try {
        f();
    } catch (const AssetError& e) {
        return e.kind() == AssetError::Kind::Corrupt;
    }
    return false;
}

void test_codec_and_music() {
    const std::vector<u8> module = silent_module();
    CHECK(is_playable_module(module));

    const std::vector<u8> good = pack(module, module.size());
    CHECK(decode_sqz(good, "X.TRK") == module);
    CHECK(decode_music(good, "X.TRK").condition == MusicCondition::Intact);
    CHECK(decode_music(good, "X.TRK").module == module);

    // Another size than declared: an error in general, playable music.
    const std::vector<u8> other_size = pack(module, module.size() - 176);
    CHECK(throws_corrupt([&] { decode_sqz(other_size, "X.SQZ"); }));
    CHECK(decode_music(other_size, "X.TRK").condition == MusicCondition::Altered);
    CHECK(decode_music(other_size, "X.TRK").module == module);

    // No end code, no stream, no file: silent.
    for (const std::size_t n : {good.size() / 2, std::size_t{17}, std::size_t{3}, std::size_t{0}}) {
        const std::vector<u8> cut(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(n));
        CHECK(throws_corrupt([&] { decode_sqz_any_size(cut, "X.TRK"); }));
        const MusicFile m = decode_music(cut, "X.TRK");
        CHECK(m.condition == MusicCondition::Unusable);
        CHECK(m.module == module);
    }

    // Decodes as declared but is no module the player can follow.
    auto broken = [&](std::size_t at, u8 value) {
        std::vector<u8> m = module;
        m[at] = value;
        return m;
    };
    CHECK(!is_playable_module(broken(0x3B6, 0)));     // no orders
    CHECK(!is_playable_module(broken(0x3B6, 129)));   // more orders than the table has
    CHECK(!is_playable_module(broken(0x3B8, 255)));   // the original's pattern count wraps to 0
    CHECK(is_playable_module(broken(0x3B8, 61)));     // the last pattern that ends within 64 KiB
    CHECK(!is_playable_module(broken(0x3B8, 62)));
    CHECK(is_playable_module(broken(0x3B9, 255)));    // an order that is not played
    const std::vector<u8> no_orders = broken(0x3B6, 0);
    CHECK(decode_music(pack(no_orders, no_orders.size()), "X.TRK").condition == MusicCondition::Unusable);
}

const FileReport* find(const std::vector<FileReport>& reports, std::string_view name) {
    for (const FileReport& r : reports)
        if (r.name == name) return &r;
    return nullptr;
}

void set_boss_state(LevelFile& level, u8 state) { level.state[state_section_info(StateSection::Boss).offset + 7] = state; }

LevelFile level_for_record_tests() {
    LevelFile level;
    level.state.resize(kStateBlockSize);
    level.state[state_section_info(StateSection::Spawners).offset] = 0xFF;
    const auto& proximity = state_section_info(StateSection::ProximityTriggers);
    for (std::size_t i = 0; i < proximity.count; ++i) {
        const auto start = proximity.offset + i * proximity.element_size;
        level.state[start] = level.state[start + 1] = 0xFF;
        level.state[start + 6] = level.state[start + 7] = 0xFF;
    }
    const auto& platforms = state_section_info(StateSection::Platforms);
    for (std::size_t i = 0; i < platforms.count; ++i) {
        const auto frame = platforms.offset + i * platforms.element_size + 4;
        level.state[frame] = level.state[frame + 1] = 0xFF;
    }
    return level;
}

void test_contact_tables() {
    LevelFile level = level_for_record_tests();
    constexpr std::size_t tile = 0xFF;
    auto& side = level.state[state_section_info(StateSection::SideTileClass).offset + tile];
    auto& ground = level.state[state_section_info(StateSection::GroundType).offset + tile];
    auto& flags = level.state[state_section_info(StateSection::TileFlags).offset + tile];
    side = kSideContactCount - 1;
    ground = kGroundContactCount - 1;
    flags = kCeilingContactCount - 1;
    const LevelStateBlock decoded = parse_level_state(level);
    CHECK(decoded.tables.side_tile_class_table[tile] == side);
    CHECK(decoded.tables.ground_type_table[tile] == ground);
    CHECK(decoded.tables.tile_flags_table[tile] == flags);

    for (u8* field : {&side, &ground, &flags}) {
        ++*field;
        CHECK(throws_corrupt([&] { parse_level_state(level); }));
        --*field;
    }
    flags |= kTileFlagDip;
    CHECK(throws_corrupt([&] { parse_level_state(level); }));
}

void test_platform_and_trigger_records() {
    LevelFile level = level_for_record_tests();
    const auto proximity = state_section_info(StateSection::ProximityTriggers).offset;
    level.state[proximity] = level.state[proximity + 1] = 0;
    auto& cols = level.state[proximity + 2];
    auto& rows = level.state[proximity + 3];
    auto& steps = level.state[proximity + 8];
    cols = 16;
    rows = 15;
    steps = 1;
    CHECK(parse_level_state(level).block.proximity_triggers[0].saved_rows() == 16);
    ++steps;
    CHECK(throws_corrupt([&] { parse_level_state(level); }));
    steps = 241;
    CHECK(throws_corrupt([&] { parse_level_state(level); }));
    steps = 1;
    cols = 0;
    CHECK(throws_corrupt([&] { parse_level_state(level); }));
    cols = 16;
    set_boss_state(level, 3);
    CHECK(throws_corrupt([&] { parse_level_state(level); }));
    set_boss_state(level, 0);
    auto& fill_cursor = level.state[proximity + 6];
    --fill_cursor;
    CHECK(throws_corrupt([&] { parse_level_state(level); }));
    ++fill_cursor;

    const auto bank = state_section_info(StateSection::SpriteBanks).offset;
    const auto frame = state_section_info(StateSection::Platforms).offset + 4;
    level.state[bank] = 0x55;
    const auto set_frame = [&](u16 word) {
        level.state[frame] = lo8(word);
        level.state[frame + 1] = hi8(word);
    };
    const auto first_missing = static_cast<u16>(0x8000 + sprite_frame_count() + 0x55 - kLevelSpriteBankA);
    set_frame(first_missing - 1);
    CHECK(parse_level_state(level).block.platforms[0].sprite == first_missing - 1);
    set_frame(first_missing);
    CHECK(throws_corrupt([&] { parse_level_state(level); }));
    set_frame(kPlatformFree);
    CHECK(parse_level_state(level).block.platforms[0].is_free());
}

void test_reports() {
    MemorySource src;
    CHECK(check_game_files(src).size() == kGameFiles.size());
    const std::vector<u8> module = silent_module();
    src.add("glace.trk", pack(module, module.size() + 1));
    src.add("KOOL.TRK", {1, 2, 3});
    src.add("MINES.TRK", pack(module, module.size()));
    src.add("UNION.SQZ", pack(module, module.size() + 1));
    src.add("FRONT.SQZ", pack(module, module.size()));
    const std::vector<FileReport> r = check_game_files(src);
    CHECK(r.size() == kGameFiles.size());
    auto finding = [&](std::string_view name) { return find(r, name) ? find(r, name)->finding : FileFinding::Unreadable; };
    CHECK(finding("GLACE.TRK") == FileFinding::DamagedMusic);
    CHECK(finding("KOOL.TRK") == FileFinding::DamagedMusic);
    CHECK(finding("MINES.TRK") == FileFinding::Unknown);
    CHECK(finding("UNION.SQZ") == FileFinding::Damaged);
    CHECK(finding("FRONT.SQZ") == FileFinding::Unknown);
    CHECK(finding("LEVEL1.SQZ") == FileFinding::Missing);
}

void test_game_files(const std::string& folder) {
    const FolderSource files(folder);
    for (const FileReport& r : check_game_files(files)) {
        ++g_failures;
        std::printf("FAIL %s: %s\n", r.name.c_str(), r.detail.c_str());
    }
    MemorySource src;
    for (const char* name : kGameFiles) src.add(name, files.read(name));
    std::vector<u8> glace = files.read("GLACE.TRK");
    const std::size_t intact = decode_sqz(glace, "GLACE.TRK").size();
    CHECK(intact == 43228);
    glace[4046] ^= 0x20;
    CHECK(decode_sqz_any_size(glace, "GLACE.TRK").bytes.size() == 43404);
    src.add("GLACE.TRK", glace);
    const std::vector<FileReport> r = check_game_files(src);
    CHECK(r.size() == 1 && r[0].name == "GLACE.TRK" && r[0].finding == FileFinding::DamagedMusic);
    const AssetStore store(src);
    CHECK(store.music_for_slot(4) != nullptr && store.music_for_slot(4)->bytes.size() == 43404);

    // Damage that leaves the decoded size as it is, in a picture: only the checksum sees it.
    std::vector<u8> back = files.read("BACK0.SQZ");
    const std::size_t size = decode_sqz(back, "BACK0.SQZ").size();
    bool found = false;
    for (std::size_t i = 100; i < back.size() && !found; ++i) {
        back[i] ^= 0x01;
        try {
            found = decode_sqz(back, "BACK0.SQZ").size() == size;
        } catch (const AssetError&) {
        }
        if (!found) back[i] ^= 0x01;
    }
    CHECK(found);
    src.add("BACK0.SQZ", back);
    const std::vector<FileReport> r2 = check_game_files(src);
    CHECK(r2.size() == 2 && r2[0].name == "BACK0.SQZ" && r2[0].finding == FileFinding::Unknown);
}

}  // namespace

int main(int argc, char** argv) {
    test_codec_and_music();
    test_reports();
    test_contact_tables();
    test_platform_and_trigger_records();
    const bool data = argc > 1 && *argv[1] != '\0';
    if (data) test_game_files(argv[1]);
    std::printf("damaged files: %s%s\n", g_failures ? "FAILED" : "ok", data ? "" : " (no game data: synthetic files only)");
    return g_failures ? 1 : 0;
}
