// The semantic trace writer (verification/TRACE.md; port of verification/ref_dump.c over the
// reconstructed DATA image).
#pragma once

#include <array>
#include <cstdio>
#include <string>
#include <vector>

#include "core/int.hpp"
#include "ds_image.hpp"
#include "game/output.hpp"

namespace pre2::headless {

// The traces' start value (ref.h REF_FNV0): the standard offset basis, 14695981039346656037,
// without its last digit (TRACE.md, "Hashes").
inline constexpr u64 kFnv0 = 1469598103934665603ull;
u64 fnv(const void* p, std::size_t n, u64 h);

struct TraceInput {
    const DsImage* ds = nullptr;
    const GameState* st = nullptr;
    std::array<u8, 128> held{};        // the scheduled key set of the tick
    u16 slow_begin = 0;                 // SlowTickCount@begin
    bool dots_valid = false;            // a chain-dot snapshot was taken this tick
    std::array<RopeDot, kRopeDotCount> dots{};
    const std::vector<AudioCommand>* audio = nullptr;
    const assets::IndexedImage* picture_over_map = nullptr;   // the game-over screen decodes its picture there
};

class TraceWriter {
public:
    explicit TraceWriter(std::FILE* f) : f_(f) {}
    // One T/P/N record. `full`: print the group lines; `nested`: the N record section set.
    void record(char tag, const std::string& key, const TraceInput& in, bool nested, bool full);

private:
    void line_begin(const char* section, int index);
    void addf(const char* fmt, ...);
    void line_end();
    void f8(const char* n, u8 v);
    void f16(const char* n, u16 v);
    void fptr(const char* n, u16 v);
    void fhex(const char* n, u16 off, unsigned count);
    void flabel(const char* spec);
    void frange(u16 a, u16 b, const std::vector<std::string>& pointers);
    std::string sym(u16 p) const;

    void grp_slots();
    void grp_dots();
    void grp_ffly();
    void grp_l5p();
    void grp_ents();
    void grp_terr();
    void grp_cave();
    void grp_prox();
    void grp_cells();
    void grp_srcs();
    void grp_boss();
    void grp_l5();
    void grp_l9();

    std::FILE* f_;
    const TraceInput* in_ = nullptr;
    const DsImage* d_ = nullptr;
    char tag_ = 'T';
    std::string key_;
    bool printing_ = true;
    u64 group_hash_ = kFnv0;
    std::string body_;
};

}  // namespace pre2::headless
