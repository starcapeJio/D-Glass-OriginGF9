/* SPDX-License-Identifier: MIT
 * D-Glass OriginGF9 | independent, allocation-free C99 shelf components.
 * Pixel words retain the byte order of the resource on little-endian targets.
 */
#ifndef DG_SHELF_H
#define DG_SHELF_H
#include <stdint.h>
#include <stddef.h>

typedef struct {
    const uint8_t *palette, *next;
    size_t available;
    uint32_t value;
    unsigned pending;
} dg_reader;

static inline uint32_t dg_le32(const uint8_t *b) {
    return b[0] | (uint32_t)b[1]<<8 | (uint32_t)b[2]<<16 | (uint32_t)b[3]<<24;
}

/* The caller verifies the file envelope and keeps the payload alive. */
static inline int dg_init(dg_reader *r, const uint8_t *data, size_t size) {
    if (!r || !data || size < 256) return 0;
    *r = (dg_reader){data, data+256, size-256, 0, 0};
    return 1;
}

/* Decode into a staging buffer. On failure discard the incomplete frame. */
static inline int dg_pixels(dg_reader *r, uint32_t *dst, size_t length) {
    if (!r || !dst) return 0;
    for (size_t i=0; i<length; ++i) {
        if (r->pending == 0) {
            if (!r->available) return 0;
            unsigned token = *r->next++;
            --r->available;
            unsigned run = 1 + token / 64;
            if (run == 4) {
                if (!r->available) return 0;
                run = *r->next++;
                --r->available;
                if (!run) return 0;
            }
            r->value = dg_le32(r->palette + 4*(token % 64));
            r->pending = run;
        }
        dst[i] = r->value;
        --r->pending;
    }
    return 1;
}

/* Position within the filtered list, not an absolute film ID.
 * A negative result means no canister at this location. */
static inline int dg_position(unsigned total, unsigned current, int offset) {
    if (total > 65 || current >= total || offset < -2 || offset > 2) return -1;
    if (total == 1 && offset) return -1;
    if (total < 4 && (offset == -2 || offset == 2)) return -1;
    return ((int)current + (int)total + offset) % (int)total;
}
#endif
