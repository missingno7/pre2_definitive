/* Pure SQZ decoder (see sqz.c for provenance). C interface; the C++ wrapper is codec.hpp. */
#ifndef PRE2_ASSETS_SQZ_H
#define PRE2_ASSETS_SQZ_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Decodes one SQZ/TRK file. Returns 0 and a malloc'd buffer (free with sqz_free), or nonzero. */
int sqz_decode(const uint8_t *in, size_t n, uint8_t **out, size_t *out_n);
void sqz_free(uint8_t *p);
#ifdef __cplusplus
}
#endif
#endif
