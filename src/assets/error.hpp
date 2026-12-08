// Errors raised by the asset layer (missing, unreadable or corrupt game files).
#pragma once

#include <stdexcept>
#include <string>

namespace pre2::assets {

class AssetError : public std::runtime_error {
public:
    enum class Kind { Missing, Unreadable, Corrupt };

    AssetError(Kind kind, std::string file, const std::string& what)
        : std::runtime_error(file + ": " + what), kind_(kind), file_(std::move(file)) {}

    Kind kind() const { return kind_; }
    const std::string& file() const { return file_; }

private:
    Kind kind_;
    std::string file_;
};

}  // namespace pre2::assets
