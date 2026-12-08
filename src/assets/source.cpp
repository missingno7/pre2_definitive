#include "assets/source.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>

#include "assets/error.hpp"

namespace pre2::assets {

namespace {

std::string lower(std::string_view s) {
    std::string r(s);
    for (char& c : r) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return r;
}

}  // namespace

FolderSource::FolderSource(std::filesystem::path folder) : folder_(std::move(folder)) {
    std::error_code ec;
    for (std::filesystem::directory_iterator it(folder_, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code fec;
        if (!it->is_regular_file(fec)) continue;
        files_.emplace(lower(it->path().filename().string()), it->path());
    }
    if (ec) {
        throw AssetError(AssetError::Kind::Unreadable, folder_.string(), "cannot list the game folder");
    }
}

bool FolderSource::exists(std::string_view name) const { return files_.count(lower(name)) != 0; }

std::vector<u8> FolderSource::read(std::string_view name) const {
    const auto it = files_.find(lower(name));
    if (it == files_.end()) {
        throw AssetError(AssetError::Kind::Missing, std::string(name), "file not found in " + folder_.string());
    }
    std::ifstream in(it->second, std::ios::binary);
    if (!in) throw AssetError(AssetError::Kind::Unreadable, std::string(name), "cannot open the file");
    std::vector<u8> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.bad()) throw AssetError(AssetError::Kind::Unreadable, std::string(name), "read error");
    return bytes;
}

void MemorySource::add(std::string_view name, std::vector<u8> bytes) {
    files_[lower(name)] = std::move(bytes);
}

bool MemorySource::exists(std::string_view name) const { return files_.count(lower(name)) != 0; }

std::vector<u8> MemorySource::read(std::string_view name) const {
    const auto it = files_.find(lower(name));
    if (it == files_.end()) {
        throw AssetError(AssetError::Kind::Missing, std::string(name), "file not found");
    }
    return it->second;
}

}  // namespace pre2::assets
