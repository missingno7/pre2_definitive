#include "assets/integrity.hpp"

#include <cstddef>
#include <span>
#include <string_view>

#include "assets/codec.hpp"
#include "assets/error.hpp"
#include "assets/music.hpp"

namespace pre2::assets {

namespace {

struct KnownFile {
    std::string_view name;
    std::size_t size;
    u64 hash;   // FNV-1a
};
constexpr KnownFile kKnownFiles[] = {
#include "assets/known_files.inc"
};

u64 fnv1a(std::span<const u8> d) {
    u64 h = 0xCBF29CE484222325ULL;
    for (const u8 b : d) h = (h ^ b) * 0x100000001B3ULL;
    return h;
}

enum class Match { Same, SameSize, None };

Match match_known(std::string_view name, std::span<const u8> file) {
    const u64 hash = fnv1a(file);
    Match m = Match::None;
    for (const KnownFile& k : kKnownFiles) {
        if (k.name != name || k.size != file.size()) continue;
        if (k.hash == hash) return Match::Same;
        m = Match::SameSize;
    }
    return m;
}

bool is_music(std::string_view name) { return name.size() > 4 && name.substr(name.size() - 4) == ".TRK"; }

}  // namespace

std::vector<FileReport> check_game_files(const AssetSource& source) {
    std::vector<FileReport> reports;
    for (const char* name : kGameFiles) {
        auto report = [&](FileFinding f, std::string detail) { reports.push_back({name, f, std::move(detail)}); };
        if (!source.exists(name)) {
            report(FileFinding::Missing, "missing");
            continue;
        }
        std::vector<u8> file;
        try {
            file = source.read(name);
        } catch (const AssetError&) {
            report(FileFinding::Unreadable, "cannot be read");
            continue;
        }
        const Match match = match_known(name, file);
        if (match == Match::Same) continue;
        const std::string contents = match == Match::SameSize ? " (its size is right, its contents are not)" : "";
        if (is_music(name)) {
            const MusicCondition c = decode_music(file, name).condition;
            if (c == MusicCondition::Altered) {
                report(FileFinding::DamagedMusic, "damaged" + contents + "; this music may sound wrong");
                continue;
            }
            if (c == MusicCondition::Unusable) {
                report(FileFinding::DamagedMusic, "damaged" + contents + "; this music is silent");
                continue;
            }
        } else {
            try {
                decode_sqz(file, name);
            } catch (const AssetError&) {
                report(FileFinding::Damaged, "damaged" + contents);
                continue;
            }
        }
        report(FileFinding::Unknown, match == Match::SameSize
                                         ? "has the size of the original file but other contents; it may be damaged"
                                         : "is not the file of a release this program knows; it may be damaged");
    }
    return reports;
}

}  // namespace pre2::assets
