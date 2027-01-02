#include "trace.hpp"

#include <cstdarg>
#include <cstring>
#include <stdexcept>

#include "assets/pictures.hpp"
#include "labels.hpp"

namespace pre2::headless {

u64 fnv(const void* p, std::size_t n, u64 h) {
    const u8* b = static_cast<const u8*>(p);
    for (std::size_t i = 0; i < n; ++i) {
        h ^= b[i];
        h *= 1099511628211ull;
    }
    return h;
}

namespace {

const char* const kCore[] = {"CurrentLevel", "ExpertMode", "DemoPlayback", "SpritePassCounter", "RandomSeed",
                             "WindRandA", "WindRandB", "WindRandC", "WindRandWord", "SlowTickCount", nullptr};
const char* const kInput[] = {"InputLeft", "InputRight", "InputUp", "InputDown", "InputFire", "InputLook",
                              "LastScanCode", "InputLogCursor", nullptr};
const char* const kPlayer[] = {"PlayerX", "PlayerY", "PlayerFrameWord", "PlayerVelX", "MotionShift", "PlayerFacing",
                               "CurrentAnimId", "*PlayerAnimPtr", "PlayerVelY", "SubAnimKey", "PlayerHurtTimer", nullptr};
const char* const kProg[] = {"Lives", "Energy", "ScoreHigh", "ScoreLow", "ExtraLifeBlocks", "BonusLetterMask",
                             "SpecialItemMask", "PlayerWeaponType", "PlayerAttackPower", "AltMomentumStep",
                             "CheckpointX", "CheckpointY", "ItemTotal", "SecretCellTotal", "SecretCellsRevealed",
                             "LevelItemTotal", "LevelItemsCollected", nullptr};
const char* const kCam[] = {"CameraCol", "CameraRow", "PrevCameraCol", "PrevCameraRow", "ColumnRing", "RowRing",
                            "VisibleTileFlags", "MixedTileCount", "GridDirtyFlag", "ScrollAnimCounter",
                            "AnimVisibleFlag", "*AnimRemapPtr", "*VScrollDirtyStepPtr", "CameraBandTopRow",
                            "LevelStartX", "LevelStartY", "CameraRightLimitCol", "LevelFlags", "MapRows",
                            "*ScriptPointer", "ScriptFrameCounter", nullptr};
const char* const kMisc[] = {"BridgeDipTile", "*PopupRingHead", "WanderStepX", "WanderStepY", "FollowerOverlapMode",
                             "*LastSpawnedChild", "LandingFlag", "LandingDepth", "EffectOriginX", "EffectOriginY",
                             "EffectFrame", "LastEffectTick", "*LastDebrisSlot", "ScriptFrameFlags",
                             "PlayerBoxSpawnIndex", "SpriteBankA", "SpriteBankB", "CeilingPushPtr", nullptr};

const char* audio_kind(AudioCommandKind k) {
    static const char* const n[] = {"?", "SFX", "SONG_BEGIN", "SONG_END", "OUTPUT_START", "OUTPUT_TOGGLE", "DEVICE", "OUTPUT_READY"};
    const unsigned v = static_cast<unsigned>(k);
    return v < 8 ? n[v] : "?";
}

const Label& need(const char* name) {
    const Label* l = find_label(name);
    if (!l) throw std::runtime_error(std::string("DATA label ") + name + " not found");
    return *l;
}

}  // namespace

// ---- symbolic pointers (TRACE.md "Pointers") -------------------------------------------------

std::string TraceWriter::sym(u16 p) const {
    char out[96];
    if (p == 0xFFFF) return "none";
    if (p >= kEntityArena && p < kEntityArena + kSpawnerArenaBytes) {
        u16 a = kEntityArena;
        for (int i = 0;; ++i) {
            const u8 stride = d_->r8(a);
            if (stride >= 0x32 || stride == 0) break;
            if (p >= a && p < a + stride) {
                if (p == a) std::snprintf(out, sizeof out, "E%d", i);
                else std::snprintf(out, sizeof out, "E%d+%X", i, static_cast<unsigned>(p - a));
                return out;
            }
            a = static_cast<u16>(a + stride);
            if (a >= kEntityArena + kSpawnerArenaBytes) break;
        }
        std::snprintf(out, sizeof out, "EntityArena+%X", static_cast<unsigned>(p - kEntityArena));
        return out;
    }
    struct Arr {
        const char* name;
        u16 base, size, count;
    };
    const Arr arrays[] = {
        {"S", kRenderSlots, 0x12, 116}, {"Src", kEffectSources, 7, 70}, {"Cell", kSecretCells, 5, 80},
        {"Terr", kTerrain, 0x0F, 16},   {"Cave", kCaveTriggers, 7, 20}, {"Prox", kProxTriggers, 0x0A, 15},
        {"L5P", label_off("L5Projectile"), 0x0B, 5}, {"Dot", label_off("DebrisRecord"), 6, 20}, {"Ffly", kFlies, 8, 20},
    };
    for (const Arr& a : arrays) {
        const u32 end = static_cast<u32>(a.base) + static_cast<u32>(a.size) * a.count;
        if (p >= a.base && p < end) {
            const unsigned i = (p - a.base) / a.size, f = (p - a.base) % a.size;
            if (f) std::snprintf(out, sizeof out, "%s%u+%X", a.name, i, f);
            else std::snprintf(out, sizeof out, "%s%u", a.name, i);
            return out;
        }
    }
    const Label* best = nullptr;
    for (const Label& l : labels_by_offset()) {
        if (l.off > p) break;
        best = &l;
    }
    if (!best || p == 0) {
        std::snprintf(out, sizeof out, "%X", static_cast<unsigned>(p));
        return out;
    }
    if (best->off == p) return best->name;
    std::snprintf(out, sizeof out, "%s+%X", best->name, static_cast<unsigned>(p - best->off));
    return out;
}

// A 320x200 picture as its file stores it: four planes of 40-byte rows, bit 7 leftmost.
void put_planes(const assets::IndexedImage& picture, std::array<u8, kMapBytes>& bytes) {
    for (std::size_t at = 0; at < assets::kPlanarPictureBytes; ++at) {
        const int plane = static_cast<int>(at / 8000), x = static_cast<int>(at % 40) * 8, y = static_cast<int>(at % 8000 / 40);
        u8 v = 0;
        for (int b = 0; b < 8; ++b) v = static_cast<u8>(v << 1 | (picture.at(x + b, y) >> plane & 1));
        bytes[at] = v;
    }
}

// ---- line assembly -------------------------------------------------------------------------

void TraceWriter::line_begin(const char* section, int index) {
    char b[64];
    if (index >= 0) std::snprintf(b, sizeof b, "%s#%d", section, index);
    else std::snprintf(b, sizeof b, "%s", section);
    body_ = b;
}

void TraceWriter::addf(const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    const int k = std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (k > 0) body_.append(buf, static_cast<std::size_t>(k) < sizeof buf ? static_cast<std::size_t>(k) : sizeof buf - 1);
}

void TraceWriter::line_end() {
    group_hash_ = fnv(body_.data(), body_.size(), group_hash_);
    group_hash_ = fnv("\n", 1, group_hash_);
    if (printing_) std::fprintf(f_, "%c %s %s\n", tag_, key_.c_str(), body_.c_str());
}

void TraceWriter::f8(const char* n, u8 v) { addf(" %s=%02X", n, v); }
void TraceWriter::f16(const char* n, u16 v) { addf(" %s=%04X", n, v); }
void TraceWriter::fptr(const char* n, u16 v) { addf(" %s=%s", n, sym(v).c_str()); }
void TraceWriter::fhex(const char* n, u16 off, unsigned count) {
    addf(" %s=", n);
    for (unsigned i = 0; i < count; ++i) addf("%02X", d_->r8(static_cast<u16>(off + i)));
}

void TraceWriter::flabel(const char* spec) {
    const bool pointer = spec[0] == '*';
    const Label& l = need(pointer ? spec + 1 : spec);
    if (pointer) {
        fptr(l.name, d_->r16(l.off));
        return;
    }
    switch (l.width) {
    case 1: f8(l.name, d_->r8(l.off)); break;
    case 2: f16(l.name, d_->r16(l.off)); break;
    default: addf(" %s=%04X%04X", l.name, d_->r16(static_cast<u16>(l.off + 2)), d_->r16(l.off)); break;
    }
}

void TraceWriter::frange(u16 a, u16 b, const std::vector<std::string>& pointers) {
    const std::vector<Label>& labels = labels_by_offset();
    u16 p = a;
    const Label* cur = nullptr;
    while (p < b) {
        const Label* l = nullptr;
        for (const Label& x : labels)
            if (x.off == p) {
                l = &x;
                break;
            }
        if (l) {
            cur = l;
            int w = l->width ? l->width : 1;
            u16 next = b;
            for (const Label& x : labels)
                if (x.off > p) {
                    next = x.off;
                    break;
                }
            if (next > b) next = b;
            if (w > next - p) w = next - p;
            bool is_ptr = false;
            for (const std::string& q : pointers) is_ptr |= q == l->name;
            if (is_ptr && w == 2) fptr(l->name, d_->r16(p));
            else if (w == 1) f8(l->name, d_->r8(p));
            else if (w == 2) f16(l->name, d_->r16(p));
            else {
                addf(" %s=", l->name);
                for (int k = w - 1; k >= 0; --k) addf("%02X", d_->r8(static_cast<u16>(p + k)));
            }
            p = static_cast<u16>(p + w);
        } else {
            if (cur) addf(" %s+%X=%02X", cur->name, static_cast<unsigned>(p - cur->off), d_->r8(p));
            else addf(" b%X=%02X", static_cast<unsigned>(p - a), d_->r8(p));
            ++p;
        }
    }
}

// ---- groups ---------------------------------------------------------------------------------

void TraceWriter::grp_slots() {
    for (int i = 0; i < 116; ++i) {
        const u16 r = static_cast<u16>(kRenderSlots + 0x12 * i);
        auto at = [&](int k) { return static_cast<u16>(r + k); };
        if (d_->r16(at(4)) == 0xFFFF) continue;
        line_begin("slot", i);
        f16("x", d_->r16(r));
        f16("y", d_->r16(at(2)));
        f16("f", d_->r16(at(4)));
        f8("bl", d_->r8(at(0x11)));
        if (i == 1) {
        } else if (i >= 2 && i <= 5) {
            f16("vx", d_->r16(at(6)));
            f8("kind", d_->r8(at(8)));
            fhex("b9", at(9), 3);
            fptr("script", d_->r16(at(0x0C)));
            f16("vy", d_->r16(at(0x0E)));
            f8("b10", d_->r8(at(0x10)));
        } else if (i >= 11 && i <= 22) {
            fptr("owner", d_->r16(at(6)));
            f16("vx", d_->r16(at(8)));
            f16("vy", d_->r16(at(0x0A)));
            fptr("script", d_->r16(at(0x0C)));
            f8("state", d_->r8(at(0x0E)));
            f8("hp", d_->r8(at(0x0F)));
            f8("cnt", d_->r8(at(0x10)));
        } else if ((i >= 23 && i <= 54) || (i >= 75 && i <= 90)) {
            f16("vx", d_->r16(at(6)));
            f8("b8", d_->r8(at(8)));
            fptr("link", d_->r16(at(9)));
            f8("bB", d_->r8(at(0x0B)));
            f16("life", d_->r16(at(0x0C)));
            f16("vy", d_->r16(at(0x0E)));
            f8("b10", d_->r8(at(0x10)));
        } else if (i >= 55 && i <= 74) {
            fhex("b6", at(6), 3);
            fptr("link", d_->r16(at(9)));
            fhex("bB", at(0x0B), 6);
        } else {
            fhex("raw", at(6), 11);
        }
        line_end();
    }
}

void TraceWriter::grp_dots() {
    if (!in_->dots_valid) return;
    for (int i = 0; i < 20; ++i) {
        const RopeDot& c = in_->dots[static_cast<std::size_t>(i)];
        if (c.x == kRopeDotFree) continue;
        line_begin("dot", i);
        f16("x", as_unsigned(c.x));
        f16("y", as_unsigned(c.y));
        f8("angle", c.angle);
        f8("dist", as_unsigned(c.distance));
        line_end();
    }
}

void TraceWriter::grp_ffly() {
    for (int i = 0; i < 20; ++i) {
        const u16 r = static_cast<u16>(kFlies + 8 * i);
        if (d_->r16(r) == 0x55AA) continue;
        line_begin("ffly", i);
        f16("x", d_->r16(r));
        f16("y", d_->r16(static_cast<u16>(r + 2)));
        f8("vx", d_->r8(static_cast<u16>(r + 4)));
        f8("vy", d_->r8(static_cast<u16>(r + 5)));
        f8("timer", d_->r8(static_cast<u16>(r + 6)));
        f8("flee", d_->r8(static_cast<u16>(r + 7)));
        line_end();
    }
}

void TraceWriter::grp_l5p() {
    const u16 base = label_off("L5Projectile");
    for (int i = 0; i < 5; ++i) {
        const u16 r = static_cast<u16>(base + 0x0B * i);
        if (d_->r16(static_cast<u16>(r + 4)) == 0xFFFF) continue;
        line_begin("l5p", i);
        f16("x", d_->r16(r));
        f16("y", d_->r16(static_cast<u16>(r + 2)));
        f16("f", d_->r16(static_cast<u16>(r + 4)));
        f16("vy", d_->r16(static_cast<u16>(r + 6)));
        f16("drift", d_->r16(static_cast<u16>(r + 8)));
        f8("step", d_->r8(static_cast<u16>(r + 0x0A)));
        line_end();
    }
}

void TraceWriter::grp_ents() {
    u16 a = kEntityArena;
    int i = 0;
    for (;;) {
        const u8 stride = d_->r8(a);
        if (stride >= 0x32 || stride < 0x0D || a + stride > kEntityArena + kSpawnerArenaBytes) break;
        auto at = [&](int k) { return static_cast<u16>(a + k); };
        line_begin("ent", i);
        f8("stride", stride);
        f8("kind", d_->r8(at(1)));
        f16("sprite", d_->r16(at(2)));
        f8("flags", d_->r8(at(4)));
        f8("hp", d_->r8(at(5)));
        f8("period", d_->r8(at(6)));
        f8("timer", d_->r8(at(7)));
        f8("score", d_->r8(at(8)));
        fhex("pos", at(9), 4);
        fhex("params", at(0x0D), static_cast<unsigned>(stride - 0x0D));
        line_end();
        a = static_cast<u16>(a + stride);
        ++i;
    }
    line_begin("ents", -1);
    addf(" count=%d", i);
    f8("end", d_->r8(a));
    line_end();
}

void TraceWriter::grp_terr() {
    for (int i = 0; i < 16; ++i) {
        const u16 r = static_cast<u16>(kTerrain + 0x0F * i);
        if (d_->r16(static_cast<u16>(r + 4)) == 0xFFFF) continue;
        line_begin("terr", i);
        f16("x", d_->r16(r));
        f16("y", d_->r16(static_cast<u16>(r + 2)));
        f16("sprite", d_->r16(static_cast<u16>(r + 4)));
        f8("flags", d_->r8(static_cast<u16>(r + 6)));
        fhex("b7", static_cast<u16>(r + 7), 8);
        line_end();
    }
}

void TraceWriter::grp_cave() {
    line_begin("cave", -1);
    fhex("raw", kCaveTriggers, 20 * 7);
    line_end();
}

void TraceWriter::grp_prox() {
    for (int i = 0; i < 15; ++i) {
        const u16 r = static_cast<u16>(kProxTriggers + 0x0A * i);
        if (d_->r16(r) == 0xFFFF) continue;
        line_begin("prox", i);
        f16("cell", d_->r16(r));
        f8("cols", d_->r8(static_cast<u16>(r + 2)));
        f8("rows", d_->r8(static_cast<u16>(r + 3)));
        f16("state", d_->r16(static_cast<u16>(r + 4)));
        f16("cursor", d_->r16(static_cast<u16>(r + 6)));
        f8("steps", d_->r8(static_cast<u16>(r + 8)));
        f8("b9", d_->r8(static_cast<u16>(r + 9)));
        line_end();
    }
}

void TraceWriter::grp_cells() {
    for (int i = 0; i < 80; ++i) {
        const u16 r = static_cast<u16>(kSecretCells + 5 * i);
        if (d_->r16(static_cast<u16>(r + 3)) == 0xFFFF) continue;
        line_begin("cell", i);
        f8("camo", d_->r8(r));
        f8("saved", d_->r8(static_cast<u16>(r + 1)));
        f8("timer", d_->r8(static_cast<u16>(r + 2)));
        f16("cell", d_->r16(static_cast<u16>(r + 3)));
        line_end();
    }
}

void TraceWriter::grp_srcs() {
    for (int i = 0; i < 70; ++i) {
        const u16 r = static_cast<u16>(kEffectSources + 7 * i);
        if (d_->r16(static_cast<u16>(r + 4)) == 0xFFFF) continue;
        line_begin("src", i);
        f16("x", d_->r16(r));
        f16("y", d_->r16(static_cast<u16>(r + 2)));
        f16("f", d_->r16(static_cast<u16>(r + 4)));
        f8("sway", d_->r8(static_cast<u16>(r + 6)));
        line_end();
    }
}

void TraceWriter::grp_boss() {
    line_begin("boss", -1);
    frange(label_off("BossMinX"), 0x9203, {});
    line_end();
    line_begin("bossws", -1);
    frange(label_off("BossStateTimer"), 0xA427, {"BossAnimCursor", "BossAnimPtr"});
    line_end();
}

void TraceWriter::grp_l5() {
    line_begin("l5", -1);
    frange(label_off("Level5HitRecoil"), 0xA32E, {});
    line_end();
}

void TraceWriter::grp_l9() {
    line_begin("l9", -1);
    fptr("Level9ScheduleCursor", d_->r16(label_off("Level9ScheduleCursor")));
    frange(label_off("Level9RepeatsLeft"), 0xA51B, {"Level9ScriptPtr", "Level9ScheduleCursor"});
    line_end();
}

// ---- the record ----------------------------------------------------------------------------

void TraceWriter::record(char tag, const std::string& key, const TraceInput& in, bool nested, bool full) {
    in_ = &in;
    d_ = in.ds;
    tag_ = tag;
    key_ = key;
    printing_ = true;
    auto simple = [&](const char* name, const char* const* fields) {
        line_begin(name, -1);
        for (; *fields; ++fields) flabel(*fields);
        line_end();
    };
    line_begin("core", -1);
    for (const char* const* p = kCore; *p; ++p) flabel(*p);
    addf(" SlowTickCount@begin=%04X", in.slow_begin);
    line_end();
    line_begin("input", -1);
    addf(" keys=");
    bool any = false;
    for (int c = 1; c < 128; ++c)
        if (in.held[static_cast<std::size_t>(c)]) {
            addf("%s%02X", any ? "," : "", c);
            any = true;
        }
    if (!any) addf("-");
    for (const char* const* p = kInput; *p; ++p) flabel(*p);
    line_end();
    simple("player", kPlayer);
    if (!nested) {
        line_begin("life", -1);
        frange(label_off("FineScroll"), 0x6C0C, {});
        line_end();
        line_begin("prog", -1);
        for (const char* const* p = kProg; *p; ++p) flabel(*p);
        addf(" ItemTallyCounts=");
        bool anyc = false;
        const u16 tally = label_off("ItemTallyCounts");
        for (unsigned i = 0; i < 0x71; ++i) {
            const u8 c = d_->r8(static_cast<u16>(tally + i));
            if (c) {
                addf("%s%02X:%02X", anyc ? "," : "", i, c);
                anyc = true;
            }
        }
        if (!anyc) addf("-");
        line_end();
    }
    simple("cam", kCam);
    if (!nested) simple("misc", kMisc);
    line_begin("audio", -1);
    const std::vector<AudioCommand>& audio = *in.audio;
    addf(" n=%d", static_cast<int>(audio.size()));
    for (const AudioCommand& a : audio) {
        addf(" %s:%04X", audio_kind(a.kind), a.id);
        if (a.source.kind != AudioSourceKind::None) {
            std::string s = a.source.kind == AudioSourceKind::Player ? std::string("player")
                                                                     : sym(a.source.slot == 0xFF ? u16{0} : static_cast<u16>(kRenderSlots + 0x12 * a.source.slot));
            addf("@%s%s,%04X,%04X", s.c_str(), a.source.screen_space ? "/screen" : "",
                 static_cast<u16>(i16(a.source.origin.x)), static_cast<u16>(i16(a.source.origin.y)));
        }
    }
    line_end();
    const bool groups_full = full && !nested;
    using Fn = void (TraceWriter::*)();
    struct G {
        const char* name;
        Fn fn;
    };
    const G groups[] = {{"slots", &TraceWriter::grp_slots}, {"dots", &TraceWriter::grp_dots}, {"ffly", &TraceWriter::grp_ffly},
                        {"l5p", &TraceWriter::grp_l5p},     {"ents", &TraceWriter::grp_ents}, {"terr", &TraceWriter::grp_terr},
                        {"cave", &TraceWriter::grp_cave},   {"prox", &TraceWriter::grp_prox}, {"cells", &TraceWriter::grp_cells},
                        {"srcs", &TraceWriter::grp_srcs},   {"boss", &TraceWriter::grp_boss}, {"l5", &TraceWriter::grp_l5},
                        {"l9", &TraceWriter::grp_l9}};
    u64 h[std::size(groups)];
    for (std::size_t g = 0; g < std::size(groups); ++g) {
        printing_ = groups_full;
        group_hash_ = kFnv0;
        (this->*groups[g].fn)();
        h[g] = group_hash_;
    }
    printing_ = true;
    line_begin("hash", -1);
    for (std::size_t g = 0; g < std::size(groups); ++g)
        addf(" %s=%016llX", groups[g].name, static_cast<unsigned long long>(h[g]));
    const u16 flakes = label_off("FlakeTable");
    const u64 hf = fnv(d_->b.data() + flakes, 0x200, kFnv0);
    std::array<u8, kMapBytes> map = in.st->level.map;
    if (in.picture_over_map) put_planes(*in.picture_over_map, map);
    const u64 hm = fnv(map.data(), static_cast<std::size_t>(in.st->level.map_rows) * 256u, kFnv0);
    addf(" flakes=%016llX map=%016llX", static_cast<unsigned long long>(hf), static_cast<unsigned long long>(hm));
    std::fprintf(f_, "%c %s %s\n", tag_, key_.c_str(), body_.c_str());
}

}  // namespace pre2::headless
