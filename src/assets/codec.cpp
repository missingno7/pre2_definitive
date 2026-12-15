#include "assets/codec.hpp"

#include <cstdlib>
#include <string>
#include <utility>

#include "assets/error.hpp"
#include "assets/sqz.h"

namespace pre2::assets {

SqzCodec sqz_codec_of(std::span<const u8> f) {
    if (f.size() >= 2 && f[0] == 0xB4 && f[1] == 0x4C) return SqzCodec::Lzss;
    if (f.size() >= 2 && f[1] == 0x10) return SqzCodec::Lzw;
    return SqzCodec::Huffman;
}

namespace {

// Declared decoded size from the header (assets.md section 2); LZSS: (b14 >> 2) << 16 | b16 << 8 | b15.
std::size_t declared_size(std::span<const u8> f, SqzCodec codec) {
    switch (codec) {
        case SqzCodec::Lzss:
            return static_cast<std::size_t>((f[14] >> 2) << 16 | f[16] << 8 | f[15]);
        case SqzCodec::Lzw:
            return static_cast<std::size_t>(f[0] << 16 | f[3] << 8 | f[2]);
        case SqzCodec::Huffman:
            return static_cast<std::size_t>((f[0] | f[1] << 8) << 16 | (f[2] | f[3] << 8)) + 1;
    }
    return 0;
}

}  // namespace

SqzResult decode_sqz_any_size(std::span<const u8> file, std::string_view name) {
    const std::string n(name);
    if (file.size() < 17) throw AssetError(AssetError::Kind::Corrupt, n, "file too short for an SQZ header");
    const SqzCodec codec = sqz_codec_of(file);
    uint8_t* out = nullptr;
    std::size_t out_n = 0;
    if (sqz_decode(file.data(), file.size(), &out, &out_n) != 0) {
        throw AssetError(AssetError::Kind::Corrupt, n, "SQZ stream does not decode");
    }
    SqzResult result{std::vector<u8>(out, out + out_n), declared_size(file, codec)};
    sqz_free(out);
    return result;
}

std::vector<u8> decode_sqz(std::span<const u8> file, std::string_view name) {
    SqzResult r = decode_sqz_any_size(file, name);
    if (r.bytes.size() != r.declared_size) {
        throw AssetError(AssetError::Kind::Corrupt, std::string(name),
                         "decoded size " + std::to_string(r.bytes.size()) + " differs from the declared " +
                             std::to_string(r.declared_size));
    }
    return std::move(r.bytes);
}

}  // namespace pre2::assets
