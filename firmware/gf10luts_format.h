/*
 * GF10LUTS.BIN v1 binary format header
 * Shared contract between PC M0 tools and GF10 ARM Thumb-2 M2/M3/M4/M5 firmware.
 */
#ifndef GF10LUTS_FORMAT_H
#define GF10LUTS_FORMAT_H

#include <stdint.h>

#define GF10LUTS_MAGIC_0        'G'
#define GF10LUTS_MAGIC_1        'F'
#define GF10LUTS_MAGIC_2        '1'
#define GF10LUTS_MAGIC_3        'L'
#define GF10LUTS_MAGIC_U32      0x4C314647u /* "GF1L" little-endian */

#define GF10LUTS_VERSION        1u
#define GF10LUTS_HEADER_SIZE    32u
#define GF10LUTS_ENTRY_SIZE     2960u       /* 0x0B90, 16-byte aligned */
#define GF10LUTS_MAX_ENTRIES    64u
#define GF10LUTS_NAME_SIZE      24u         /* up to 23 printable ASCII + NUL */
#define GF10LUTS_TABLE_BYTES    2916u       /* 729 * 4 bytes */
#define GF10LUTS_HW_WORDS       731u        /* 729 table words + 2 sig words */

/* Entry flags bitmask */
#define GF10LUTS_FLAG_CLIP      (1u << 0)   /* 0 = delta (default), 1 = clip */
#define GF10LUTS_FLAG_VLOG_LIFT (1u << 1)   /* 0 = standard BT.601, 1 = V-Log lift */
#define GF10LUTS_FLAG_HIGH_BIT  (1u << 2)   /* 1 = converted from .cube source */

#ifdef __cplusplus
extern "C" {
#endif

typedef struct __attribute__((packed)) gf10luts_header {
    uint8_t  magic[4];      /* 0x00: "GF1L" */
    uint16_t version;       /* 0x04: 1 */
    uint16_t header_size;   /* 0x06: 32 */
    uint16_t entry_size;    /* 0x08: 2960 (0x0B90) */
    uint16_t count;         /* 0x0A: 1..64 */
    uint32_t total_size;    /* 0x0C: 32 + count * 2960 */
    uint32_t payload_crc32; /* 0x10: IEEE 802.3 CRC32 over [0x20 .. total_size) */
    uint32_t header_crc32;  /* 0x14: IEEE 802.3 CRC32 over [0x00 .. 0x14) */
    uint32_t flags;         /* 0x18: 0 in v1 */
    uint32_t reserved;      /* 0x1C: 0 in v1 */
} gf10luts_header_t;

typedef struct __attribute__((packed)) gf10luts_entry {
    char     name[GF10LUTS_NAME_SIZE];          /* 0x000: ASCII display name, NUL-terminated */
    uint8_t  flags;                             /* 0x018: GF10LUTS_FLAG_* */
    uint8_t  strength_pct;                      /* 0x019: 0..100 */
    uint8_t  src_cube_size;                     /* 0x01A: 2..65 (or 0 if raw/builtin) */
    uint8_t  reserved0;                         /* 0x01B: 0 */
    uint32_t entry_crc32;                       /* 0x01C: CRC32 over [+0x020 .. +0xB8C) (2924 B) */
    uint8_t  packed_table[GF10LUTS_TABLE_BYTES];/* 0x020: 729 x 2 x u16 hardware 3D LUT */
    uint32_t sig0;                              /* 0xB84: hardware signature word 0 */
    uint32_t sig1;                              /* 0xB88: hardware signature word 1 */
    uint32_t reserved1;                         /* 0xB8C: 0 (pad to 0xB90) */
} gf10luts_entry_t;

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(gf10luts_header_t) == GF10LUTS_HEADER_SIZE, "header size mismatch");
_Static_assert(sizeof(gf10luts_entry_t)  == GF10LUTS_ENTRY_SIZE,  "entry size mismatch");
#endif

#ifdef __cplusplus
}
#endif

#endif /* GF10LUTS_FORMAT_H */
