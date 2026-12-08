#include "ref_shim.h"
#include "native/audio_internal.h"
#include "native/assetfs.h"
#include <string.h>

/* The reference reads two small runs of the linked program image (irq table, character table). */
uint8_t pre2_image[0x9ff0 + 0x2400];

void ref_init_image(const uint8_t irq32[32], const uint8_t chars192[192]) {
    memset(pre2_image, 0, sizeof pre2_image);
    memcpy(pre2_image + 0x9ff0 + DS_IrqVectorTable, irq32, 32);
    memcpy(pre2_image + 0x9ff0 + 0x2301, chars192, 192);
}
RefAudio *ref_create(const char *dir, RefPcm out, void *user) { asset_set_dir(dir); return (RefAudio *)audio_create(out, user); }
void ref_destroy(RefAudio *a) { audio_destroy((Audio *)a); }
int ref_command(RefAudio *a, unsigned kind, unsigned id, uint32_t tail_offset, const uint8_t tail[16], uint64_t now_ns) {
    AudioCmd c; memset(&c, 0, sizeof c);
    c.kind = (uint16_t)kind; c.id = (uint16_t)id; c.tail_offset = tail_offset;
    if (tail) memcpy(c.tail, tail, 16);
    return audio_command((Audio *)a, &c, now_ns);
}
uint64_t ref_deadline(const RefAudio *a) { return audio_deadline((const Audio *)a); }
void ref_complete(RefAudio *a) { audio_complete((Audio *)a); }
const uint8_t *ref_data(const RefAudio *a) { return ((const Audio *)a)->data; }
const uint8_t *ref_module(const RefAudio *a) { return ((const Audio *)a)->module; }
const uint8_t *ref_sample(const RefAudio *a) { return ((const Audio *)a)->sample; }
