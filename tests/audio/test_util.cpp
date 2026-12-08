#include "test_util.hpp"

extern "C" {
#include "sqz.h"
}

namespace audio_test {

std::vector<u8> decode_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        std::printf("cannot read %s\n", path.c_str());
        std::exit(2);
    }
    const std::vector<u8> packed{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
    u8* out = nullptr;
    std::size_t n = 0;
    if (sqz_decode(packed.data(), packed.size(), &out, &n)) {
        std::printf("sqz failed %s\n", path.c_str());
        std::exit(2);
    }
    std::vector<u8> v(out, out + n);
    std::free(out);
    return v;
}

void load_game_audio(const std::string& dir, GameAudio& g) {
    g.bank = decode_file(dir + "/SAMPLE.SQZ");
    g.assets.sample_bank = g.bank;
    for (std::size_t i = 0; i < kSongSlots; ++i) {
        if (!kSongFiles[i]) continue;
        g.songs[i] = decode_file(dir + "/" + kSongFiles[i]);
        g.assets.songs[i].decoded = g.songs[i];
    }
}

}  // namespace audio_test
