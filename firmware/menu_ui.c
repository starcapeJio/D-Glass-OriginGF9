/* GF9 graphite display menu. The independent film shelf keeps its palette. */
#include "m4_shared.h"
#include "zpitt_font.h"

#define ABGR(r, g, b, a) \
    (((u32)(r) << 24) | ((u32)(g) << 16) | ((u32)(b) << 8) | (u32)(a))

/* Core accent & text palette */
#define AMBER ABGR(246,182,52,255)
/* Shared solid selected-row frame (all four DISP tabs). */
#define SEL_EDGE ABGR(246,182,52,255)
#define SEL_FILL ABGR(12,14,17,210)
#define COL_WHITE        ABGR(248, 247, 242, 255)
#define COL_TEXT_SUB     ABGR(226, 226, 224, 255)
#define COL_TEXT_DIM     ABGR(183, 183, 182, 255)
#define COL_SHADOW       ABGR(  0,   0,   0, 148)

/* Dynamic theme colors driven by cfg->ui_opacity (0=高透, 1=磨砂, 2=实色) */
typedef struct {
    u32 card_bg;
    u32 hdr_bg;
    u32 ftr_bg;
    u32 sub_bg;
    u32 pill_bg;
    u32 track_bg;
} zp_theme_t;

static zp_theme_t make_theme(u8 mode)
{
    const u32 a = mode==0 ? 118u : mode==1 ? 158u : 214u;
    zp_theme_t t;
    t.card_bg = ABGR(19,19,20,a);
    t.hdr_bg = ABGR(27,27,28,a+32);
    t.ftr_bg = ABGR(26,26,27,a+32);
    t.sub_bg = ABGR(35,35,36,a+16);
    t.pill_bg = ABGR(19,19,20,a+32);
    t.track_bg = ABGR(67,67,68,150);
    return t;
}

/* ---- Off-screen Band Buffer Renderer (720 x 48 @ 0x00840000) ---- */
#define BAND_COUNT (GF10_SCR_H / M4_BAND_H) /* 480 / 48 = 10 bands */


static u32 s_hash_fb;
static u32 band_hash[BAND_COUNT];
static int hashes;
int shelf_front_changed(u32 fb){return s_hash_fb!=fb;}
static u8 tags[6];

static int s_band_y0;
static int s_band_y1;

void menu_ui_reset_cache(void)
{

    hashes=0;s_hash_fb = 0u;p_memset(tags,0,6);
}

/* Straight-alpha Porter-Duff SRC_OVER compositing in ABGR u32 format */
static inline u32 blend_over(u32 dst, u32 sr, u32 sg, u32 sb, u32 sa)
{
    if (sa == 0u) return dst;
    if (sa >= 255u) return ABGR(sr, sg, sb, 255u);
    u32 da = dst & 0xFFu;
    if (da == 0u) return ABGR(sr, sg, sb, sa);

    u32 inv = 255u - sa;
    u32 oa = sa + ((da * inv + 127u) / 255u);
    if (oa == 0u) return 0u;

    u32 dr = (dst >> 24) & 0xFFu;
    u32 dg = (dst >> 16) & 0xFFu;
    u32 db = (dst >> 8)  & 0xFFu;
    u32 da_eff = oa - sa;
    u32 half = oa >> 1;

    u32 or_ = (sr * sa + dr * da_eff + half) / oa;
    u32 og  = (sg * sa + dg * da_eff + half) / oa;
    u32 ob  = (sb * sa + db * da_eff + half) / oa;
    return ABGR(or_, og, ob, oa);
}

static inline void put_px_blend(int x, int y, u32 sr, u32 sg, u32 sb, u32 sa)
{
    if (x < 0 || x >= (int)GF10_SCR_W || y < s_band_y0 || y >= s_band_y1) return;
    u32 *p = (u32 *)M4_BAND_BUF_VA + (u32)(y - s_band_y0) * GF10_SCR_W + (u32)x;
    *p = blend_over(*p, sr, sg, sb, sa);
}

static void fill_rect(int x, int y, int w, int h, u32 col)
{
    if (x < 0) { w += x; x = 0; }
    if (x + w > (int)GF10_SCR_W) w = (int)GF10_SCR_W - x;
    int y0 = y < s_band_y0 ? s_band_y0 : y;
    int y1 = (y + h) > s_band_y1 ? s_band_y1 : (y + h);
    if (w <= 0 || y1 <= y0) return;

    u32 *band = (u32 *)M4_BAND_BUF_VA;
    for (int py = y0; py < y1; py++) {
        u32 *row = band + (u32)(py - s_band_y0) * GF10_SCR_W + x;
        for (int c = 0; c < w; c++) {
            row[c] = col;
        }
    }
}

static void fill_rect_blend(int x, int y, int w, int h, u32 col)
{
    if (x < 0) { w += x; x = 0; }
    if (x + w > (int)GF10_SCR_W) w = (int)GF10_SCR_W - x;
    int y0 = y < s_band_y0 ? s_band_y0 : y;
    int y1 = (y + h) > s_band_y1 ? s_band_y1 : (y + h);
    if (w <= 0 || y1 <= y0) return;

    u32 sr = (col >> 24) & 0xFFu;
    u32 sg = (col >> 16) & 0xFFu;
    u32 sb = (col >> 8)  & 0xFFu;
    u32 sa = col & 0xFFu;
    u32 *band = (u32 *)M4_BAND_BUF_VA;
    for (int py = y0; py < y1; py++) {
        u32 *row = band + (u32)(py - s_band_y0) * GF10_SCR_W + x;
        for (int c = 0; c < w; c++) {
            row[c] = blend_over(row[c], sr, sg, sb, sa);
        }
    }
}

/* Rounded rectangle corner inset for r <= 10 */
static void blit_4bit_alpha(int x, int y, int w, int h, const u8 *blob, u32 col)
{
    if (w <= 0 || h <= 0 || y + h <= s_band_y0 || y >= s_band_y1) return;
    u32 sr = (col >> 24) & 0xFFu;
    u32 sg = (col >> 16) & 0xFFu;
    u32 sb = (col >> 8)  & 0xFFu;
    u32 fa = col & 0xFFu;

    int r0 = (s_band_y0 > y) ? (s_band_y0 - y) : 0;
    int r1 = (s_band_y1 < y + h) ? (s_band_y1 - y) : h;
    u32 *band = (u32 *)M4_BAND_BUF_VA;

    for (int r = r0; r < r1; r++) {
        int py = y + r;
        u32 *dst_row = band + (u32)(py - s_band_y0) * GF10_SCR_W;
        int idx_base = r * w;
        for (int c = 0; c < w; c++) {
            int px = x + c;
            if (px < 0 || px >= (int)GF10_SCR_W) continue;
            int idx = idx_base + c;
            u8 byte = blob[idx >> 1];
            u32 cov = (idx & 1) ? (byte & 0xFu) : ((byte >> 4) & 0xFu);
            if (cov == 0u) continue;
            u32 sa = (fa * cov + 7u) / 15u;
            dst_row[px] = blend_over(dst_row[px], sr, sg, sb, sa);
        }
    }
}

/* Draw a 2-bit packed 4-level grayscale alpha bitmap (used for compact crisp Chinese glyphs) */
static void blit_2bit_alpha(int x, int y, int w, int h, const u8 *blob, u32 col)
{
    if (w <= 0 || h <= 0 || y + h <= s_band_y0 || y >= s_band_y1) return;
    u32 sr = (col >> 24) & 0xFFu;
    u32 sg = (col >> 16) & 0xFFu;
    u32 sb = (col >> 8)  & 0xFFu;
    u32 fa = col & 0xFFu;

    int r0 = (s_band_y0 > y) ? (s_band_y0 - y) : 0;
    int r1 = (s_band_y1 < y + h) ? (s_band_y1 - y) : h;
    u32 *band = (u32 *)M4_BAND_BUF_VA;

    for (int r = r0; r < r1; r++) {
        int py = y + r;
        u32 *dst_row = band + (u32)(py - s_band_y0) * GF10_SCR_W;
        int idx_base = r * w;
        for (int c = 0; c < w; c++) {
            int px = x + c;
            if (px < 0 || px >= (int)GF10_SCR_W) continue;
            int idx = idx_base + c;
            u8 byte = blob[idx >> 2];
            u32 shift = (u32)(6 - ((idx & 3) << 1));
            u32 cov = (byte >> shift) & 3u;
            if (cov == 0u) continue;
            u32 sa = (fa * cov + 1u) / 3u;
            dst_row[px] = blend_over(dst_row[px], sr, sg, sb, sa);
        }
    }
}

/* Decode one UTF-8 codepoint (ASCII + BMP 2/3-byte UTF-8 for Chinese) */
static u16 utf8_next(const char **pp)
{
    const u8 *p = (const u8 *)(*pp);
    u8 b0 = p[0];
    if (b0 < 0x80u) {
        *pp += 1;
        return (u16)b0;
    }
    if ((b0 & 0xE0u) == 0xC0u && p[1]) {
        u16 cp = (u16)(((b0 & 0x1Fu) << 6) | (p[1] & 0x3Fu));
        *pp += 2;
        return cp;
    }
    if ((b0 & 0xF0u) == 0xE0u && p[1] && p[2]) {
        u16 cp = (u16)(((b0 & 0x0Fu) << 12) | ((p[1] & 0x3Fu) << 6) | (p[2] & 0x3Fu));
        *pp += 3;
        return cp;
    }
    *pp += 1;
    return (u16)'?';
}

/* Metrics share a 32-bit encoding. CJK widths have a bias of 2.
 * Height 0 denotes 16 for nonempty glyphs and 0 for a space. */
static zp_glyph_t unpack_glyph(u32 v, u32 bias)
{
    zp_glyph_t g;
    g.off = v & 8191u;
    g.w = ((v >> 13) & 15u) + bias;
    g.h = (v >> 17) & 15u;
    if (!g.h && g.w) g.h = 16;
    g.xoff = (int)((v >> 21) & 3u) - 1;
    g.yoff = (v >> 23) & 31u;
    g.adv = (v >> 28) + 1;
    g.pad = 0;
    return g;
}

static zp_glyph_t lookup_glyph(const zp_font_t *f, u16 cp, const u8 **blob, int *two)
{
    if (cp < 32u || cp > 126u) {
        f = &ZP_FONT_SM; u32 lo = 0, hi = f->cjk_count;
        while (lo < hi) {
            u32 mid = lo + ((hi - lo) >> 1);
            const zp_cjk_glyph_t *r = f->cjk_glyphs + mid;
            if (r->cp == cp) {
                *blob = f->cjk_data;
                *two = 1;
                return unpack_glyph(r->lo | ((u32)r->hi << 16), 2);
            }
            if (r->cp < cp) lo = mid + 1;
            else hi = mid;
        }
        cp = '?';
    }
    *blob = f->data;
    *two = 1;
    if(f!=&film_font && cp>='0' && cp<='9')return unpack_glyph(large_digits[cp-'0'],0);
    return unpack_glyph(f->glyphs[cp-32], 0);
}

static int measure_text_px(const zp_font_t *f, const char *s)
{
    int w = 0;
    if (!s) return 0;
    const char *p = s;
    while (*p) {
        u16 cp = utf8_next(&p);
        const u8 *blob = 0;
        int is2 = 0;
        zp_glyph_t item = lookup_glyph(f, cp, &blob, &is2);
        const zp_glyph_t *g = &item;
        w += (int)g->adv;
    }
    return w;
}

static __attribute__((noinline)) void draw_text_aa(int x, int y, const zp_font_t *f, const char *s, int max_w, u32 col, int shadow)
{
    if (!s || y + (int)f->line_h + 3 <= s_band_y0 || y >= s_band_y1) return;
    int pen_x = x;
    int limit_x = (max_w > 0) ? (x + max_w) : (int)GF10_SCR_W;
    zp_glyph_t dot = unpack_glyph(f->glyphs['.' - 32], 0);
    int ell_w = (int)dot.adv * 2;
    const char *p = s;

    while (*p) {
        u16 cp = utf8_next(&p);
        const u8 *blob = 0;
        int is2 = 0;
        zp_glyph_t item = lookup_glyph(f, cp, &blob, &is2);
        const zp_glyph_t *g = &item;

        if (max_w > 0 && *p && (pen_x + (int)g->adv + ell_w > limit_x)) {
            const zp_glyph_t *dg = &dot;
            for (int k = 0; k < 2; k++) {
                if (dg->w && dg->h) {
                    if (shadow) blit_2bit_alpha(pen_x + dg->xoff + 1, y + dg->yoff + 1, dg->w, dg->h, f->data + dg->off, COL_SHADOW);
                    blit_2bit_alpha(pen_x + dg->xoff, y + dg->yoff, dg->w, dg->h, f->data + dg->off, col);
                }
                pen_x += (int)dg->adv;
            }
            return;
        }
        if (max_w > 0 && (pen_x + (int)g->adv > limit_x)) {
            return;
        }

        if (g->w > 0u && g->h > 0u) {
            int gx = pen_x + (int)g->xoff;
            int gy = y + (int)g->yoff;
            if (is2) {
                if (shadow) blit_2bit_alpha(gx + 1, gy + 1, g->w, g->h, blob + g->off, COL_SHADOW);
                blit_2bit_alpha(gx, gy, g->w, g->h, blob + g->off, col);
            } else {
                if (shadow) blit_4bit_alpha(gx + 1, gy + 1, g->w, g->h, blob + g->off, COL_SHADOW);
                blit_4bit_alpha(gx, gy, g->w, g->h, blob + g->off, col);
            }
        }
        pen_x += (int)g->adv;
    }
}

static void draw_text_right(int right_x, int y, const zp_font_t *f, const char *s, u32 col, int shadow)
{
    int tw = measure_text_px(f, s);
    draw_text_aa(right_x - tw, y, f, s, 0, col, shadow);
}

/* ---- Tiny String Formatters ---- */
static void str_cat(char *dst, u32 max_len, const char *src)
{
    u32 n = 0u;
    while (n < max_len && dst[n]) n++;
    u32 i = 0u;
    while (n + 1u < max_len && src[i]) {
        dst[n++] = src[i++];
    }
    if (max_len > 0u) dst[n] = '\0';
}

static void fmt_u2(char *dst, u32 v)
{
    dst[0] = (char)('0' + ((v / 10u) % 10u));
    dst[1] = (char)('0' + (v % 10u));
    dst[2] = '\0';
}

static void fmt_u3(char *dst, u32 v)
{
    if (v >= 100u) {
        dst[0] = (char)('0' + ((v / 100u) % 10u));
        dst[1] = (char)('0' + ((v / 10u) % 10u));
        dst[2] = (char)('0' + (v % 10u));
        dst[3] = '\0';
    } else if (v >= 10u) {
        dst[0] = (char)('0' + ((v / 10u) % 10u));
        dst[1] = (char)('0' + (v % 10u));
        dst[2] = '\0';
    } else {
        dst[0] = (char)('0' + (v % 10u));
        dst[1] = '\0';
    }
}

static void fmt_signed(char *dst, s32 v)
{
    u32 pos = 0u;
    if (v > 0) {
        dst[pos++] = '+';
    } else if (v < 0) {
        dst[pos++] = '-';
        v = -v;
    }
    fmt_u3(dst + pos, (u32)v);
}

/* ---- Slider Bar Widget (supports unipolar [0..max] and bipolar [-max..+max]) ---- */
/* A shallow 3-pixel corner, without a border. */
static __attribute__((noinline)) void panel(int x,int y,int w,int h,u32 color)
{
    fill_rect(x+2,y,w-4,1,color);
    fill_rect(x+1,y+1,w-2,1,color);
    fill_rect(x,y+2,w,h-4,color);
    fill_rect(x+1,y+h-2,w-2,1,color);
    fill_rect(x+2,y+h-1,w-4,1,color);
}

/* Graphite tones for the low-profile slider track and thumb. */
static inline u32 graphite(int v)
{
    return ABGR(v,v,v+1,255);
}
/* Layer the translucent tabs over the existing viewfinder fade.
 * Never flatten the face onto a solid base. Only the focus rim is opaque. */
static __attribute__((noinline)) void glass_tab(int x,int y,int w,int down)
{
    if(y>=s_band_y1 || y+32<=s_band_y0)return;
    for(int k=0;k<29;k++){
        int edge=(k==0 || k==28)?2:(k==1 || k==27)?1:0;
        int l=x+edge, span=w-2*edge;
        if(down){
            if(k<2 || k>26){fill_rect(l,y+k,span,1,AMBER);continue;}
            int inset=(k==2 || k==26)?3:2;
            fill_rect(l,y+k,inset,1,AMBER);
            fill_rect(l+span-inset,y+k,inset,1,AMBER);
            fill_rect_blend(l+inset,y+k,span-2*inset,1,ABGR(15,16,18,126-3*k));
        }else{
            fill_rect_blend(l,y+k,span,1,ABGR(15,16,18,36));
            if(k<14)fill_rect_blend(l,y+k,span,1,ABGR(242,245,247,k==0?98:36-2*k));
            else fill_rect_blend(l,y+k,span,1,ABGR(0,0,0,k==28?100:(k-13)*3));
        }
    }
    fill_rect_blend(x+2,y+29,w-4,1,ABGR(0,0,0,down?18:58));
    fill_rect_blend(x+3,y+30,w-6,1,ABGR(0,0,0,down?8:25));
}

static __attribute__((noinline)) void draw_slider(int x,int y,int w,int val,int vmin,int vmax,
                         u32 track_col,u32 fill_col,u32 thumb_col)
{
    (void)track_col;(void)thumb_col;
    int gold=fill_col==AMBER;
    if(vmax<=vmin || w<22)return;
    int pos=x+(val-vmin)*(w-18)/(vmax-vmin);
    if(pos<x)pos=x;
    if(pos>x+w-18)pos=x+w-18;
    int zero=vmin<0?x-vmin*(w-18)/(vmax-vmin)+9:x;
    panel(x,y-1,w,8,graphite(78));
    panel(x,y-2,w,8,graphite(10));
    int to=pos+9;
    if(to!=zero) fill_rect(to<zero?to:zero,y,to<zero?zero-to:to-zero,3,gold?AMBER:graphite(105));
    panel(pos,y-6,18,16,graphite(9));
    for(int k=0;k<13;k++)
        fill_rect(pos+1,y-5+k,16,1,graphite(k==0?182:147-6*k));
    for(int i=5;i<=13;i+=4){
        if(gold && i==9){fill_rect(pos+i-1,y-3,2,9,AMBER);continue;}
        fill_rect(pos+i,y-2,1,7,graphite(44));
        fill_rect(pos+i+1,y-2,1,7,graphite(154));
    }
}


/* Build filtered visible LUT index list (always includes 0 = Native Style) */
/* Row zero always represents the original camera rendering. */
u32 ui_visible(u8 *out_idx, const zpitt_cfg_t *cfg, u32 count)
{
    u32 n = 0;
    out_idx[n++] = 0;
    for (u32 i = 1; i <= count && i <= GF10LUTS_MAX_ENTRIES; i++) {
        if (!cfg || !cfg->fav_only || zpitt_fav_get(cfg, i))
            out_idx[n++] = (u8)i;
    }
    return n;
}

/* ---- Film-shelf categories (name recognition only) ---- */
static char shelf_upper(char c)
{
    return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c;
}

static int shelf_prefix_ci(const char *s, const char *prefix)
{
    while (*prefix) {
        if (!*s || shelf_upper(*s) != shelf_upper(*prefix)) return 0;
        s++; prefix++;
    }
    return 1;
}

static int shelf_eq_ci(const char *a, const char *b)
{
    while (*a && *b) {
        if (shelf_upper(*a) != shelf_upper(*b)) return 0;
        a++; b++;
    }
    return *a == '\0' && *b == '\0';
}

static int shelf_has_ci(const char *s, const char *needle)
{
    if (!*needle) return 1;
    for (; *s; s++) {
        const char *a = s, *b = needle;
        while (*a && *b && shelf_upper(*a) == shelf_upper(*b)) { a++; b++; }
        if (!*b) return 1;
    }
    return 0;
}

/* The 64-item pack keeps two-digit display prefixes on many names, e.g.
 * "33 Leica IA". Category recognition ignores that shelf-ordering prefix. */
static const char *shelf_trim_index(const char *name)
{
    if (name[0] >= '0' && name[0] <= '9' && name[1] >= '0' && name[1] <= '9' &&
        name[2] == ' ') return name + 3;
    return name;
}

/* Known Leica looks whose names do not contain BW but whose LUTs are
 * monochrome (or toned monochrome). Kept as name aliases so the shelf still
 * classifies purely from GF9LUTS names. */
static int shelf_is_bw_name(const char *name)
{
    static const char *const alias[] = {
        "Leica IA", "Leica Moment M3", "Leica Greg Williams",
        "Leica Selenium", "Leica Sepia", "Leica Blue"
    };
    name = shelf_trim_index(name);
    if (shelf_has_ci(name, "BW") || shelf_has_ci(name, "ACROS") ||
        shelf_has_ci(name, "MONO")) return 1;
    for (u32 i = 0u; i < sizeof(alias) / sizeof(alias[0]); i++) {
        if (shelf_eq_ci(name, alias[i])) return 1;
    }
    return 0;
}

static u8 shelf_brand_category(const char *name)
{
    name = shelf_trim_index(name);
    if (shelf_prefix_ci(name, "FUJI")) return GF10_SC_FUJI;
    if (shelf_prefix_ci(name, "LEICA")) return GF10_SC_LEICA;
    if (shelf_prefix_ci(name, "FRENCH")) return GF10_SC_FRENCH;
    if (shelf_prefix_ci(name, "GR")) {
        char c = name[2];
        if (c == '\0' || c == ' ' || c == '-' || c == '_' ||
            (c >= '0' && c <= '9')) return GF10_SC_GR;
    }
    if (shelf_prefix_ci(name, "KODAK") || shelf_prefix_ci(name, "PORTRA") ||
        shelf_prefix_ci(name, "EKTAR") || shelf_prefix_ci(name, "GOLD") ||
        shelf_prefix_ci(name, "KD") || shelf_prefix_ci(name, "520") ||
        shelf_eq_ci(name, "2383") || shelf_eq_ci(name, "PT160") ||
        shelf_eq_ci(name, "PT400")) return GF10_SC_KODAK;
    return GF10_SC_STYLE;
}

/* Shelf list: only ALL includes the 00 native slot. A LUT can match several
 * independent tags (brand, black-and-white, style, favorites). */
u32 shelf_visible(u8 *out_idx, const zpitt_cfg_t *cfg, u32 count, u8 cat)
{
    u32 n = 0;
    if (cat == GF10_SC_ALL) {
        out_idx[n++] = 0u;
        for (u32 i = 1u; i <= count && i <= GF10LUTS_MAX_ENTRIES; i++)
            out_idx[n++] = (u8)i;
        return n;
    }
    if (cat == GF10_SC_FAV) {
        if (!cfg) return 0u;
        for (u32 i = 1u; i <= count && i <= GF10LUTS_MAX_ENTRIES; i++) {
            if (zpitt_fav_get(cfg, i)) out_idx[n++] = (u8)i;
        }
        return n;
    }
    for (u32 i = 1u; i <= count && i <= GF10LUTS_MAX_ENTRIES; i++) {
        const char *name = sdpack_get_name(i);
        int match = 0;
        if (cat == GF10_SC_BW) {
            match = shelf_is_bw_name(name);
        } else {
            u8 brand = shelf_brand_category(name);
            match = (cat == GF10_SC_STYLE) ? (brand == GF10_SC_STYLE) : (brand == cat);
        }
        if (match) out_idx[n++] = (u8)i;
    }
    return n;
}

int shelf_category_active(u8 cat, const zpitt_cfg_t *cfg, u32 count)
{
    if (cat >= GF10_SC_COUNT) return 0;
    u8 list[GF10LUTS_MAX_ENTRIES + 1u];
    return shelf_visible(list, cfg, count, cat) > 0u;
}

/* ---- Scene A: Ultra-Transparent Mini Preview Bar (leaves ~89% live view open!) ---- */
static void draw_mini_bar(const zpitt_ui_state_t *st, const zp_theme_t *th)
{
    const zpitt_cfg_t *cfg = st->cfg;
    const int bx = 28, by = 408, bw = 664, bh = 56;
    panel(bx, by, bw, bh, th->pill_bg);


    draw_text_aa(bx+18,by+12,&ZP_FONT_SM,"LUT",45,COL_TEXT_SUB,0);

    /* Active LUT number + star + name */
    int tx = bx + 74;
    if (st->ab_native) {
        draw_text_aa(tx, by + 11, &ZP_FONT_SM, "对比: 原厂照片格调", 280, COL_TEXT_DIM, 0);
    } else if (st->active_idx == 0u) {
        draw_text_aa(tx, by + 11, &ZP_FONT_SM, "00  原厂照片格调", 280, COL_TEXT_DIM, 0);
    } else {
        char num[6] = "#";
        fmt_u2(num + 1, st->active_idx);
        draw_text_aa(tx, by + 12, &ZP_FONT_SM, num, 0, COL_WHITE, 0);
        tx += 28;
        if (cfg && zpitt_fav_get(cfg, st->active_idx)) {
            blit_4bit_alpha(tx, by + 14, ZP_STAR_SZ, ZP_STAR_SZ, ZP_ICON_STAR_ON, COL_TEXT_SUB);
            tx += 18;
        }
        draw_text_aa(tx, by + 11, &ZP_FONT_SM, sdpack_get_name(st->active_idx), 230, COL_WHITE, 0);

        if (cfg && cfg->mix_idx >= 1u && cfg->mix_idx <= st->pack_count && cfg->mix_pct > 0u) {
            char mb[24] = "混#";
            char nb[4];
            fmt_u2(nb, cfg->mix_idx);
            str_cat(mb, sizeof(mb), nb);
            str_cat(mb, sizeof(mb), " ");
            fmt_u3(nb, cfg->mix_pct);
            str_cat(mb, sizeof(mb), nb);
            str_cat(mb, sizeof(mb), "%");
            draw_text_aa(bx + 390, by + 12, &ZP_FONT_SM, mb, 80, COL_WHITE, 0);
        }
    }

    /* Right side: Strength bar + percentage */
    u32 spct = cfg ? (u32)cfg->strength_pct : 100u;
    char sbuf[16] = "强度 ";
    char nb[4];
    fmt_u3(nb, spct);
    str_cat(sbuf, sizeof(sbuf), nb);
    str_cat(sbuf, sizeof(sbuf), "%");
    draw_text_right(bx + bw - 116, by + 12, &ZP_FONT_SM, sbuf, (st->active_idx > 0u) ? COL_WHITE : COL_TEXT_DIM, 0);
    draw_slider(bx + bw - 106, by + 17, 90, (int)spct, 0, 100, th->track_bg,
                AMBER, COL_WHITE);

    /* Bottom Chinese micro-legend */
    if (st->status_msg && st->status_msg[0]) {
        draw_text_aa(bx + 18, by + 37, &ZP_FONT_SM, st->status_msg, 360, COL_WHITE, 0);
        draw_text_right(bx + bw - 18, by + 37, &ZP_FONT_SM, "回放:菜单   SET:保存   DISP:取消", COL_TEXT_DIM, 0);
    } else {
        draw_text_aa(bx + 18, by + 37, &ZP_FONT_SM,
                     "拨轮 选滤镜     左右 强度     Q 对比     Fn3 收藏     回放 菜单     SET 保存     DISP 取消",
                     bw - 36, COL_TEXT_DIM, 0);
    }
}

/* ---- Top-Right Compact Live Status Pill (Full Mode) ---- */
static void draw_live_status(const zpitt_ui_state_t *st, const zp_theme_t *th)
{
    const int x=476, y=18, width=228;
    u32 active=st->ab_native?0:st->active_idx;
    const zpitt_cfg_t *cfg=st->cfg;
    char level[8], num[4];
    fmt_u2(num,active);
    fmt_u3(level,cfg?cfg->strength_pct:100);
    str_cat(level,sizeof(level),"%");
    panel(x,y,width,54,th->pill_bg);
    const char *state=st->ab_native?"A/B":!active?"原厂":
        (cfg && cfg->mix_idx && cfg->mix_pct?"LUT   /   MIX":"LUT   /   LIVE");
    draw_text_aa(x+14,y+9,&ZP_FONT_SM,state,148,COL_TEXT_SUB,0);
    draw_text_right(x+width-14,y+9,&ZP_FONT_SM,active?level:"OFF",COL_TEXT_SUB,0);
    draw_text_aa(x+14,y+29,&ZP_FONT_SM,num,22,COL_TEXT_DIM,0);
    draw_text_aa(x+42,y+29,&ZP_FONT_SM,active?sdpack_get_name(active):"原厂照片格调",width-53,COL_WHITE,0);
}

/* Shared 244 px left-edge glass backdrop for all four DISP tabs.
 * The falloff ends at x=244; no hard right edge. */
static void draw_left_backdrop(const zpitt_ui_state_t *st)
{
    const zpitt_cfg_t *cfg=st->cfg;
    const u32 mode=cfg?cfg->ui_opacity:0;
    const int density=mode==0?159:mode==1?196:231;
    u32 *band=(u32 *)M4_BAND_BUF_VA;
    for(int y=s_band_y0;y<s_band_y1;y++){
        int edge=y<240?y:479-y;
        int fade=edge<32?(edge+8)*density/40:density;
        for(int x=0;x<244;x++){
            int alpha=x<148?fade-(fade*x/540):fade*(244-x)/132;
            band[x]=ABGR(5,8,11,alpha);
        }
        band+=720;
    }
}

/* ---- Tab 0: 滤镜 (LUT List + Favorites + Inline Real-Time Strength Bar) ---- */
/* Seven-row DISP view. The falloff ends at x=244; no permanent right HUD. */
static void draw_tab_lut(const zpitt_ui_state_t *st, const zp_theme_t *th)
{
    const zpitt_cfg_t *cfg=st->cfg;
    draw_left_backdrop(st);
    static const char *const tabs[]={"滤镜","影调","调色","混色"};
    for(int i=0;i<4;i++){
        int x=17+46*i;
        glass_tab(x,18,43,i==0);
        draw_text_aa(x+6,22+(i==0),&ZP_FONT_SM,tabs[i],34,COL_WHITE,1);
    }
    int valid=st->pack_ready==M4_MAGIC_RDY1;
    u8 list[GF10LUTS_MAX_ENTRIES+1u];
    u32 n=ui_visible(list,cfg,valid?st->pack_count:0u);
    u32 pos=0;
    for(u32 i=0;i<n;i++) if(list[i]==st->cursor) pos=i;
    u32 start=pos>3?pos-3:0;
    if(n<=7) start=0;
    else if(start>n-7) start=n-7;
    char text[16],num[5];
    fmt_u2(text,pos);
    str_cat(text,sizeof(text)," / ");
    fmt_u2(num,n-1);
    str_cat(text,sizeof(text),num);
    const char *title=st->ab_native?"A/B   原厂":cfg && cfg->fav_only?"STAR   /   LUT":
        cfg && cfg->mix_idx && cfg->mix_pct?"MIX / LUT":"FILM / LUT";
    draw_text_aa(24,54,&ZP_FONT_SM,title,110,COL_WHITE,1);
    draw_text_right(191,54,&ZP_FONT_SM,text,COL_WHITE,1);
    for(u32 j=0;j<7 && start+j<n;j++){
        int y=79+(int)j*41;
        if(y>=s_band_y1 || y+40<=s_band_y0) continue;
        u32 idx=list[start+j];
        int selected=start+j==pos;
        if(selected){
            panel(17,y,181,40,SEL_EDGE);
            panel(19,y+2,177,36,SEL_FILL);
            fill_rect_blend(21,y+2,173,3,ABGR(0,0,0,65));
        }
        fmt_u2(num,idx);
        draw_text_aa(23,y+10,&ZP_FONT_SM,num,21,COL_WHITE,1);
        if(idx==st->saved_idx) fill_rect(45,y+19,3,3,COL_WHITE);
        const char *label=idx?sdpack_get_name(idx):"原厂照片格调";
        label=shelf_trim_index(label);
        draw_text_aa(50,y+10,&film_font,label,124,COL_WHITE,1);
        if(idx && cfg) {
            int fav=zpitt_fav_get(cfg,idx);
            if(fav||selected) blit_4bit_alpha(176,y+13,ZP_STAR_SZ,ZP_STAR_SZ,
                fav?ZP_ICON_STAR_ON:ZP_ICON_STAR_OFF,COL_WHITE);
        }
    }
    if(!valid || n==1)draw_text_aa(26,138,&ZP_FONT_SM,
        valid?"暂无星标收藏":"SD卡未检测到LUT包",166,COL_WHITE,1);
    u32 level=cfg?cfg->strength_pct:100;
    fmt_u3(text,level);str_cat(text,sizeof(text),"%");
    draw_text_aa(26,376,&ZP_FONT_SM,"强度",72,COL_WHITE,1);
    draw_text_right(188,376,&ZP_FONT_SM,st->active_idx?text:"OFF",COL_WHITE,1);
    draw_slider(26,407,162,st->active_idx?(int)level:0,0,100,th->track_bg,AMBER,COL_WHITE);
    if(st->status_msg && *st->status_msg){
        draw_text_aa(18,434,&ZP_FONT_SM,st->status_msg,187,COL_WHITE,1);
    }else{
        draw_text_aa(18,422,&ZP_FONT_SM,"Fn1切页 Q对比 Fn3收藏",187,COL_WHITE,1);
        draw_text_aa(18,445,&ZP_FONT_SM,"SET 保存  DISP 取消",187,COL_WHITE,1);
    }
}


/* Tone / colour / mix rows: only the active parameter carries the same
 * amber frame as the selected filter row. Inactive rows stay frameless. */
static void row_style_bg(int ry, int row_h, int on)
{
    if (on) {
        panel(17, ry - 2, 181, row_h - 4, SEL_EDGE);
        panel(19, ry, 177, row_h - 8, SEL_FILL);
        fill_rect_blend(21, ry, 173, 3, ABGR(0,0,0,65));
    }
}

static __attribute__((noinline)) void draw_slider_row(
    const zp_theme_t *th, int mx, int mw, int ry, int row_h, int is_cur,
    const char *label, const char *val_txt, int val, int vmin, int vmax, u32 fill_col)
{
    (void)mx; (void)mw; (void)fill_col;
    row_style_bg(ry, row_h, is_cur);
    u32 tc = is_cur ? COL_WHITE : COL_TEXT_SUB;
    draw_text_aa(26, ry + 4, &ZP_FONT_SM, label, 128, tc, 1);
    draw_text_right(188, ry + 4, &ZP_FONT_SM, val_txt, tc, 1);
    draw_slider(26, ry + row_h - 21, 162, val, vmin, vmax, th->track_bg,
                is_cur ? AMBER : COL_TEXT_SUB, is_cur ? COL_WHITE : COL_TEXT_DIM);
}

/* ---- Tab 1: 影调 (Contrast, Highlights, Shadows, Whites, Blacks) ---- */
static __attribute__((noinline)) void draw_tab_tone(const zpitt_ui_state_t *st, const zp_theme_t *th, int mx, int my, int mw)
{
    const zpitt_cfg_t *cfg = st->cfg;
    static const char *const LABELS[5] = {
        "对比度",
        "高光",
        "阴影",
        "白色色阶",
        "黑色色阶"
    };
    const s32 vals[5] = {
        cfg ? (s32)cfg->contrast   : 0,
        cfg ? (s32)cfg->highlights : 0,
        cfg ? (s32)cfg->shadows    : 0,
        cfg ? (s32)cfg->whites     : 0,
        cfg ? (s32)cfg->blacks     : 0
    };
    const int start_y = my + 56;
    const int row_h = 62;

    for (u32 i = 0u; i < 5u; i++) {
        char val_txt[8];
        fmt_signed(val_txt, vals[i]);
        u32 fcol = COL_WHITE;
        if (i == 1u || i == 3u) fcol = (vals[i] < 0) ? COL_WHITE : COL_TEXT_SUB;
        else if (i == 2u)       fcol = (vals[i] > 0) ? COL_WHITE : COL_TEXT_SUB;
        else if (i == 4u)       fcol = (vals[i] > 0) ? COL_WHITE : COL_TEXT_SUB;
        draw_slider_row(th, mx, mw, start_y + (int)(i * (u32)row_h), row_h,
                        (st->sub_cursor == i), LABELS[i], val_txt, (int)vals[i], -5, 5, fcol);
    }
}

/* ---- Tab 2: 调色 (Strength, Fade, Saturation, Warmth, Tint, Menu Alpha) ---- */
static __attribute__((noinline)) void draw_tab_tune(const zpitt_ui_state_t *st, const zp_theme_t *th, int mx, int my, int mw)
{
    const zpitt_cfg_t *cfg = st->cfg;
    static const char *const LABELS[6] = {
        "LUT 强度",
        "褪色黑位",
        "饱和度",
        "冷暖色温",
        "品绿偏色",
        "菜单透明度"
    };
    const int start_y = my + 54;
    const int row_h = 52;

    for (u32 i = 0u; i < 6u; i++) {
        char val_txt[20] = "";
        int val = 0, vmin = 0, vmax = 100;
        u32 fill_col = COL_WHITE;

        if (i == 0u) {
            val = cfg ? (int)cfg->strength_pct : 100;
            vmin = 0; vmax = 100;
            fmt_u3(val_txt, (u32)val);
            str_cat(val_txt, sizeof(val_txt), "%");
        } else if (i == 1u) {
            val = cfg ? (int)cfg->fade : 0;
            vmin = 0; vmax = 10;
            fmt_signed(val_txt, val);
        } else if (i == 2u) {
            val = cfg ? (int)cfg->sat : 0;
            vmin = -5; vmax = 5;
            fmt_signed(val_txt, val);
        } else if (i == 3u) {
            val = cfg ? (int)cfg->temp : 0;
            vmin = -5; vmax = 5;
            fmt_signed(val_txt, val);
            fill_col = (val < 0) ? COL_WHITE : COL_TEXT_SUB;
        } else if (i == 4u) {
            val = cfg ? (int)cfg->tint : 0;
            vmin = -5; vmax = 5;
            fmt_signed(val_txt, val);
            fill_col = (val < 0) ? COL_WHITE : COL_TEXT_SUB;
        } else {
            u8 op = cfg ? cfg->ui_opacity : 0u;
            val = (int)op;
            vmin = 0; vmax = 2;
            str_cat(val_txt, sizeof(val_txt), (op == 0u) ? "高透 45%" : (op == 1u ? "磨砂 60%" : "实色 82%"));
            fill_col = COL_WHITE;
        }
        draw_slider_row(th, mx, mw, start_y + (int)(i * (u32)row_h), row_h,
                        (st->sub_cursor == i), LABELS[i], val_txt, val, vmin, vmax, fill_col);
    }
}

/* ---- Tab 2: 混色 (Dual LUT Mix + Favorites Filter + Blend Summary) ---- */
static void draw_tab_mix(const zpitt_ui_state_t *st, const zp_theme_t *th, int mx, int my, int mw)
{
    const zpitt_cfg_t *cfg = st->cfg;
    const int start_y = my + 56;
    const int row_h = 56;
    const int rx = 26, rw = 162;
    (void)mx; (void)mw;

    /* Row 0: Secondary LUT selector */
    {
        int ry = start_y;
        int is_cur = (st->sub_cursor == 0u);
        row_style_bg(ry, row_h, is_cur);
        u32 tc = is_cur ? COL_WHITE : COL_TEXT_SUB;
        draw_text_aa(rx, ry + 4, &ZP_FONT_SM, "副滤镜", 240, tc, 1);
        u32 midx = cfg ? (u32)cfg->mix_idx : 0u;
        if (midx == 0u || midx > st->pack_count) {
            draw_text_aa(rx, ry + 24, &ZP_FONT_SM, "关闭 (单滤镜模式)", rw, COL_TEXT_DIM, 1);
        } else {
            char buf[36] = "#";
            char nb[4];
            fmt_u2(nb, midx);
            str_cat(buf, sizeof(buf), nb);
            str_cat(buf, sizeof(buf), "  ");
            str_cat(buf, sizeof(buf), sdpack_get_name(midx));
            draw_text_aa(rx, ry + 24, &ZP_FONT_SM, buf, rw, is_cur ? COL_WHITE : COL_TEXT_SUB, 1);
        }
    }

    /* Row 1: Mix Weight slider */
    {
        int ry = start_y + row_h;
        int is_cur = (st->sub_cursor == 1u);
        row_style_bg(ry, row_h, is_cur);
        u32 tc = is_cur ? COL_WHITE : COL_TEXT_SUB;
        u32 mpct = cfg ? (u32)cfg->mix_pct : 0u;
        draw_text_aa(rx, ry + 4, &ZP_FONT_SM, "混色比例", 128, tc, 1);
        char rb[16] = "";
        char nb[4];
        fmt_u3(nb, 100u - mpct);
        str_cat(rb, sizeof(rb), nb);
        str_cat(rb, sizeof(rb), "/");
        fmt_u3(nb, mpct);
        str_cat(rb, sizeof(rb), nb);
        draw_text_right(188, ry + 4, &ZP_FONT_SM, rb, (mpct > 0u) ? tc : COL_TEXT_DIM, 1);
        draw_slider(rx, ry + row_h - 21, rw, (int)mpct, 0, 100, th->track_bg,
                    is_cur ? AMBER : COL_TEXT_SUB, is_cur ? COL_WHITE : COL_TEXT_DIM);
    }

    /* Row 2: Favorites Filter Toggle */
    {
        int ry = start_y + row_h * 2;
        int is_cur = (st->sub_cursor == 2u);
        row_style_bg(ry, row_h, is_cur);
        u32 tc = is_cur ? COL_WHITE : COL_TEXT_SUB;
        draw_text_aa(rx, ry + 4, &ZP_FONT_SM, "收藏筛选", 160, tc, 1);
        u32 fc = (cfg && st->pack_ready == M4_MAGIC_RDY1) ? zpitt_fav_count(cfg, st->pack_count) : 0u;
        char fbuf[36] = "";
        char nb[4];
        if (cfg && cfg->fav_only) {
            str_cat(fbuf, sizeof(fbuf), "仅看星标 (");
            fmt_u3(nb, fc);
            str_cat(fbuf, sizeof(fbuf), nb);
            str_cat(fbuf, sizeof(fbuf), " 套)");
            blit_4bit_alpha(rx, ry + 26, ZP_STAR_SZ, ZP_STAR_SZ, ZP_ICON_STAR_ON, COL_TEXT_SUB);
            draw_text_aa(rx + 19, ry + 24, &ZP_FONT_SM, fbuf, rw - 19, is_cur ? COL_WHITE : COL_TEXT_SUB, 1);
        } else {
            str_cat(fbuf, sizeof(fbuf), "全部滤镜 (已藏 ");
            fmt_u3(nb, fc);
            str_cat(fbuf, sizeof(fbuf), nb);
            str_cat(fbuf, sizeof(fbuf), ")");
            draw_text_aa(rx, ry + 24, &ZP_FONT_SM, fbuf, rw, is_cur ? COL_WHITE : COL_TEXT_SUB, 1);
        }
    }

    /* Live blend summary: no card, only a hairline and quiet labels. */
    int py = my + 234;
    fill_rect_blend(rx, py - 6, rw, 1, ABGR(255,255,255,26));
    draw_text_aa(rx, py + 10, &ZP_FONT_SM, "双 LUT 混色", rw, COL_TEXT_SUB, 1);

    u32 mpct = (cfg && cfg->mix_idx >= 1u && cfg->mix_idx <= st->pack_count) ? (u32)cfg->mix_pct : 0u;
    char l1[52] = "主 ";
    if (st->cursor == 0u) {
        str_cat(l1, sizeof(l1), "原厂照片格调");
    } else {
        char nb[4];
        fmt_u3(nb, 100u - mpct);
        str_cat(l1, sizeof(l1), nb);
        str_cat(l1, sizeof(l1), "%: ");
        str_cat(l1, sizeof(l1), shelf_trim_index(sdpack_get_name(st->cursor)));
    }
    draw_text_aa(rx, py + 38, &ZP_FONT_SM, l1, 199, COL_WHITE, 1);

    char l2[52] = "副 ";
    if (cfg && cfg->mix_idx >= 1u && cfg->mix_idx <= st->pack_count && mpct > 0u) {
        char nb[4];
        fmt_u3(nb, mpct);
        str_cat(l2, sizeof(l2), nb);
        str_cat(l2, sizeof(l2), "%: ");
        str_cat(l2, sizeof(l2), sdpack_get_name(cfg->mix_idx));
        draw_text_aa(rx, py + 62, &ZP_FONT_SM, l2, 199, COL_WHITE, 1);
    } else {
        str_cat(l2, sizeof(l2), "关闭");
        draw_text_aa(rx, py + 62, &ZP_FONT_SM, l2, 199, COL_TEXT_DIM, 1);
    }

    char l3[56] = "强度:";
    char nb[8];
    fmt_u3(nb, cfg ? (u32)cfg->strength_pct : 100u);
    str_cat(l3, sizeof(l3), nb);
    str_cat(l3, sizeof(l3), "% 褪");
    fmt_signed(nb, cfg ? (s32)cfg->fade : 0);
    str_cat(l3, sizeof(l3), nb);
    str_cat(l3, sizeof(l3), " 饱");
    fmt_signed(nb, cfg ? (s32)cfg->sat : 0);
    str_cat(l3, sizeof(l3), nb);
    draw_text_aa(rx, py + 92, &ZP_FONT_SM, l3, 190, COL_TEXT_SUB, 1);

    char l4[64] = "对";
    fmt_signed(nb, cfg ? (s32)cfg->contrast : 0);
    str_cat(l4, sizeof(l4), nb);
    str_cat(l4, sizeof(l4), " 高");
    fmt_signed(nb, cfg ? (s32)cfg->highlights : 0);
    str_cat(l4, sizeof(l4), nb);
    str_cat(l4, sizeof(l4), " 阴");
    fmt_signed(nb, cfg ? (s32)cfg->shadows : 0);
    str_cat(l4, sizeof(l4), nb);
    str_cat(l4, sizeof(l4), " 白");
    fmt_signed(nb, cfg ? (s32)cfg->whites : 0);
    str_cat(l4, sizeof(l4), nb);
    str_cat(l4, sizeof(l4), " 黑");
    fmt_signed(nb, cfg ? (s32)cfg->blacks : 0);
    str_cat(l4, sizeof(l4), nb);
    draw_text_aa(rx, py + 111, &ZP_FONT_SM, l4, 190, COL_TEXT_DIM, 1);
}

/* ---- Scene B: Full Translucent ZPITT Left Card + Live Status Pill ---- */
extern u8 preset,pick;
static void draw_full_menu(const zpitt_ui_state_t *st, const zp_theme_t *th)
{
    if (st->tab == ZP_TAB_LUT) { draw_tab_lut(st,th); return; }
    draw_live_status(st, th);
    /* Same 244 px footprint as the LUT tab: x=16..244. */
    const int mx=16, my=18, mw=228;
    draw_left_backdrop(st);

    static const char *const tabs[]={"滤镜","影调","调色","混色"};
    for (u32 i=0;i<4;i++) {
        if(st->shelf==SHELF_EDIT && (!i||i==3))continue;
        int x=17+46*(int)i;
        int on=st->tab==i;
        glass_tab(x,18,43,on);
        draw_text_aa(x+6,22+on,&ZP_FONT_SM,tabs[i],34,on?COL_WHITE:COL_TEXT_DIM,0);

    }

    if (st->tab == ZP_TAB_TONE) {
        draw_tab_tone(st, th, mx, my, mw);
    } else if (st->tab == ZP_TAB_TUNE) {
        draw_tab_tune(st, th, mx, my, mw);
    } else if (st->tab == ZP_TAB_MIX) {
        draw_tab_mix(st, th, mx, my, mw);
    }

    int fy=my+384;

    const char *hint=st->tab==ZP_TAB_LUT?"上下 选滤镜    左右 强度    Fn3 收藏    录像 筛选":
        st->tab==ZP_TAB_MIX?"上下选 左右改 Fn3清除":"上下选 左右调 Fn3存预设";
    if(st->status_msg && *st->status_msg)hint=st->status_msg;
    if(pick)hint=pick==1?"< C1 >  SET 保存  Q 取消":pick==2?"< C2 >  SET 保存  Q 取消":"< C3 >  SET 保存  Q 取消";
    draw_text_aa(mx+16,fy+11,&ZP_FONT_SM,hint,mw-32,COL_TEXT_SUB,0);
    draw_text_aa(mx+16,fy+33,&ZP_FONT_SM,pick?"":st->shelf==SHELF_EDIT?"Fn1切页 Q返回 SET保存":"Fn1切页 Q对比 DISP取消",mw-32,COL_TEXT_DIM,0);
}

static void centered(int x,int y,const char *name,u32 col)
{
    int width=measure_text_px(&ZP_FONT_MD,name);
    draw_text_aa(x-width/2,y,&ZP_FONT_MD,name,0,col,0);
}

static const char *const SHELF_CAT_LABELS[GF10_SC_COUNT] = {
    "全部", "收藏", "黑白", "FUJI", "KODAK", "LEICA", "GR", "FRENCH", "STYLE"
};

/* Top category strip for the film shelf. Membership is independent per
 * category, so a GR black-and-white film appears in GR, 黑白 and 收藏. */
static void draw_shelf_topbar(const zpitt_ui_state_t *st)
{
    draw_text_aa(29, 19, &ZP_FONT_MD, "GF9   /   FILM", 170, COL_WHITE, 0);
    u8 active[GF10_SC_COUNT];
    u32 na = 0u;
    for (u8 c = 0u; c < GF10_SC_COUNT; c++) {
        if (shelf_category_active(c, st->cfg, st->pack_count)) active[na++] = c;
    }
    const int gap = 10;
    int total = 0;
    for (u32 i = 0u; i < na; i++) {
        total += measure_text_px(&ZP_FONT_SM, SHELF_CAT_LABELS[active[i]]);
        if (i + 1u < na) total += gap;
    }
    int x = 360 - total / 2;
    if (x < 160) x = 160;
    for (u32 i = 0u; i < na; i++) {
        u8 c = active[i];
        const char *label = SHELF_CAT_LABELS[c];
        int w = measure_text_px(&ZP_FONT_SM, label);
        if (c == st->shelf_cat) {
            draw_text_aa(x, 20, &ZP_FONT_SM, label, 0, COL_WHITE, 1);
            fill_rect(x, 38, w, 2, AMBER);
        } else {
            draw_text_aa(x, 20, &ZP_FONT_SM, label, 0, COL_TEXT_SUB, 1);
        }
        x += w + gap;
    }
}

/* Shelf-only favorite badge: large gold pill at the top right, distinct from
 * the small row star in the D-Glass display list. */
static void draw_shelf_fav_badge(const zpitt_ui_state_t *st)
{
    if (!st->cfg || !st->cursor || st->cursor > st->pack_count) return;
    if (!zpitt_fav_get(st->cfg, st->cursor)) return;
    fill_rect_blend(604, 46, 88, 30, ABGR(12, 14, 17, 168));
    fill_rect(604, 74, 88, 2, AMBER);
    blit_4bit_alpha(611, 55, ZP_STAR_SZ, ZP_STAR_SZ, ZP_ICON_STAR_ON, AMBER);
    draw_text_aa(629, 50, &ZP_FONT_MD, "FAV", 54, AMBER, 1);
}

/* GX9 can.c desktop output: 720x384 RGB565 LE; never keep a full frame in RAM. */
static void shelf_draw(const zpitt_ui_state_t *st)
{
    char buf[12];
    fill_rect(0,0,720,480,0x101012ff);
    if(s_band_y0>=48 && st->pack_ready==M4_MAGIC_RDY1)return;
    draw_shelf_topbar(st);
    fmt_u2(buf,st->cursor);str_cat(buf,12," / ");fmt_u2(buf+5,st->pack_count);
    draw_text_right(688,20,&ZP_FONT_SM,buf,COL_TEXT_SUB,0);

    const char *name = st->cursor && st->cursor <= st->pack_count ?
        sdpack_get_name(st->cursor) : "原厂";
    centered(360,207,name,COL_WHITE);
    centered(360,243,st->shelf==3?"NO PROFILE":"SD  /  ARTWORK",COL_TEXT_DIM);
    fmt_u2(buf,st->cursor);
    draw_text_aa(29,446,&ZP_FONT_MD,buf,45,COL_WHITE,0);
    fmt_u3(buf,st->cfg->strength_pct);str_cat(buf,12,"%");
    draw_text_right(690,446,&ZP_FONT_MD,st->ab_native?"A/B":buf,COL_WHITE,0);
    const char *hint=st->status_msg && *st->status_msg ? st->status_msg :
        "Fn1 筛选  DISP 预览  Fn3 收藏  SET 保存  Q BACK";
    draw_text_aa(101,449,&ZP_FONT_SM,hint,518,COL_TEXT_SUB,0);
}

#define ART_MAGIC 0x37464347u
static int tile_open(fs_file_t *f, char code, u32 idx)
{
    char path[]="A:\\G9F\\G9F00.BIN";
    path[9]=code;
    path[10]+=(char)(idx/10);
    path[11]+=(char)(idx%10);
    p_memset(f,0,sizeof(*f));
    if(fw_fs_open(f,path,2,0)>=0){
        u32 h[3];
        if(read_all(f,h,12) && h[0]==ART_MAGIC &&
           h[1]==g_ctrl.pay_crc_calc && h[2]==(idx | ((code=='A')?0u:((u32)code<<8)))) return 1;
        fw_fs_close(f);
    }
    return 0;
}
static int read_pixels(fs_file_t *f,u32 *band,u32 pixels){
    if(!read_all(f,band,pixels*2))return 0;
    /* Expand backwards in the existing band. No auxiliary frame allocation. */
    for(u32 i=pixels;i--;){
        u32 c=((u16*)band)[i];
        band[i]=((c&0xf800u)<<16)|((c&0x7e0u)<<13)|((c&31u)<<11)|255;
    }
    return 1;
}

/* A single open file and 64 rows per pass, shared scratch <= 64 KiB. */
static int patch(u32 fb, char code, u32 id, u32 x, u32 w, u32 y, u32 end)
{
    fs_file_t f;
    if(!tile_open(&f,code,id))return 0;
    u32 *buf=(u32*)M4_BAND_BUF_VA;
    while(y<end){
        key_heartbeat_reset();
        disp_alive();
        if(!read_pixels(&f,buf,w*64) || disp_front()!=fb)break;
        for(u32 r=0;r<64;r++,y++){
            u32 *dst=(u32*)(fb+y*GF10_OSD_STRIDE+x*4);
            p_memcpy(dst,buf+r*w,w*4);
            fw_dcache_clean(dst,w*4);
        }
    }
    p_dsb();
    fw_fs_close(&f);
    return y==end;
}

#include "cache.inc"
static void overlay(const zpitt_ui_state_t *st){
    char buf[16];
    if(st->cursor){
        fill_rect(268+54*preset,78,22,2,AMBER);
        const char *p=preset==1?"C1":preset==2?"C2":preset==3?"C3":"STD";
        draw_text_aa(30,55,&ZP_FONT_MD,p,110,AMBER,0);
        draw_text_aa(preset?365:358,329,&ZP_FONT_SM,p,38,AMBER,0);
        fmt_u3(buf,st->cfg->strength_pct);str_cat(buf,16,"%");
        draw_text_right(690,55,&ZP_FONT_MD,buf,COL_WHITE,0);
        if(zpitt_fav_get(st->cfg,st->cursor))blit_4bit_alpha(358,449,13,13,ZP_ICON_STAR_ON,AMBER);
    }
    if(st->status_msg && *st->status_msg){
        fill_rect(257,270,196,38,0x171719ff);
        draw_text_aa(355-measure_text_px(&ZP_FONT_SM,st->status_msg)/2,282,&ZP_FONT_SM,st->status_msg,190,AMBER,0);
    }
}

static void draw_menu_scene(const zpitt_ui_state_t *st)
{
    if(st->shelf>=4 && st->shelf!=SHELF_EDIT){fill_rect(0,0,720,480,0x101012ff);return;}
    if(st->shelf && st->shelf!=SHELF_EDIT && st->shelf!=2) { shelf_draw(st); return; }
    u8 op = (st && st->cfg) ? st->cfg->ui_opacity : 0u;
    zp_theme_t th = make_theme(op);
    if (st->shelf==2 || (st->shelf!=SHELF_EDIT && st->cfg && st->cfg->mini_mode)) {
        draw_mini_bar(st, &th);
    } else {
        draw_full_menu(st, &th);
    }
}

static u32 hash_band(const u32 *band)
{
    u32 h = 0x811C9DC5u;
    const u32 n = GF10_SCR_W * M4_BAND_H;
    for (u32 i = 0; i < n; i++) {
        h = (h ^ band[i]) * 0x01000193u;
    }
    return h;
}

int menu_draw_to_osd(u32 fb_va, const zpitt_ui_state_t *st)
{
    if (!st || (fb_va != GF10_OSD0 && fb_va != GF10_OSD1)) {
        return 0;
    }
    if(st->shelf!=1 || st->pack_ready!=M4_MAGIC_RDY1)p_memset(tags,0,sizeof(tags));
    if(st->shelf==1 || s_hash_fb!=fb_va || st->shelf>=4)hashes=0;
    if(st->shelf>15 && st->shelf<SHELF_EDIT){

        return fb_va==s_hash_fb && card_is_present() && patch(fb_va,"0123456789MNO"[st->shelf-15],st->cursor,232,256,32,288);
    }
    if(st->shelf>4 && st->shelf<15){
        if(st->shelf>14 || fb_va!=s_hash_fb || !card_is_present())return 0;

        return patch(fb_va,"ABCDELGHIJK"[st->shelf-4],st->cursor,232,256,32,288);
    }


    u32 *band = (u32 *)M4_BAND_BUF_VA;
    fs_file_t art;
    stream_t streams[5]={0};
    int shelf=st->shelf==1 && st->pack_ready==M4_MAGIC_RDY1;
    if(shelf && (!card_is_present() || !prepare(streams,st)))return 0;
    int loaded=st->shelf==4 || st->shelf==15;
    if(loaded && (!card_is_present() || !tile_open(&art,st->shelf==4?'A':'0',st->cursor)))return 0;
    int rows=shelf?STRIP:M4_BAND_H;
    for(s_band_y0=0;s_band_y0<480;s_band_y0+=rows){
        s_band_y1=s_band_y0+rows;
        if(shelf && s_band_y0>=48){
            if(!render_strip(streams,band))return 0;
            overlay(st);
        }else if(loaded && s_band_y0<384){
            if(!read_pixels(&art,band,720*M4_BAND_H)){fw_fs_close(&art);return 0;}
        }else{
            p_memset(band,0,720*rows*4);
            draw_menu_scene(st);
        }
        if(!shelf){
            int idx=s_band_y0/M4_BAND_H;
            u32 h=hash_band(band);
            if(hashes && h==band_hash[idx])continue;
            band_hash[idx]=h;
        }
        key_heartbeat_reset();disp_alive();
        if (disp_front() != fb_va) {
            hashes=0;if(loaded) fw_fs_close(&art);

            return 0;
        }


        for (u32 r = 0; r < (u32)rows; r++) {
            const u32 *src = band + r * GF10_SCR_W;
            u32 *dst = (u32 *)(fb_va + (u32)(s_band_y0 + (int)r) * GF10_OSD_STRIDE);
            p_memcpy(dst, src, GF10_SCR_W * 4u);
            fw_dcache_clean(dst, GF10_SCR_W * 4u);
        }
    }
    p_dsb();
    if(loaded) fw_fs_close(&art);
    hashes=!shelf;s_hash_fb = fb_va;
    return 1;
}

