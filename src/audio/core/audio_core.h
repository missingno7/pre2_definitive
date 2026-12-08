/* Faithful Prehistorik 2 tracker and mixer core (C11).
 *
 * Reused from pre2_recon commit 314aa21537ec5cef08722405405d7ef663025fdd
 * (native/audio_internal.h, native/audio.c), with every dependency on reconstruction
 * internals removed: no pre2_sym.h, no AudioCmd, no assetfs/sqz, no linked program image, no
 * timestamps, no callbacks. The core owns every byte of playback state. Callers (audio/engine.cpp)
 * hand it decoded bytes and read blocks back.
 *
 * Compatibility arena: `data` is laid out like the audio portion of the original DATA segment,
 * deliberately. A typed four-voice struct cannot represent the original's wrong-index ChannelEnd
 * store or mixing past byte 167 into the next buffer (audit sections 4 and 6 of the
 * reconstruction). The 16-bit accessors preserve wraps and unsigned XLAT reads. Far sample
 * segments are paragraphs relative to our module image, not DOS addresses.
 */
#ifndef PRE2_AUDIO_CORE_H
#define PRE2_AUDIO_CORE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AC_BLOCK_BYTES 168u
#define AC_SONG_SLOTS 18u
#define AC_SFX_COUNT 11u
#define AC_TAIL_BYTES 16u

typedef struct AcSongInput {
    const uint8_t *decoded; size_t decoded_n;   /* SQZ-decoded .TRK (the MOD), NULL when absent */
    const uint8_t *packed; size_t packed_n;     /* the file as stored (decoder workspace), may be NULL */
} AcSongInput;

typedef struct AudioCore AudioCore;

/* Creation fails (NULL) when the bank does not fit the 64 KiB converted allocation. */
AudioCore *ac_create(const uint8_t *bank, size_t bank_n, const AcSongInput songs[AC_SONG_SLOTS]);
void ac_destroy(AudioCore *a);

/* The commands of the reconstruction's semantic interface. Return 0, or 1 when rejected. */
void ac_device(AudioCore *a, unsigned music, const uint8_t *tail_or_null);
void ac_sfx(AudioCore *a, uint16_t id);
void ac_song_begin(AudioCore *a);
int  ac_song_end(AudioCore *a, unsigned slot, const uint8_t *tail_or_null);
void ac_output_ready(AudioCore *a, unsigned ready);
void ac_output_toggle(AudioCore *a, unsigned enabled);
/* StartSbBlock: copies the block to publish now (the current play buffer) to `out` and arms the
 * block chain; returns 0 (nothing published) without a device. */
int ac_output_start(AudioCore *a, uint8_t out[AC_BLOCK_BYTES]);
/* A block boundary: swap buffers, publish (copy to `out`), tick the tracker, mix. Returns 0 when
 * the chain is not armed or is gated off (the chain then stops: ac_armed() becomes 0). */
int ac_complete(AudioCore *a, uint8_t out[AC_BLOCK_BYTES]);
int ac_armed(const AudioCore *a);

/* Read-only views of the private arenas, for verification tools. */
#define AC_DATA_BYTES 65536u
#define AC_MODULE_BYTES 0x50000u
#define AC_SAMPLE_BYTES 65536u
const uint8_t *ac_debug_data(const AudioCore *a);
const uint8_t *ac_debug_module(const AudioCore *a);
const uint8_t *ac_debug_sample(const AudioCore *a);

/* Reference constants (audio_reference.c). */
extern const uint8_t ac_ref_irq_table[32];
extern const uint8_t ac_ref_char_table[0xC0];
extern const uint8_t ac_ref_song_tail[AC_SONG_SLOTS][AC_TAIL_BYTES];
extern const uint16_t ac_ref_periods[35];
extern const uint16_t ac_ref_steps[37];
extern const uint16_t ac_ref_sfx_lengths[AC_SFX_COUNT];

#ifdef __cplusplus
}
#endif

#endif
