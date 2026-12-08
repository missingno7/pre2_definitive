// AssetSource: where the user-supplied game files come from. Deliberately minimal so that a ZIP
// archive or an Android asset manager can be added later without touching the decoders.
#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "core/int.hpp"

namespace pre2::assets {

class AssetSource {
public:
    virtual ~AssetSource() = default;

    // Reads the whole file `name` (for example "LEVEL1.SQZ"; names are case-insensitive).
    // Throws AssetError(Missing) when there is no such file, AssetError(Unreadable) on I/O failure.
    virtual std::vector<u8> read(std::string_view name) const = 0;

    virtual bool exists(std::string_view name) const = 0;
};

// A folder holding the original files; names are matched case-insensitively (ASCII).
class FolderSource final : public AssetSource {
public:
    explicit FolderSource(std::filesystem::path folder);

    std::vector<u8> read(std::string_view name) const override;
    bool exists(std::string_view name) const override;

    const std::filesystem::path& folder() const { return folder_; }

private:
    std::filesystem::path folder_;
    std::unordered_map<std::string, std::filesystem::path> files_;   // lower-case name -> path
};

// A source over files already in memory (tests, replacement assets, future archive readers).
class MemorySource final : public AssetSource {
public:
    void add(std::string_view name, std::vector<u8> bytes);

    std::vector<u8> read(std::string_view name) const override;
    bool exists(std::string_view name) const override;

private:
    std::unordered_map<std::string, std::vector<u8>> files_;   // lower-case name -> bytes
};

}  // namespace pre2::assets
