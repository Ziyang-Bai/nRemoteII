/* SPDX-License-Identifier: GPL-3.0-only */
/* Ndless additional permission: ../THIRD_PARTY_NOTICES.md */
#ifndef NREMOTE_SCREEN_H
#define NREMOTE_SCREEN_H

#include "nrp.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NRP_WIDTH 320u
#define NRP_HEIGHT 240u
#define NRP_PIXELS (NRP_WIDTH * NRP_HEIGHT)
#define NRP_SCREEN_HEADER 8u
#define NRP_SCREEN_PACKED 1u

/* Chunks begin with the snapshot id and the first linear pixel index. */
size_t nrp_screen_encode(uint8_t *out, size_t capacity, uint32_t id, uint32_t *offset,
                         const uint16_t *pixels, const uint16_t *previous);
/* pixels may be null for an unchanged chunk. A malformed chunk invalidates
 * the in-progress snapshot; never publish it or use it as a delta base. */
int nrp_screen_decode(const uint8_t *data, size_t size, uint32_t id, uint32_t *offset,
                      uint16_t *pixels, int have_previous);

/* Only send packed runs on request. The packed decoder accepts both formats.
 * For deltas, initialize pixels from previous and retain the unmodified
 * previous snapshot until the last chunk (scrolls can copy in either direction). */
size_t nrp_screen_encode_packed(uint8_t *out, size_t capacity, uint32_t id, uint32_t *offset,
                                const uint16_t *pixels, const uint16_t *previous);
int nrp_screen_decode_packed(const uint8_t *data, size_t size, uint32_t id, uint32_t *offset,
                             uint16_t *pixels, const uint16_t *previous);

#ifdef __cplusplus
}
#endif
#endif
