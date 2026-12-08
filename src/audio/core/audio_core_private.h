/* Private to the C core: the compatibility arena and its accessors. Not included by C++. */
#ifndef PRE2_AUDIO_CORE_PRIVATE_H
#define PRE2_AUDIO_CORE_PRIVATE_H
#include "audio/core/audio_core.h"

typedef struct AcAsset { uint8_t *raw, *packed; size_t n, packed_n; } AcAsset;

struct AudioCore {
    uint8_t data[65536], module[0x50000], sample[65536];
    AcAsset bank, songs[AC_SONG_SLOTS];
    unsigned enabled, ready, device, music, armed;
};

/* DATA offsets of the original (MODULE1). */
#define DS_ModuleSegment 0x0B5Eu
#define DS_MixChannelOffset 0x0B62u
#define DS_EffectJumpTable 0x0B64u
#define DS_SongSpeed 0x0B84u
#define DS_SongTickCount 0x0B85u
#define DS_SongOrderPos 0x0B86u
#define DS_SongRow 0x0B88u
#define DS_ChannelPos 0x0B8Au
#define DS_ChannelEnd 0x0B92u
#define DS_ChannelInstrument 0x0B9Au
#define DS_ChannelEffect 0x0BA2u
#define DS_ChannelStep 0x0BAAu
#define DS_ChannelNote 0x0BB2u
#define DS_ChannelVolume 0x0BBAu
#define DS_ChannelVolumeSlide 0x0BC2u
#define DS_ChannelPhase 0x0BCAu
#define DS_InstrumentTable 0x0BD2u
#define DS_InstrumentVolume 0x0BD4u
#define DS_InstrumentLoopStart 0x0BD6u
#define DS_InstrumentLoopLength 0x0BD8u
#define DS_InstrumentSampleOffset 0x0BDAu
#define DS_InstrumentSampleSegment 0x0BDCu
#define DS_SongLength 0x0DC2u
#define DS_PatternCount 0x0DC3u
#define DS_InstrumentCount 0x0DC4u
#define DS_PatternDataOffset 0x0DC5u
#define DS_OrderTable 0x0DC7u
#define DS_IrqVectorTable 0x0E47u
#define DS_PeriodTable 0x0E75u
#define DS_StepTable 0x0EBBu
#define DS_SfxPlayPos 0x1004u
#define DS_SfxBytesLeft 0x1006u
#define DS_SfxStart 0x1009u
#define DS_SfxLength 0x100Bu
#define DS_MixSavedVolumeRow 0x10B9u
#define DS_PlayBuffer 0x10C1u
#define DS_MixBuffer 0x10C5u
#define DS_VolumeTable 0x12C1u
#define DS_CharTable 0x2301u   /* start of the 0xC0 program-image bytes past the volume table */

/* Code offsets stored in the effect jump table (only their identity matters). */
#define CS_IgnoreEffect 0x2390u
#define CS_EffectVolumeSlide 0x2391u
#define CS_EffectPositionJump 0x23AAu
#define CS_EffectSetVolume 0x23B6u
#define CS_EffectPatternBreak 0x23C4u
#define CS_EffectSetSpeed 0x23CFu

typedef AudioCore Audio;

static inline uint8_t ab(const Audio *a, uint16_t off) { return a->data[off]; }
static inline uint16_t aw(const Audio *a, uint16_t off) {
    return (uint16_t)(ab(a,off) | ab(a,(uint16_t)(off+1)) << 8);
}
static inline void asw(Audio *a, uint16_t off, uint16_t v) {
    a->data[off]=(uint8_t)v; a->data[(uint16_t)(off+1)]=(uint8_t)(v>>8);
}
/* The module backing covers all 256 unchecked pattern indices plus a wrapped 64 KiB row
 * offset; beyond the owned loader window it starts at zero (the bounded boot arena). */
static inline uint8_t am8(const Audio *a, uint16_t seg, uint16_t off) {
    size_t p=(size_t)seg*16+off;
    return p < sizeof a->module ? a->module[p] : 0;
}
static inline uint16_t am16(const Audio *a, uint16_t seg, uint16_t off) {
    return (uint16_t)(am8(a,seg,off) | am8(a,seg,(uint16_t)(off+1)) << 8);
}
static inline void amset(Audio *a, uint16_t seg, uint16_t off, uint8_t v) {
    size_t p=(size_t)seg*16+off;
    if (p < sizeof a->module) a->module[p]=v;
}
static inline void amset16(Audio *a, uint16_t seg, uint16_t off, uint16_t v) {
    amset(a,seg,off,(uint8_t)v); amset(a,seg,(uint16_t)(off+1),(uint8_t)(v>>8));
}
#define DB(o) ab(a,(uint16_t)(o))
#define DW(o) aw(a,(uint16_t)(o))
#define SET_DB(o,v) (a->data[(uint16_t)(o)]=(uint8_t)(v))
#define SET_DW(o,v) asw(a,(uint16_t)(o),(uint16_t)(v))
#define rd8(s,o) am8(a,(s),(o))
#define rd16(s,o) am16(a,(s),(o))
#define wr8(s,o,v) amset(a,(s),(o),(v))
#define wr16(s,o,v) amset16(a,(s),(o),(v))

void ac_tracker(AudioCore *a);
void ac_mix(AudioCore *a);
int ac_assets_load(AudioCore *a, const uint8_t *bank, size_t bank_n, const AcSongInput songs[AC_SONG_SLOTS]);
void ac_assets_free(AudioCore *a);
void ac_assets_song(AudioCore *a, unsigned slot, const uint8_t *tail_or_null);

#endif
