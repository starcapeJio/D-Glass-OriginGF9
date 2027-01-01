#pragma once
#include "m4_shared.h"

typedef struct {
    u16 off;     /* byte offset into 2-bit packed alpha blob */
    u8  w;       /* tight bounding box width */
    u8  h;       /* tight bounding box height */
    int8_t xoff; /* horizontal bearing from pen x */
    int8_t yoff; /* vertical offset from top of line box */
    u8  adv;     /* horizontal pen advance */
    u8  pad;
} zp_glyph_t;

/* Packed glyph metrics: two aligned halves for CJK, one word for ASCII. */
typedef struct { u16 cp, lo, hi; } zp_cjk_glyph_t;
typedef char check_cjk_index[sizeof(zp_cjk_glyph_t)==6?1:-1];

typedef struct {
    u8  line_h;
    u8  ascent;
    u16 cjk_count;
    const u32 *glyphs;
    const u8 *data;
    const zp_cjk_glyph_t *cjk_glyphs;
    const u8 *cjk_data;
} zp_font_t;

