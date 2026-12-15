// The SQZ container (docs/specification/assets.md section 2): LZSS, LZW and Huffman + run length.
#pragma once

#include <cstddef>
#include <span>
#include <string_view>
#include <vector>

#include "core/int.hpp"

namespace pre2::assets {

enum class SqzCodec { Lzss, Lzw, Huffman };

// Which codec LoadSqzFile would pick for these file bytes (by the first header bytes).
SqzCodec sqz_codec_of(std::span<const u8> file);

// Decodes one SQZ or TRK file. `name` is used in error messages only.
// The result has exactly the size declared in the header, except for the Huffman codec, where the
// original's decoder emits one extra byte after it (kept: the result is declared size + 1; the extra
// byte is never read by the game). Throws AssetError(Corrupt) on a bad stream or a size mismatch.
std::vector<u8> decode_sqz(std::span<const u8> file, std::string_view name);

// The same without the size check, for callers that can use what came out (music.hpp): the original
// uses the declared size to reserve memory only. Throws AssetError(Corrupt) on a bad stream.
struct SqzResult {
    std::vector<u8> bytes;
    std::size_t declared_size = 0;   // what bytes.size() is for an intact file
};
SqzResult decode_sqz_any_size(std::span<const u8> file, std::string_view name);

}  // namespace pre2::assets
