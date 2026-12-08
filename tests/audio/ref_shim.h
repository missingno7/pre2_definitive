/* Thin C interface to the reconstruction's own audio engine (pre2_recon native/audio*.c compiled
 * unmodified), for the parity tests. Test-only. */
#ifndef PRE2_TEST_REF_SHIM_H
#define PRE2_TEST_REF_SHIM_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct RefAudio RefAudio;
typedef void (*RefPcm)(void *user, uint64_t start_ns, const uint8_t *pcm);

/* Fills the linked-image bytes the reference reads (pre2_image); call once before ref_create. */
void ref_init_image(const uint8_t irq32[32], const uint8_t chars192[192]);
/* Loads SAMPLE.SQZ and the TRK files from `dir` the reference's way. NULL on failure. */
RefAudio *ref_create(const char *dir, RefPcm out, void *user);
void ref_destroy(RefAudio *a);
/* kind/id as AudioCmdKind; tail_offset 0 = no tail. Returns the reference's status (0 ok). */
int ref_command(RefAudio *a, unsigned kind, unsigned id, uint32_t tail_offset, const uint8_t tail[16], uint64_t now_ns);
uint64_t ref_deadline(const RefAudio *a);   /* UINT64_MAX when no block is pending */
void ref_complete(RefAudio *a);
const uint8_t *ref_data(const RefAudio *a);    /* 65536 */
const uint8_t *ref_module(const RefAudio *a);  /* 0x50000 */
const uint8_t *ref_sample(const RefAudio *a);  /* 65536 */
#ifdef __cplusplus
}
#endif
#endif
