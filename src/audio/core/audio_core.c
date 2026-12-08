/* Reused from pre2_recon commit 314aa21537ec5cef08722405405d7ef663025fdd, native/audio.c.
 * Changes: no AudioCmd, no timestamps or output callback (blocks are returned to the caller, the
 * runtime owns the clock), no linked program image (see audio_reference.c), assets as byte
 * buffers. Command semantics and the zero/stale double-buffer pipeline are untouched.
 *
 * Command-driven block pipeline. The runtime owns when completions are delivered; this core
 * owns every byte of playback state. */
#include "audio/core/audio_core_private.h"
#include <stdlib.h>
#include <string.h>

AudioCore *ac_create(const uint8_t *bank, size_t bank_n, const AcSongInput songs[AC_SONG_SLOTS]) {
    Audio *a = calloc(1, sizeof *a);
    if (!a) return NULL;
    if (ac_assets_load(a, bank, bank_n, songs)) { ac_destroy(a); return NULL; }
    SET_DW(DS_PlayBuffer,0x10c9); SET_DW(DS_MixBuffer,0x1171);
    SET_DW(DS_SfxPlayPos,0xffff);
    SET_DB(DS_SongSpeed,1); SET_DB(DS_SongTickCount,1);
    for (unsigned i=0;i<35;i++) SET_DW(DS_PeriodTable+i*2,ac_ref_periods[i]);
    for (unsigned i=0;i<37;i++) SET_DW(DS_StepTable+i*2,ac_ref_steps[i]);
    for (unsigned i=0;i<16;i++) SET_DW(DS_EffectJumpTable+i*2,CS_IgnoreEffect);
    SET_DW(DS_EffectJumpTable+20,CS_EffectVolumeSlide);
    SET_DW(DS_EffectJumpTable+22,CS_EffectPositionJump);
    SET_DW(DS_EffectJumpTable+24,CS_EffectSetVolume);
    SET_DW(DS_EffectJumpTable+26,CS_EffectPatternBreak);
    SET_DW(DS_EffectJumpTable+30,CS_EffectSetSpeed);
    for (unsigned v=0;v<=64;v++) for (unsigned s=0;s<64;s++)
        SET_DB(DS_VolumeTable+v*64+s,v*s/64);
    /* BOULA's B80 jumps beyond the 128-byte order table into the initial IRQ vector table.
     * Preserve those adjacent bytes for the unchecked order read. */
    memcpy(a->data+DS_IrqVectorTable,ac_ref_irq_table,sizeof ac_ref_irq_table);
    /* Quirk: an inclusive-end read can yield a raw byte >=64. At volume 64, XLAT reads past the
     * LUT into the initial character table / protection text. Keep those immutable neighbour
     * bytes too; they are not clampable silence. */
    memcpy(a->data+DS_CharTable,ac_ref_char_table,sizeof ac_ref_char_table);
    uint16_t start=0;
    for (unsigned i=0;i<AC_SFX_COUNT;i++) {
        SET_DW(DS_SfxStart+i*4,start); SET_DW(DS_SfxLength+i*4,ac_ref_sfx_lengths[i]);
        start=(uint16_t)(start+ac_ref_sfx_lengths[i]);
    }
    return a;
}

void ac_destroy(AudioCore *a) { if (a) { ac_assets_free(a); free(a); } }

void ac_device(AudioCore *a, unsigned music, const uint8_t *tail) {
    a->device=1; a->enabled=1; a->music=music!=0;
    /* SAMPLE's converted allocation padding: the bank converted as-is already holds it; an
     * explicit tail replaces the sixteen bytes after the last effect. */
    if (tail) {
        uint16_t off=0;
        for (unsigned i=0;i<AC_SFX_COUNT;i++) off=(uint16_t)(off+ac_ref_sfx_lengths[i]);
        if ((size_t)off+AC_TAIL_BYTES<=sizeof a->sample) memcpy(a->sample+off,tail,AC_TAIL_BYTES);
    }
}

void ac_sfx(AudioCore *a, uint16_t id) {
    if (a->device) {
        uint16_t i=(uint16_t)(id<<2);
        SET_DW(DS_SfxPlayPos,DW((uint16_t)(DS_SfxStart+i)));
        SET_DW(DS_SfxBytesLeft,DW((uint16_t)(DS_SfxLength+i)));
    }
}

void ac_song_begin(AudioCore *a) { a->ready=0; }

int ac_song_end(AudioCore *a, unsigned slot, const uint8_t *tail) {
    if (slot>=AC_SONG_SLOTS || !a->songs[slot].raw) return 1;
    ac_assets_song(a,slot,tail);
    return 0;
}

void ac_output_ready(AudioCore *a, unsigned ready) { a->ready=ready!=0; }
void ac_output_toggle(AudioCore *a, unsigned enabled) { a->enabled=enabled!=0; }

int ac_output_start(AudioCore *a, uint8_t out[AC_BLOCK_BYTES]) {
    if (!a->device) return 0;
    a->armed=1;
    memcpy(out,a->data+DW(DS_PlayBuffer),AC_BLOCK_BYTES);
    return 1;
}

int ac_complete(AudioCore *a, uint8_t out[AC_BLOCK_BYTES]) {
    if (!a->armed) return 0;
    a->armed=0;
    if (!a->device || !a->ready || !a->enabled) return 0;
    uint16_t play=DW(DS_PlayBuffer);
    SET_DW(DS_PlayBuffer,DW(DS_MixBuffer)); SET_DW(DS_MixBuffer,play);
    /* The prepared block is published (copied out) before the other buffer is touched: mixing
     * can overrun into it. Initial zeros and stale buffers after a restart are intentional
     * (reconstruction audit section 6). */
    memcpy(out,a->data+DW(DS_PlayBuffer),AC_BLOCK_BYTES);
    a->armed=1;
    if (a->music) ac_tracker(a);
    ac_mix(a);
    return 1;
}
int ac_armed(const AudioCore *a) { return a->armed != 0; }
const uint8_t *ac_debug_data(const AudioCore *a) { return a->data; }
const uint8_t *ac_debug_module(const AudioCore *a) { return a->module; }
const uint8_t *ac_debug_sample(const AudioCore *a) { return a->sample; }
