/*
 * ZPITT Real-Time YCbCr 3D LUT Synthesis Engine (lut_synth.c).
 *
 * Synthesizes 729-node 6-bit YCbCr hardware LUTs directly in RAM (double-buffered ping-pong
 * slots at 0x00862000 and 0x00863000) in < 0.3 ms on Cortex-A7, supporting:
 *   1. Dual LUT Mix (primary LUT + secondary LUT, 0..100% blend)
 *   2. Real-Time LUT Strength (0..100% linear blend against Identity LUT)
 *   3. In-Camera Film Recipe Micro-Tuning:
 *        - Fade (0..10): smooth matte lifted black floor (preserves highlights)
 *        - Saturation (-5..+5): chroma gain around neutral (32, 32)
 *        - Warmth / Temp (-5..+5): midtone-weighted BT.601 amber/blue shift
 *        - Tint (-5..+5): midtone-weighted BT.601 green/magenta shift
 *
 * When all parameters are neutral (strength=100%, mix=0%, fade/sat/temp/tint=0),
 * sets g_lut_override_va = 0 so gf10_lut_hook uses the unmodified GF10LUTS.BIN entry directly.
 */
#include "m4_shared.h"

volatile u32 g_lut_override_va = 0u;
static u32 s_synth_slot = 0u;

static const u8 GRP_ORDER[8] = { 0u, 4u, 1u, 2u, 5u, 6u, 3u, 7u };

void zpitt_cfg_defaults(zpitt_cfg_t *cfg)
{
    if (!cfg) {
        return;
    }
    p_memset(cfg, 0, sizeof(*cfg));
    cfg->magic        = M4_MAGIC_ZPT1;
    cfg->version      = 2u;
    cfg->strength_pct = 100u;
    cfg->mix_idx      = 0u;
    cfg->mix_pct      = 0u;
    cfg->fade         = 0;
    cfg->sat          = 0;
    cfg->temp         = 0;
    cfg->tint         = 0;
    cfg->ui_opacity   = 0u; /* Clear (45% alpha) by default */
    cfg->mini_mode    = 0u;
    cfg->fav_only     = 0u;
    cfg->fav_lo       = 0u;
    cfg->fav_hi       = 0u;
}

int zpitt_fav_get(const zpitt_cfg_t *cfg, u32 idx1)
{
    if (!cfg || idx1 < 1u || idx1 > GF10LUTS_MAX_ENTRIES) {
        return 0;
    }
    u32 bit = idx1 - 1u;
    if (bit < 32u) {
        return (cfg->fav_lo >> bit) & 1u;
    }
    return (cfg->fav_hi >> (bit - 32u)) & 1u;
}

void zpitt_fav_toggle(zpitt_cfg_t *cfg, u32 idx1)
{
    if (!cfg || idx1 < 1u || idx1 > GF10LUTS_MAX_ENTRIES) {
        return;
    }
    u32 bit = idx1 - 1u;
    if (bit < 32u) {
        cfg->fav_lo ^= (1u << bit);
    } else {
        cfg->fav_hi ^= (1u << (bit - 32u));
    }
}

u32 zpitt_fav_count(const zpitt_cfg_t *cfg, u32 max_count)
{
    if (!cfg) {
        return 0u;
    }
    if (max_count > GF10LUTS_MAX_ENTRIES) {
        max_count = GF10LUTS_MAX_ENTRIES;
    }
    u32 c = 0u;
    for (u32 i = 1u; i <= max_count; i++) {
        if (zpitt_fav_get(cfg, i)) {
            c++;
        }
    }
    return c;
}

int lut_synth_is_neutral(const zpitt_cfg_t *cfg, u32 pack_count)
{
    if (!cfg) {
        return 1;
    }
    int mix_active = (cfg->mix_idx >= 1u && cfg->mix_idx <= pack_count && cfg->mix_pct > 0u);
    if (cfg->strength_pct != 100u || mix_active ||
        cfg->contrast != 0 || cfg->highlights != 0 || cfg->shadows != 0 ||
        cfg->whites != 0 || cfg->blacks != 0 ||
        cfg->fade != 0 || cfg->sat != 0 || cfg->temp != 0 || cfg->tint != 0) {
        return 0;
    }
    return 1;
}

void lut_synth_clear(void)
{
    g_lut_override_va = 0u;
    p_dmb();
}

static inline s32 clamp_i32(s32 v, s32 lo, s32 hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static const u32 *pack_table_ptr(u32 idx1)
{
    const gf10luts_entry_t *ent =
        (const gf10luts_entry_t *)(M4_PACK_BUF_VA + GF10LUTS_HEADER_SIZE + (idx1 - 1u) * GF10LUTS_ENTRY_SIZE);
    return (const u32 *)ent->packed_table;
}

void lut_synth_update(u32 primary_idx, const zpitt_cfg_t *cfg)
{
    if (g_ctrl.pack_ready != M4_MAGIC_RDY1 ||
        primary_idx < 1u || primary_idx > g_ctrl.pack_count ||
        lut_synth_is_neutral(cfg, g_ctrl.pack_count)) {
        g_lut_override_va = 0u;
        p_dmb();
        return;
    }

    const u32 *tbl1 = pack_table_ptr(primary_idx);
    int use_mix = (cfg->mix_idx >= 1u && cfg->mix_idx <= g_ctrl.pack_count && cfg->mix_pct > 0u);
    const u32 *tbl2 = use_mix ? pack_table_ptr(cfg->mix_idx) : tbl1;

    s32 mix_pct = (s32)cfg->mix_pct;
    s32 str_pct = (s32)cfg->strength_pct;
    s32 con     = (s32)cfg->contrast;   /* -5..+5 */
    s32 hi      = (s32)cfg->highlights; /* -5..+5 */
    s32 sh      = (s32)cfg->shadows;    /* -5..+5 */
    s32 wh      = (s32)cfg->whites;     /* -5..+5 */
    s32 bk      = (s32)cfg->blacks;     /* -5..+5 */
    int has_tone = (con || hi || sh || wh || bk);
    s32 fade    = (s32)cfg->fade;       /* 0..10 */
    s32 sat_pct = 100 + (s32)cfg->sat * 15; /* 25%..175% */
    s32 temp    = (s32)cfg->temp;       /* -5..+5 */
    s32 tint    = (s32)cfg->tint;       /* -5..+5 */
    s32 floor_q8 = fade * 282;          /* up to ~11.0/63 matte black lift */
    s32 y_span_q8 = 16128 - floor_q8;   /* 63 * 256 - floor_q8 */

    /* Write into INACTIVE ping-pong buffer so ISP core never reads partial state */
    s_synth_slot ^= 1u;
    u32 dst_va = s_synth_slot ? M4_SYNTH_BUF1_VA : M4_SYNTH_BUF0_VA;
    u32 *dst = (u32 *)dst_va;

    u32 pos = 0u;
    for (u32 d = 0u; d < 8u; d++) {
        u32 pb = (d >> 0) & 1u;
        u32 pc = (d >> 1) & 1u;
        u32 pa = (d >> 2) & 1u;
        for (u32 g = 0u; g < 8u; g++) {
            u32 want = GRP_ORDER[g];
            for (u32 i = pa; i < 9u; i += 2u) {
                s32 y0 = (i == 8u) ? 63 : (s32)(i * 8u);
                for (u32 k = pc; k < 9u; k += 2u) {
                    s32 cb0 = (k == 8u) ? 63 : (s32)(k * 8u);
                    for (u32 j = pb; j < 9u; j += 2u) {
                        u32 mask = ((i == 8u) ? 4u : 0u) | ((j == 8u) ? 2u : 0u) | ((k == 8u) ? 1u : 0u);
                        if (mask != want) {
                            continue;
                        }
                        s32 cr0 = (j == 8u) ? 63 : (s32)(j * 8u);

                        u32 w1 = tbl1[pos];
                        s32 y_q8  = (s32)(w1 & 63u) << 8;
                        s32 cr_q8 = (s32)((w1 >> 16) & 63u) << 8;
                        s32 cb_q8 = (s32)((w1 >> 22) & 63u) << 8;

                        /* Step 1: Dual LUT Mix */
                        if (use_mix) {
                            u32 w2 = tbl2[pos];
                            s32 y2_q8  = (s32)(w2 & 63u) << 8;
                            s32 cr2_q8 = (s32)((w2 >> 16) & 63u) << 8;
                            s32 cb2_q8 = (s32)((w2 >> 22) & 63u) << 8;
                            y_q8  += ((y2_q8  - y_q8)  * mix_pct) / 100;
                            cb_q8 += ((cb2_q8 - cb_q8) * mix_pct) / 100;
                            cr_q8 += ((cr2_q8 - cr_q8) * mix_pct) / 100;
                        }

                        /* Step 2: Overall LUT Strength (0..100% vs Identity) */
                        if (str_pct < 100) {
                            s32 y0_q8  = y0  << 8;
                            s32 cb0_q8 = cb0 << 8;
                            s32 cr0_q8 = cr0 << 8;
                            y_q8  = y0_q8  + ((y_q8  - y0_q8)  * str_pct) / 100;
                            cb_q8 = cb0_q8 + ((cb_q8 - cb0_q8) * str_pct) / 100;
                            cr_q8 = cr0_q8 + ((cr_q8 - cr0_q8) * str_pct) / 100;
                        }

                        /* Step 2.5: Tone Curve (Contrast / Highlights / Shadows / Whites / Blacks) */
                        if (has_tone) {
                            /* Map y_q8 [0..16128] -> t [0..1024] (16128 = 63*256; t = (y_q8*64)/1008 -> approx (y_q8*1024)/16128) */
                            s32 t = clamp_i32((y_q8 << 10) / 16128, 0, 1024);
                            s32 u = 1024 - t;
                            s32 dy = 0;
                            if (con != 0) {
                                s32 tu = (t * u) >> 10;              /* 0..256 */
                                s32 sc = (tu * (t - 512)) >> 8;      /* -192..+192 */
                                dy += (con * sc * 24) >> 4;
                            }
                            if (hi != 0 || wh != 0) {
                                s32 t2 = (t * t) >> 10;              /* 0..1024 */
                                if (hi != 0) {
                                    s32 t3 = (t2 * t) >> 10;
                                    s32 w_hi = (t3 * u) >> 10;       /* peaks 108 @ t=0.75 */
                                    dy += hi * w_hi * 4;
                                }
                                if (wh != 0) {
                                    dy += (wh * t2 * 3) >> 3;        /* peaks 384/step @ t=1.0 */
                                }
                            }
                            if (sh != 0 || bk != 0) {
                                s32 u2 = (u * u) >> 10;              /* 0..1024 */
                                if (sh != 0) {
                                    s32 u3 = (u2 * u) >> 10;
                                    s32 w_sh = (u3 * t) >> 10;       /* peaks 108 @ t=0.25 */
                                    dy += sh * w_sh * 4;
                                }
                                if (bk != 0) {
                                    dy += (bk * u2 * 3) >> 3;        /* peaks 384/step @ t=0.0 */
                                }
                            }
                            y_q8 = clamp_i32(y_q8 + dy, 0, 16128);
                        }

                        /* Step 3A: Matte Film Black Fade (0..10) */
                        if (fade > 0) {
                            y_q8 = floor_q8 + (y_q8 * y_span_q8) / 16128;
                        }

                        /* Step 3B: Saturation (-5..+5) */
                        if (sat_pct != 100) {
                            cb_q8 = 8192 + ((cb_q8 - 8192) * sat_pct) / 100;
                            cr_q8 = 8192 + ((cr_q8 - 8192) * sat_pct) / 100;
                        }

                        /* Step 3C: Warmth (Temp) & Green/Magenta (Tint), midtone-weighted */
                        if (temp != 0 || tint != 0) {
                            s32 dist = y_q8 - 8192;
                            if (dist < 0) dist = -dist;
                            s32 lw = 256 - (dist >> 6); /* 256 at midtone, 128 at pure black/white */
                            if (temp != 0) {
                                cb_q8 -= (temp * 260 * lw) >> 8;
                                cr_q8 += (temp * 170 * lw) >> 8;
                            }
                            if (tint != 0) {
                                cb_q8 += (tint * 170 * lw) >> 8;
                                cr_q8 += (tint * 220 * lw) >> 8;
                            }
                        }

                        /* Quantize back to 6-bit (0..63) and pack GF10 hardware word */
                        u32 yo  = (u32)clamp_i32((y_q8  + 128) >> 8, 0, 63);
                        u32 cbo = (u32)clamp_i32((cb_q8 + 128) >> 8, 0, 63);
                        u32 cro = (u32)clamp_i32((cr_q8 + 128) >> 8, 0, 63);
                        dst[pos] = yo | ((cro | (cbo << 6)) << 16);
                        pos++;
                    }
                }
            }
        }
    }

    /* Hardware cache-key signature words (exact GF10/NOVA format: 'L' + 24b, '3L' + 0x58xx) */
    u32 h = p_crc32((const u8 *)dst, GF10LUTS_TABLE_BYTES);
    dst[729] = (h & 0x00FFFFFFu) | ((u32)'L' << 24);
    dst[730] = (0x5800u | (h >> 24)) | (0x4C33u << 16);

    fw_dcache_clean(dst, GF10LUTS_HW_WORDS * 4u);
    p_dmb();
    g_lut_override_va = dst_va;
    p_dmb();
}
