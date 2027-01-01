/*
 * GF10 M3 Display Ownership Engine (ported from NOVA night-4 disp.c to GF10 v1.2).
 *
 * Guarantees:
 *   - While menu is OPEN (DISP_OWN): GF9 swap funnel 0x00964448 is frozen so OSD front buffer F
 *     is never rendered into by GPU and never leaves scan-out; overlay planes A/B/C are
 *     masked off at VIS_SITE (0x002B0268 v1.2) and plane-6 source writes at SRC_SITE0/1 are pinned to F.
 *   - On menu CLOSE (disp_release): UI task calls FW_REDRAW (0x0015E880 v1.2); at the next
 *     PRESENT/RESYNC LCD swap of a complete firmware frame, swap funnel lets it through,
 *     waits 34 ms for vsync latch, copies new front into F, restores visibility, and returns to DISP_STOCK.
 *   - Dead-man watchdog: if worker task stops heartbeating for > 3000 ms (or key watchdog trips),
 *     swap funnel automatically releases screen ownership back to firmware.
 */
#include "m4_shared.h"

extern void gf10_disp_swap_tramp(void);
extern void gf10_disp_src_tramp0(void);
extern void gf10_disp_src_tramp1(void);

/* GF9 v1.2 original bytes at the hook sites.  v1.2 program is flat-linked
 * (runtime = file + 0x20000), so these are the plaintext file bytes too; assert them
 * against the v1.2 RAM dump once it is captured (see verify_v12_ram.py). */
static const u8 SWAP_ORIG[4] = { 0x40, 0x4A, 0x70, 0xB5 }; /* 0x00964448 */
static const u8 VIS_ORIG[4]  = { 0xC8, 0xF6, 0x13, 0xFF }; /* 0x002B0268, BL -> 0x179092 */
static const u8 SRC_ORIG0[4] = { 0x8D, 0xF7, 0x5C, 0xDF }; /* 0x0094B2BC, BL -> 0xD9178 */
static const u8 SRC_ORIG1[4] = { 0x8C, 0xF7, 0xE4, 0xDE }; /* 0x0094C3AC, BL -> 0xD9178 */

#define DISP_DEAD_MS         3000u
#define DISP_REL_TIMEOUT_MS  1200u
#define DISP_REL_VSYNC_MS    34u

static volatile u32 d_installed;
static volatile u32 d_state;
static volatile u32 d_front;
static volatile u32 d_rel_req;
static volatile u32 d_rel_t0;
static volatile u32 d_hb;
static volatile u32 d_dead;
static volatile u32 d_gui_in;
volatile u32 g_disp_sync_on = 1u;
volatile u32 g_disp_rel_wait_ms = DISP_REL_VSYNC_MS;

static inline int pb1_ptr_valid(u32 p)
{
    return (p >= GF10_PB1_DATA_DST && p < 0x03A20000u && (p & 3u) == 0u);
}

static u32 rec_of_lcd(void)
{
    u32 s = p_peek32(GF10_SCR_LCD + 0x2Cu);
    if (!pb1_ptr_valid(s)) {
        return 0;
    }
    u32 a = p_peek32(s + 0x10u) & ~0x10000000u;
    u32 b = p_peek32(s + 0x14u) & ~0x10000000u;
    if (!((a == GF10_OSD0 && b == GF10_OSD1) || (a == GF10_OSD1 && b == GF10_OSD0))) {
        return 0;
    }
    return s;
}

static u32 front_of(u32 rec, u32 idx)
{
    return (idx == 1u ? p_peek32(rec + 0x10u) : p_peek32(rec + 0x14u)) & ~0x10000000u;
}

static u32 lcd_front_now(void)
{
    u32 r = rec_of_lcd();
    return r ? front_of(r, p_peek16(r + 0x0Eu)) : 0u;
}

static int tv_on(void)
{
    return (s32)p_peek32(GF10_TVSCREEN) != -1;
}

static int is_lcd_present_or_resync(u32 lr)
{
    u32 a = lr & ~1u;
    return (a == GF10_DSC_PRESENT_LCD || a == GF10_DSC_RESYNC_LCD);
}

static int is_lcd_swap_site(u32 lr)
{
    u32 a = lr & ~1u;
    return (a == GF10_DSC_BEGIN_LCD || a == GF10_DSC_PRESENT_LCD || a == GF10_DSC_RESYNC_LCD);
}

static void vis_reapply(int out)
{
    u32 ctx = 0;
    ((void (*)(u32, u32 *))(GF10_LOCK13_ACQ | 1u))(0x13u, &ctx);
    ((void (*)(u32, u32, u32))(GF10_VIS_REAPPLY | 1u))((u32)out, 0u, 1u);
    ((void (*)(u32, u32 *))(GF10_LOCK13_REL | 1u))(0x13u, &ctx);
}

static void vis_reapply_all(void)
{
    vis_reapply(0);
    if (tv_on()) {
        vis_reapply(1);
    }
}

static int policy_active(void)
{
    return (d_state == DISP_OWN || d_state == DISP_FREEZING);
}

static void buf_copy_osd(u32 dst, u32 src)
{
    for (u32 y = 0; y < GF10_SCR_H; y++) {
        const u32 *s = (const u32 *)(src + y * GF10_OSD_STRIDE);
        u32 *d = (u32 *)(dst + y * GF10_OSD_STRIDE);
        fw_dcache_clean_inv(s, GF10_SCR_W * 4u);
        for (u32 x = 0; x < GF10_SCR_W; x += 4u) {
            u32 a = s[x];
            u32 b = s[x + 1u];
            u32 c = s[x + 2u];
            u32 e = s[x + 3u];
            d[x] = a;
            d[x + 1u] = b;
            d[x + 2u] = c;
            d[x + 3u] = e;
        }
        fw_dcache_clean(d, GF10_SCR_W * 4u);
    }
    p_dsb();
}

static void buf_clear_osd(u32 fb)
{
    for (u32 y = 0; y < GF10_SCR_H; y++) {
        u32 *d = (u32 *)(fb + y * GF10_OSD_STRIDE);
        p_memset(d, 0, GF10_SCR_W * 4u);
        fw_dcache_clean(d, GF10_SCR_W * 4u);
    }
    p_dsb();
}

/* ---- Swap Funnel Hooks (called in GUI task context) ---- */
int disp_swap_pre(u32 eglsurf, u32 *idxp, u32 caller)
{
    d_gui_in = 1u;
    p_dmb();

    u32 rl = rec_of_lcd();
    u32 rt = p_peek32(GF10_SCR_TV + 0x2Cu);
    int lcd = (rl != 0u && p_peek32(rl + 4u) == eglsurf);
    int tv = (!lcd && pb1_ptr_valid(rt) && p_peek32(rt + 4u) == eglsurf);
    u32 now = fw_sys_ticks();

    if (d_state != DISP_STOCK) {
        s32 age = (s32)(now - d_hb);
        if ((d_dead || age > (s32)DISP_DEAD_MS) && d_rel_req != 2u) {
            d_rel_req = 2u; /* dead release */
            d_rel_t0 = now;
        }
        int go = 0;
        if (d_state == DISP_OWN && d_rel_req && lcd &&
            (is_lcd_present_or_resync(caller) || d_rel_req == 2u)) {
            go = 1;
        }
        if (!go) {
            u32 r = lcd ? rl : (tv ? rt : 0u);
            *idxp = r ? p_peek16(r + 0x0Eu) : 0u;
            if (g_disp_sync_on) {
                ((u32 (*)(void))(GF10_EGL_WAIT_CLIENT))();
            }
            g_ctrl.disp_swaps_sup++;
            p_dmb();
            d_gui_in = 0u;
            p_dmb();
            return 0; /* suppressed */
        }
        if (g_disp_sync_on) {
            ((u32 (*)(void))(GF10_EGL_WAIT_CLIENT))();
        }
        d_state = DISP_RELEASING;
        g_ctrl.disp_state = DISP_RELEASING;
        p_dmb();
    }
    return 1; /* let real swap run */
}

void disp_swap_post(u32 eglsurf, u32 *idxp, u32 caller)
{
    g_ctrl.disp_swaps_real++;
    u32 rl = rec_of_lcd();
    int lcd = (rl != 0u && p_peek32(rl + 4u) == eglsurf);
    u32 nf = lcd ? front_of(rl, *idxp) : 0u;

    if (d_state == DISP_OWN) {
        g_ctrl.disp_violations++;
    }
    if (d_state == DISP_RELEASING) {
        if (g_disp_rel_wait_ms) {
            fw_dly_tsk(g_disp_rel_wait_ms);
        }
        if (nf && d_front && nf != d_front) {
            buf_copy_osd(d_front, nf);
        }
        d_front = 0u;
        d_rel_req = 0u;
        p_dmb();
        d_state = DISP_STOCK;
        g_ctrl.disp_front = 0u;
        g_ctrl.disp_state = DISP_STOCK;
        p_dmb();
        vis_reapply_all();
        g_ctrl.disp_releases++;
    }
    if (lcd && is_lcd_swap_site(caller)) {
        *(volatile u16 *)(rl + 0x0Eu) = (u16)(*idxp);
    }
    p_dmb();
    d_gui_in = 0u;
    p_dmb();
}

/* ---- Visibility Applier Hook (any task, lock 0x13 held, IRQs off) ---- */
u32 disp_vis_hook(u32 *v)
{
    if ((policy_active() || d_state == DISP_RELEASING) && v[0] <= 1u) {
        if (v[1]) {
            u32 ch = v[4] | v[5] | v[6];
            v[4] = 0u;
            v[5] = 0u;
            v[6] = 0u;
#if GF9_HAS_VIS_DMODE
            if (v[0] == 0u && !v[7] && !v[8]) {
                u32 m = p_peek32(GF10_VIS_DMODE);
                if (m) {
                    v[7] = m;
                    ch = 1u;
                }
            }
#endif
            if (ch) {
                g_ctrl.disp_vis_masked++;
            }
        }
    }
    return ((u32 (*)(u32 *))(GF10_VIS_APPLY | 1u))(v);
}

/* ---- Plane-6 Display Source Pin Hook (GUI task) ---- */
int disp_setsrc(u32 *s, u32 cb, u32 site)
{
    (void)site;
    if (policy_active() && d_front && s[0] <= 1u && s[1] == 6u) {
        u32 a = s[2] & ~0x10000000u;
        if ((a == GF10_OSD0 || a == GF10_OSD1) && a != d_front) {
            s[2] = d_front | (s[2] & 0x10000000u);
            g_ctrl.disp_src_pinned++;
        }
    }
    return ((int (*)(u32 *, u32))(GF10_SET_SRC | 1u))(s, cb);
}

/* ---- Worker Task Side ---- */
static void wait_gui(void)
{
    for (int i = 0; i < 300 && d_gui_in; i++) {
        fw_dly_tsk(1u);
    }
}

void disp_alive(void)
{
    d_hb = fw_sys_ticks();
}

void disp_task_dead(void)
{
    if (d_state != DISP_STOCK) {
        d_dead = 1u;
    }
}

int disp_installed(void) { return (int)d_installed; }
int disp_lcd_ready(void) { return rec_of_lcd() != 0u; }
int disp_owned(void) { return (d_state == DISP_OWN || d_state == DISP_FREEZING); }
int disp_state(void) { return (int)d_state; }
u32 disp_front(void) { return (d_state == DISP_OWN) ? d_front : 0u; }

int disp_own(void)
{
    if (!d_installed || tv_on()) {
        return 0;
    }
    d_hb = fw_sys_ticks();
    d_dead = 0u;

    if (d_state == DISP_OWN) {
        if (d_rel_req) {
            d_rel_req = 0u;
            p_dmb();
            wait_gui();
        }
        if (d_state == DISP_OWN) {
            return 1;
        }
    }
    if (d_state == DISP_RELEASING) {
        wait_gui();
    }
    if (d_state != DISP_STOCK) {
        return 0;
    }

    d_state = DISP_FREEZING;
    g_ctrl.disp_state = DISP_FREEZING;
    p_dmb();
    wait_gui();
    if (d_gui_in) {
        d_state = DISP_STOCK;
        g_ctrl.disp_state = DISP_STOCK;
        p_dmb();
        return 0;
    }

    u32 f = lcd_front_now();
    if (!f) {
        d_state = DISP_STOCK;
        g_ctrl.disp_state = DISP_STOCK;
        p_dmb();
        return 0;
    }

    d_front = f;
    g_ctrl.disp_front = f;
    d_state = DISP_OWN;
    g_ctrl.disp_state = DISP_OWN;
    p_dmb();

    vis_reapply_all();
    g_ctrl.disp_owns++;
    return 1;
}

void disp_release(void)
{
    if (d_state != DISP_OWN || d_rel_req) {
        return;
    }
    d_rel_t0 = fw_sys_ticks();
    p_dmb();
    d_rel_req = 1u;
    p_dmb();
}

void disp_poll(u32 now)
{
    d_hb = now;
    if (d_state == DISP_OWN && d_rel_req && ((s32)(now - d_rel_t0) >= (s32)DISP_REL_TIMEOUT_MS)) {
        /* Fallback release if firmware GUI did not present within timeout */
        d_state = DISP_RELEASING;
        g_ctrl.disp_state = DISP_RELEASING;
        p_dmb();
        wait_gui();
        u32 f = d_front;
        if (f) {
            buf_clear_osd(f);
        }
        d_front = 0u;
        d_rel_req = 0u;
        p_dmb();
        d_state = DISP_STOCK;
        g_ctrl.disp_front = 0u;
        g_ctrl.disp_state = DISP_STOCK;
        p_dmb();
        vis_reapply_all();
        g_ctrl.disp_rel_timeouts++;
        g_ctrl.disp_releases++;
    }
}

int disp_install(void)
{
    if (d_installed) {
        return 1;
    }
    u8 b_swap[4], b_vis[4], b_src0[4], b_src1[4];
    if (p_enc_branch(GF10_SWAP_SITE, (u32)&gf10_disp_swap_tramp, 0, b_swap) ||
        p_enc_branch(GF10_VIS_SITE, (u32)&disp_vis_hook, 1, b_vis) ||
        p_enc_branch(GF10_SRC_SITE0, (u32)&gf10_disp_src_tramp0, 1, b_src0) ||
        p_enc_branch(GF10_SRC_SITE1, (u32)&gf10_disp_src_tramp1, 1, b_src1)) {
        return -7;
    }
    /* Strict pre-patch signature verification (allows idempotent re-install if postboot1 reloaded) */
    int swap_orig = p_same4(GF10_SWAP_SITE, SWAP_ORIG);
    int vis_orig  = p_same4(GF10_VIS_SITE, VIS_ORIG);
    int src0_orig = p_same4(GF10_SRC_SITE0, SRC_ORIG0);
    int src1_orig = p_same4(GF10_SRC_SITE1, SRC_ORIG1);
    if ((!swap_orig && !p_same4(GF10_SWAP_SITE, b_swap)) || p_peek32(GF10_SWAP_SITE + 0x104u) != GF10_SWAP_LIT) {
        return -1;
    }
    if (!vis_orig && !p_same4(GF10_VIS_SITE, b_vis)) {
        return -2;
    }
    if ((!src0_orig && !p_same4(GF10_SRC_SITE0, b_src0)) || (!src1_orig && !p_same4(GF10_SRC_SITE1, b_src1))) {
        return -3;
    }
    if (p_peek16(GF10_SWAP_WRAPPER) != 0xB538u ||
        p_peek16(GF10_SWAP_WRAPPER + 0x0Eu) != 0xF017u ||
        p_peek16(GF10_SWAP_WRAPPER + 0x10u) != 0xF98Eu) {
        return -4;
    }
    if (p_peek16(GF10_EGL_WAIT_CLIENT & ~1u) != 0xB570u) {
        return -5;
    }
    if (!rec_of_lcd()) {
        return -6;
    }

    d_state = DISP_STOCK;
    d_rel_req = 0u;
    d_front = 0u;
    d_dead = 0u;
    d_gui_in = 0u;
    d_installed = 1u;
    g_ctrl.disp_state = DISP_STOCK;
    p_dmb();

    if (vis_orig)  p_code_patch(GF10_VIS_SITE, b_vis);
    if (src0_orig) p_code_patch(GF10_SRC_SITE0, b_src0);
    if (src1_orig) p_code_patch(GF10_SRC_SITE1, b_src1);
    if (swap_orig) p_code_patch(GF10_SWAP_SITE, b_swap);
    return 1;
}

int disp_ensure_installed(void)
{
    if (d_installed) {
        if (d_state == DISP_STOCK &&
            (p_same4(GF10_SWAP_SITE, SWAP_ORIG) ||
             p_same4(GF10_SRC_SITE0, SRC_ORIG0) ||
             p_same4(GF10_SRC_SITE1, SRC_ORIG1))) {
            d_installed = 0u;
            p_dmb();
        } else {
            return 1;
        }
    }
    return disp_install();
}

void disp_remove(void)
{
    if (!d_installed) {
        return;
    }
    /* Force back to stock if somehow still owned */
    if (d_state != DISP_STOCK) {
        d_state = DISP_RELEASING;
        p_dmb();
        wait_gui();
        if (d_front) {
            buf_clear_osd(d_front);
        }
        d_front = 0u;
        d_rel_req = 0u;
        d_state = DISP_STOCK;
        g_ctrl.disp_front = 0u;
        g_ctrl.disp_state = DISP_STOCK;
        p_dmb();
        vis_reapply_all();
    }
    p_code_restore_raw(GF10_SWAP_SITE, SWAP_ORIG);
    p_code_restore_raw(GF10_SRC_SITE1, SRC_ORIG1);
    p_code_restore_raw(GF10_SRC_SITE0, SRC_ORIG0);
    p_code_restore_raw(GF10_VIS_SITE, VIS_ORIG);
    wait_gui();
    d_installed = 0u;
}
