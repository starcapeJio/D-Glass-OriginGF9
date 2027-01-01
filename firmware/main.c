/*
 * ZPITT / GF10 M4 Hardened SD-Bootable Loader (GF10LDR.BIN) Main Entry & Worker Task.
 *
 * Anti-Brick Protections (100% preserved from M4/M5):
 *   1. 32-byte GF1L header @ 0x00800000 verified by Flash SD boot stub (magic + size + IEEE CRC32).
 *   2. Hot-swap alive guard: gf10ldr_entry checks journal_is_alive() before spawning.
 *   3. Warm-reboot unhook journal (0x0090A800): replays any dead stale patches before installing new ones.
 *   4. Dual DISP. safe-boot check: checked in boot stub, in gf10ldr_entry, AND during worker fw_ready wait.
 *   5. A:\GF10.RUN crash-loop fuse: "starting\n" -> skip + rewrite "skipped\n" (0 hooks, 100% stock!).
 *   6. Runtime GF9 v1.2 4-byte BL LUT hook at 0x002E1802 + fail-closed bad-pack armor.
 *
 * ZPITT Feature Suite:
 *   - Translucent 4-bit AA DIN-1451 HUD with 'ZPITT' branding & 3 opacity levels
 *   - Real-time LUT Strength (0..100%), Film Recipe (Fade / Sat / Warmth / Tint)
 *   - Dual LUT Mix (Main + Sub LUT blend), Favorites Stars & Filter, Mini Preview Bar
 */
#include "m4_shared.h"

extern u8 __bss_start[];
extern u8 __bss_end[];
extern int card_take_reload_pending(void);

/* 32-byte GF1L file header @ 0x00800000 (payload_size & payload_crc32 stamped by build script!) */
__attribute__((section(".ldr_hdr"), used))
const gf10_ldr_hdr_t g_ldr_hdr = {
    .magic         = M4_MAGIC_LDR,
    .version       = 1u,
    .header_size   = M4_HDR_SIZE,
    .payload_size  = 0u, /* stamped post-link */
    .entry_offset  = 0u, /* gf10ldr_entry is at 0x00800020 (offset 0) */
    .payload_crc32 = 0u, /* stamped post-link */
    .flags         = 0u,
    .build_id      = M4_BUILD_ID,
    .reserved      = 0u,
};

/* Fixed 256-byte control & telemetry mailbox @ 0x00800100 */
__attribute__((section(".ctrl"), used))
gf10_m4_ctrl_t g_ctrl = {
    .magic = M4_MAGIC_CTRL,
};

static void m4_worker_task(u32 exinf);

static const T_CTSK g_worker_ctsk = {
    .tskatr  = 0x00000002u,            /* TA_ACT: auto-start */
    .exinf   = M4_CTRL_VA,
    .task    = 0u,                     /* filled dynamically with Thumb bit 0 */
    .itskpri = GF10_WORKER_PRIO_SAFE,  /* 150: strictly above IDLE (176..179), below UI (102) */
    .stksz   = M4_STACK_SIZE,          /* 16 KiB */
    .stk     = M4_STACK_VA,            /* 0x0080C000..0x0080FFFF */
};

/* Entry point @ 0x00800020 (called in Thumb mode by Flash SD Boot Stub or M4 USB tool) */
__attribute__((section(".text.entry"), used))
s32 gf10ldr_entry(void *arg)
{
    (void)arg;

    /* 1. Never spawn a second worker if one is already alive */
    if (journal_is_alive()) {
        return 1;
    }

    /* 2. Replay any stale warm-reboot journal entries (covers USB-direct load path too) */
    int uh = journal_replay_if_dead();

    /* 3. Secondary Safe-Boot Key check right at entry (before touching BSS/RTOS) */
    if (p_peek32(GF10_RAW_KEYS_VA) & GF10_K_DISP) {
        g_ctrl.x800000_exec_magic = M4_MAGIC_EXEC;
        g_ctrl.boot_stage = BOOT_STAGE_SAFE_KEY;
        g_ctrl.unhook_on_entry = (uh > 0) ? (u32)uh : 0u;
        p_dmb();
        return -100;
    }

    /* 4. Clear BSS (g_ctrl is in .ctrl, NOT .bss!) */
    for (u8 *p = __bss_start; p < __bss_end; p++) {
        *p = 0u;
    }

    g_ctrl.x800000_exec_magic = M4_MAGIC_EXEC;
    g_ctrl.spawn_ticks = fw_sys_ticks();
    g_ctrl.boot_stage = BOOT_STAGE_ENTRY;
    g_ctrl.unhook_on_entry = (uh > 0) ? (u32)uh : 0u;
    g_ctrl.spawn_done = 1u;

    u32 task_fn = ((u32)&m4_worker_task) | 1u;
    T_CTSK pk = g_worker_ctsk;
    pk.task = task_fn;
    s32 tid = fw_acre_tsk(&pk);
    g_ctrl.worker_tid = tid;
    if (tid > 0) {
        journal_begin(tid, task_fn);
    }
    p_dmb();
    return tid;
}

/* ---- Interactive ZPITT LUT Menu State ---- */
static u32 s_cursor;
static u32 s_saved_lut;
static u32 s_pre_open_lut;
static u32 s_last_nonzero;
static int s_menu_open;
extern int shelf_front_changed(u32 fb);
static int s_dirty;
/* 1 shelf, 2 live mini, 3 profile, 4..14 committed load sequence */
static u32 load_tick;
static u8 s_shelf;
static u8 s_shelf_cat;
u8 preset,pick;
static u8 last_preset[65],pre_preset;
static u32 toast;
extern int custom_io(u8,u8,zpitt_cfg_t*,int);
static u8  s_tab;
static u8  s_sub_cursor;
static u8  s_ab_native;
static zpitt_cfg_t s_cfg;
static zpitt_cfg_t s_pre_open_cfg;
/* Callers only supply literals. No transient text is retained here. */
static const char *s_status_msg;
static void set_status(const char *msg) { s_status_msg = msg; }

static void set_pack_error_status(void)
{
    switch (g_ctrl.fail_stage) {
    case 8u: set_status("未检测到SD卡 - 原厂格调"); break;
        case 1u: set_status("缺少 GF9LUTS.BIN - 原厂"); break;
    case 2u: set_status("LUT包损坏: 文件头过短"); break;
    case 3u: set_status("LUT包损坏: 格式无效"); break;
    case 4u: set_status("LUT包损坏: 头校验错"); break;
    case 5u: set_status("LUT包损坏: 文件不完整"); break;
    case 6u: set_status("LUT包损坏: 总校验错"); break;
    case 7u: set_status("LUT包损坏: 单表校验错"); break;
    default: set_status(""); break;
    }
}

static void sanitize_cfg_against_pack(void)
{
    if (g_ctrl.pack_ready != M4_MAGIC_RDY1 || g_ctrl.pack_count == 0u) {
        s_cfg.mix_idx = 0u;
        s_cfg.mix_pct = 0u;
        return;
    }
    if (s_cfg.mix_idx > g_ctrl.pack_count) {
        s_cfg.mix_idx = 0u;
        s_cfg.mix_pct = 0u;
    }
}

static void apply_active_lut(u32 idx)
{
    if (g_ctrl.pack_ready != M4_MAGIC_RDY1 || idx > g_ctrl.pack_count) {
        idx = 0u;
    }
    if(s_menu_open && s_shelf==1 && idx!=g_ctrl.active_lut_idx && idx<=64){
        preset=last_preset[idx];
        if(!preset || !custom_io(idx,preset,&s_cfg,0)){
            preset=0;s_cfg.strength_pct=100;
            p_memset(&s_cfg.fade,0,4);p_memset(&s_cfg.contrast,0,5);
        }
    }
    if (idx == 0u) {
        lut_synth_clear();
        g_ctrl.active_lut_idx = 0u;
    } else {
        /* Synthesize ping-pong override BEFORE publishing active_lut_idx if needed */
        lut_synth_update(idx, &s_cfg);
        g_ctrl.active_lut_idx = idx;
        s_last_nonzero = idx;
        g_ctrl.last_nonzero_lut = idx;
    }
    p_dmb();
}

static void refresh_live_synth(void)
{
    if (!s_ab_native && g_ctrl.active_lut_idx > 0u) {
        lut_synth_update(g_ctrl.active_lut_idx, &s_cfg);
    }
}

/* Both automatic and manual reload follow exactly the same transition. */
static int reload_pack(void)
{
    menu_ui_reset_cache();
    u32 ready = g_ctrl.pack_ready, prior = g_ctrl.pay_crc_calc;
    int rc = sdpack_load_luts();
    sanitize_cfg_against_pack();
    if (rc || ready != M4_MAGIC_RDY1 || prior != g_ctrl.pay_crc_calc) {
        p_memset(last_preset,0,sizeof(last_preset));preset=pick=0;
        s_saved_lut = s_last_nonzero = s_cursor = s_pre_open_lut = 0u;
        g_ctrl.last_saved_lut = g_ctrl.last_nonzero_lut = 0u;
        g_ctrl.cfg_loaded = 0;
        s_ab_native = 0;
        clear_pack_fields(&s_cfg);
        clear_pack_fields(&s_pre_open_cfg);
        apply_active_lut(0u);
    } else {
        refresh_live_synth();
    }
    g_ctrl.menu_cursor = s_cursor;
    if (s_menu_open) {
        if (rc) set_pack_error_status();
        else set_status("已重新加载SD卡LUT包");
        s_dirty = 1;
    }
    return rc;
}

static int commit_settings(u32 index)
{
    if(index<=64)s_cfg.pad_rsv[0]=last_preset[index];
    int rc = settings_save(&s_cfg, index, s_last_nonzero);
    g_ctrl.cfg_last_rc = rc;
    if (!rc) {
        s_saved_lut = index;
        g_ctrl.last_saved_lut = index;
    }
    return rc;
}

/* Step forward/backward through visible LUT list (respecting fav_only filter) */
static u32 step_shelf_lut(u32 cur, int dir)
{
    u32 max_idx = (g_ctrl.pack_ready == M4_MAGIC_RDY1) ? g_ctrl.pack_count : 0u;
    if (max_idx == 0u) {
        return 0u;
    }
    u8 list[GF10LUTS_MAX_ENTRIES + 1u];
    u32 n = shelf_visible(list, &s_cfg, max_idx, s_shelf_cat);
    if (n == 0u) {
        return 0u;
    }
    u32 pos = 0u;
    int found = 0;
    for (u32 i = 0u; i < n; i++) {
        if (list[i] == cur) {
            pos = i;
            found = 1;
            break;
        }
    }
    if (!found) {
        return (dir > 0) ? list[0] : list[n - 1u];
    }
    if (n == 1u) {
        return list[0];
    }
    if (dir > 0) {
        pos = (pos + 1u >= n) ? 0u : (pos + 1u);
    } else {
        pos = (pos == 0u) ? (n - 1u) : (pos - 1u);
    }
    return list[pos];
}

static u32 step_visible_lut(u32 cur, int dir)
{
    if (s_shelf) {
        return step_shelf_lut(cur, dir);
    }
    u32 max_idx = (g_ctrl.pack_ready == M4_MAGIC_RDY1) ? g_ctrl.pack_count : 0u;
    if (max_idx == 0u) {
        return 0u;
    }
    u8 list[GF10LUTS_MAX_ENTRIES + 1u];
    u32 n = ui_visible(list, &s_cfg, max_idx);
    if (n <= 1u) {
        return 0u;
    }
    u32 pos = 0u;
    int found = 0;
    for (u32 i = 0u; i < n; i++) {
        if (list[i] == cur) {
            pos = i;
            found = 1;
            break;
        }
    }
    if (!found) {
        return (dir > 0) ? list[1] : list[n - 1u];
    }
    if (dir > 0) {
        pos = (pos + 1u >= n) ? 0u : (pos + 1u);
    } else {
        pos = (pos == 0u) ? (n - 1u) : (pos - 1u);
    }
    return list[pos];
}

/* Pick the first visible shelf entry in a category (or keep the current
 * film if it already belongs to the new category). */
static void shelf_enter_category(u8 cat)
{
    u32 max_idx = (g_ctrl.pack_ready == M4_MAGIC_RDY1) ? g_ctrl.pack_count : 0u;
    if (cat >= GF10_SC_COUNT || !shelf_category_active(cat, &s_cfg, max_idx)) {
        cat = GF10_SC_ALL;
    }
    s_shelf_cat = cat;
    

    u8 list[GF10LUTS_MAX_ENTRIES + 1u];
    u32 n = shelf_visible(list, &s_cfg, max_idx, cat);
    int keep = 0;
    for (u32 i = 0u; i < n; i++) {
        if (list[i] == s_cursor) {
            keep = 1;
            break;
        }
    }
    if (!keep || (s_cursor == 0u && cat != GF10_SC_ALL)) {
        u32 next = 0u;
        if (cat == GF10_SC_ALL) {
            next = (n > 1u) ? list[1] : 0u;
        } else {
            next = (n > 0u) ? list[0] : 0u;
        }
        s_cursor = next;
        g_ctrl.menu_cursor = s_cursor;
        s_ab_native = 0u;
        apply_active_lut(s_cursor);
    }
    s_dirty = 1;
}

/* Fn1 in the full-screen film shelf cycles through the available categories. */
static void shelf_cycle_category(void)
{
    u32 max_idx = (g_ctrl.pack_ready == M4_MAGIC_RDY1) ? g_ctrl.pack_count : 0u;
    u8 cur = s_shelf_cat;
    if (cur >= GF10_SC_COUNT || !shelf_category_active(cur, &s_cfg, max_idx)) {
        cur = GF10_SC_ALL;
    }
    u8 next = cur;
    for (u8 step = 1u; step < GF10_SC_COUNT; step++) {
        u8 cat = (u8)((cur + step) % GF10_SC_COUNT);
        if (shelf_category_active(cat, &s_cfg, max_idx)) {
            next = cat;
            break;
        }
    }
    shelf_enter_category(next);
    set_status("");
}

static void ensure_disp_ready(void)
{
    if (!disp_installed() || p_peek32(GF10_SWAP_SITE) == 0xB5704A40u) {
        s32 r_disp = disp_ensure_installed();
        g_ctrl.disp_install_rc = r_disp;
        if (r_disp > 0) {
            g_ctrl.hooks_mask |= (1u << 2);
            p_dmb();
        }
    }
}

static void open_menu_now(void)
{
    if (s_menu_open) {
        return;
    }
    ensure_disp_ready();
    if (!disp_own()) {
        key_set_menu_open(0);
        key_clear_queue();
        return;
    }
    pick=0;toast=0;
    s_pre_open_lut = g_ctrl.active_lut_idx;
    pre_preset=s_pre_open_lut<=64?last_preset[s_pre_open_lut]:0;
    s_pre_open_cfg = s_cfg;
    s_shelf = 0;
    s_shelf_cat = GF10_SC_ALL;
    s_cursor = g_ctrl.active_lut_idx;
    s_tab = ZP_TAB_LUT;
    s_sub_cursor = 0u;
    s_ab_native = 0u;

    if (g_ctrl.pack_ready != M4_MAGIC_RDY1 || s_cursor > g_ctrl.pack_count) {
        s_cursor = 0u;
    }
    if (g_ctrl.pack_ready != M4_MAGIC_RDY1) {
        set_pack_error_status();
    } else if (!card_is_present()) {
        set_status("SD卡已拔出 (仅内存生效)");
    } else if (g_ctrl.fuse_state == FUSE_PREV_SKIPPED) {
        set_status("提示: 上次启动异常已跳过");
    } else {
        set_status("");
    }
    menu_ui_reset_cache();
    s_menu_open = 1;
    s_dirty = 1;
    key_set_menu_open(1);
    g_ctrl.menu_open = 1u;
    g_ctrl.menu_opens++;
    g_ctrl.menu_cursor = s_cursor;
}

/* close_mode: 0 = cancel/revert, 1 = confirm & save CFG, 2 = keep active & exit fast (shutter) */
static void close_menu_now(int close_mode)
{
    if (!s_menu_open) {
        return;
    }
    if(s_shelf>=4 && s_shelf<=14) close_mode=2;
    if (close_mode == 1) {
        u32 cur = g_ctrl.active_lut_idx;
        if (cur > 0u) {
            s_last_nonzero = cur;
            g_ctrl.last_nonzero_lut = cur;
        }
        if (commit_settings(cur)) {
            set_status("未保存 - SD卡");
            s_dirty = 1;
            return;
        }
        if(s_shelf && s_shelf!=2 && cur==s_cursor){
            s_shelf=4;
            load_tick=fw_sys_ticks();
            s_dirty=1;
            return;
        }
    } else if (close_mode == 2) {
        u32 cur = g_ctrl.active_lut_idx;
        if (cur > 0u) {
            s_last_nonzero = cur;
            g_ctrl.last_nonzero_lut = cur;
        }
    } else {
        s_shelf=0;
        if(s_pre_open_lut<=64)last_preset[s_pre_open_lut]=pre_preset;
        s_cfg = s_pre_open_cfg;
        apply_active_lut(s_pre_open_lut);
    }

    s_ab_native = 0u;
    s_shelf=0;pick=0;toast=0;
    s_menu_open = 0;
    s_dirty = 0;
    menu_ui_reset_cache();
    g_ctrl.menu_open = 0u;
    g_ctrl.menu_closes++;
    key_set_menu_open(0);
    key_clear_queue();

    if (disp_owned()) {
        disp_release();
        ui_request_redraw();
    }
}

static void adjust_strength(int delta)
{
    int v = (int)s_cfg.strength_pct + delta;
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    s_cfg.strength_pct = (u8)v;
    s_ab_native = 0u;
    if (s_cursor > 0u) {
        apply_active_lut(s_cursor);
    }
    s_dirty = 1;
}

static void toggle_fav_filter(void)
{
    s_cfg.fav_only = s_cfg.fav_only ? 0u : 1u;
    if (s_cfg.fav_only && s_cursor > 0u && !zpitt_fav_get(&s_cfg, s_cursor)) {
        u32 next = step_visible_lut(0u, 1);
        s_cursor = next;
        g_ctrl.menu_cursor = s_cursor;
        if (!s_ab_native) {
            apply_active_lut(s_cursor);
        }
    }
    set_status(s_cfg.fav_only ? "筛选: 仅显示星标收藏" : "筛选: 显示全部滤镜");
    s_dirty = 1;
}

static void handle_tone_adjust(int dir)
{
    int8_t *fields[5] = {
        &s_cfg.contrast,
        &s_cfg.highlights,
        &s_cfg.shadows,
        &s_cfg.whites,
        &s_cfg.blacks
    };
    if (s_sub_cursor >= 5u) return;
    int v = (int)(*fields[s_sub_cursor]) + dir;
    if (v < -5) v = -5;
    if (v > 5) v = 5;
    *fields[s_sub_cursor] = (int8_t)v;
    s_ab_native = 0u;
    if (s_cursor > 0u) {
        apply_active_lut(s_cursor);
    }
    set_status("");
    s_dirty = 1;
}

static void handle_tune_adjust(int dir)
{
    int v;
    switch (s_sub_cursor) {
    case 0u: /* Strength 0..100 step 10 */
        adjust_strength(dir * 10);
        set_status("");
        return;
    case 1u: /* Fade 0..10 */
        v = (int)s_cfg.fade + dir;
        if (v < 0) v = 0;
        if (v > 10) v = 10;
        s_cfg.fade = (int8_t)v;
        break;
    case 2u: /* Saturation -5..+5 */
        v = (int)s_cfg.sat + dir;
        if (v < -5) v = -5;
        if (v > 5) v = 5;
        s_cfg.sat = (int8_t)v;
        break;
    case 3u: /* Warmth -5..+5 */
        v = (int)s_cfg.temp + dir;
        if (v < -5) v = -5;
        if (v > 5) v = 5;
        s_cfg.temp = (int8_t)v;
        break;
    case 4u: /* Tint -5..+5 */
        v = (int)s_cfg.tint + dir;
        if (v < -5) v = -5;
        if (v > 5) v = 5;
        s_cfg.tint = (int8_t)v;
        break;
    case 5u: /* Menu Opacity 0..2 */
        v = (int)s_cfg.ui_opacity + dir;
        if (v < 0) v = 0;
        if (v > 2) v = 2;
        s_cfg.ui_opacity = (u8)v;
        set_status(v == 0 ? "透明度: 高透 (45%)" : (v == 1 ? "透明度: 磨砂 (60%)" : "透明度: 实色 (82%)"));
        s_dirty = 1;
        return;
    default:
        return;
    }
    s_ab_native = 0u;
    if (s_cursor > 0u) {
        apply_active_lut(s_cursor);
    }
    set_status("");
    s_dirty = 1;
}

static void handle_mix_adjust(int dir)
{
    u32 max_idx = (g_ctrl.pack_ready == M4_MAGIC_RDY1) ? g_ctrl.pack_count : 0u;
    if (s_sub_cursor == 0u) {
        /* Sub LUT selector: 0 (OFF) .. max_idx */
        if (max_idx == 0u) return;
        int v = (int)s_cfg.mix_idx + dir;
        if (v < 0) v = (int)max_idx;
        if (v > (int)max_idx) v = 0;
        u8 prev = s_cfg.mix_idx;
        s_cfg.mix_idx = (u8)v;
        if (v == 0) {
            s_cfg.mix_pct = 0u;
        } else if (prev == 0u && s_cfg.mix_pct == 0u) {
            s_cfg.mix_pct = 30u; /* instant visible blend on pick */
        }
        s_ab_native = 0u;
        if (s_cursor > 0u) apply_active_lut(s_cursor);
        set_status("");
        s_dirty = 1;
    } else if (s_sub_cursor == 1u) {
        /* Mix Ratio 0..100 step 10 */
        int v = (int)s_cfg.mix_pct + dir * 10;
        if (v < 0) v = 0;
        if (v > 100) v = 100;
        s_cfg.mix_pct = (u8)v;
        if (v > 0 && s_cfg.mix_idx == 0u && max_idx > 0u) {
            s_cfg.mix_idx = (s_cursor == 1u && max_idx >= 2u) ? 2u : 1u;
        }
        s_ab_native = 0u;
        if (s_cursor > 0u) apply_active_lut(s_cursor);
        set_status("");
        s_dirty = 1;
    } else if (s_sub_cursor == 2u) {
        toggle_fav_filter();
    }
}

static void handle_menu_key(u32 k)
{
    if (k == KEY_EV_OPEN_MENU || k == KEY_EV_SHELF) {
        if(s_menu_open) return;
        open_menu_now();
        if (k == KEY_EV_SHELF) {
            s_shelf = 1u;preset=last_preset[s_cursor];
            u8 cat = GF10_SC_ALL;
            if (s_cfg.fav_only && zpitt_fav_count(&s_cfg, g_ctrl.pack_count) > 0u) {
                cat = GF10_SC_FAV;
            }
            shelf_enter_category(cat);
        }
        return;
    }
    if (!s_menu_open) {
        return;
    }

    u32 max_idx = (g_ctrl.pack_ready == M4_MAGIC_RDY1) ? g_ctrl.pack_count : 0u;


    if(k&(GF10_K_HALF|GF10_K_FULL)){pick=0;close_menu_now(2);return;}
    if(pick){
        if(k&GF10_K_MENU){
            if(custom_io(s_cursor,pick,&s_cfg,1)){
                last_preset[s_cursor]=preset=pick;set_status(pick==1?"C1 已保存":pick==2?"C2 已保存":"C3 已保存");
            }else set_status("SD / SAVE ERROR");
            pick=0;
        }else if(k&(GF10_K_QMENU_FN2|GF10_K_DISP)){pick=0;set_status("");}
        else if(k&(GF10_K_UP|GF10_K_LEFT))pick=pick==1?3:pick-1;
        else if(k&(GF10_K_DOWN|GF10_K_RIGHT))pick=pick%3+1;
        s_dirty=1;return;
    }
    if(s_shelf>=15){
        if(k&(GF10_K_DISP|GF10_K_QMENU_FN2)){s_shelf=1;s_tab=0;set_status("");s_dirty=1;return;}
        if(s_shelf!=SHELF_EDIT)return;
        if(k&GF10_K_FN1){s_tab=3-s_tab;s_sub_cursor=0;s_dirty=1;return;}
        if(k&(GF10_K_PLAY|GF10_K_MOVIE))return;
    }else if(s_shelf>=4){
        if(k&GF10_K_DISP)close_menu_now(2);
        return;
    }
    if(s_shelf==1){
        toast=0;set_status("");
        if(k&GF10_K_QMENU_FN2){close_menu_now(0);return;}
        if(k&(GF10_K_UP|GF10_K_DOWN)){
            if(!s_cursor){set_status("请按 <  > 切换有效胶卷");toast=fw_sys_ticks()|1u;}
            else if(k&GF10_K_DOWN){
                s_shelf=15;s_tab=2;s_sub_cursor=0;load_tick=fw_sys_ticks();
            }else{
                u8 n=(preset+1)%4;
                if(!n || custom_io(s_cursor,n,&s_cfg,0)){
                    if(!n){s_cfg.strength_pct=100;p_memset(&s_cfg.fade,0,4);p_memset(&s_cfg.contrast,0,5);}
                    last_preset[s_cursor]=preset=n;refresh_live_synth();
                }else set_status("SD / PRESET ERROR");
            }
            s_dirty=1;return;
        }
        if(k&GF10_K_LEFT)k=KEY_EV_DIAL_PREV;
        if(k&GF10_K_RIGHT)k=KEY_EV_DIAL_NEXT;
    }
    if(s_shelf<=2 && s_shelf && (k&(GF10_K_DISP|GF10_K_QMENU_FN2)))k=GF10_K_PLAY;
    if((k&GF10_K_FN3) && s_cursor && (s_tab==1||s_tab==2) && (s_shelf==SHELF_EDIT||!s_cfg.mini_mode)){
        pick=last_preset[s_cursor];if(!pick)pick=1;
        s_dirty=1;return;
    }
    if (s_shelf && (k & GF10_K_PLAY)) {
        s_shelf = s_shelf == 2 ? 1 : 2;
        s_dirty = 1;
        return;
    }
    if (s_shelf && s_shelf != 2u && (k & GF10_K_FN1)) {
        shelf_cycle_category();
        return;
    }
    if (s_shelf == 2u && (k & GF10_K_FN1)) {
        s_shelf = 0;
        s_cfg.mini_mode = 0;
    }
    /* Global actions available in every mode & tab */
    if (k & (GF10_K_HALF | GF10_K_FULL)) {
        close_menu_now(2);
        return;
    }
    if (k & GF10_K_DISP) {
        close_menu_now(0);
        return;
    }
    if (k & GF10_K_MENU) {
        close_menu_now(1);
        return;
    }
    if (k & GF10_K_PLAY) {
        s_cfg.mini_mode = s_cfg.mini_mode ? 0u : 1u;
        set_status(s_cfg.mini_mode ? "已进入极简预览模式" : "");
        s_dirty = 1;
        return;
    }
    if (k & GF10_K_QMENU_FN2) {
        /* Instant A/B Compare: Native Photo Style <-> Active ZPITT LUT + Recipe */
        if (max_idx > 0u) {
            if (!s_ab_native && g_ctrl.active_lut_idx > 0u) {
                s_ab_native = 1u;
                lut_synth_clear();
                g_ctrl.active_lut_idx = 0u;
                p_dmb();
                set_status("原厂对比: 当前显示原厂格调");
            } else if (s_ab_native) {
                s_ab_native = 0u;
                u32 target = (s_cursor >= 1u && s_cursor <= max_idx) ? s_cursor :
                             ((s_last_nonzero >= 1u && s_last_nonzero <= max_idx) ? s_last_nonzero : 1u);
                s_cursor = target;
                g_ctrl.menu_cursor = s_cursor;
                apply_active_lut(s_cursor);
                set_status("已恢复滤镜");
            } else {
                u32 target = (s_last_nonzero >= 1u && s_last_nonzero <= max_idx) ? s_last_nonzero : 1u;
                s_cursor = target;
                g_ctrl.menu_cursor = s_cursor;
                apply_active_lut(s_cursor);
                set_status("已恢复滤镜");
            }
            s_dirty = 1;
        }
        return;
    }
    if (k & GF10_K_FN1) {
        if (s_cfg.mini_mode) {
            s_cfg.mini_mode = 0u;
        }
        s_tab = (u8)((s_tab + 1u) % 4u);
        s_sub_cursor = 0u;
        set_status("");
        s_dirty = 1;
        return;
    }
    if (s_shelf && s_shelf != 2u && (k & GF10_K_MOVIE)) {
        if (s_shelf_cat == GF10_SC_FAV) {
            shelf_enter_category(GF10_SC_ALL);
            set_status("");
        } else if (zpitt_fav_count(&s_cfg, max_idx) > 0u) {
            shelf_enter_category(GF10_SC_FAV);
            set_status("");
        } else {
            set_status("暂无星标收藏");
            s_dirty = 1;
        }
        return;
    }
    if (k & GF10_K_MOVIE) {
        toggle_fav_filter();
        return;
    }
    if (k & GF10_K_FN3) {
        if ((s_shelf!=SHELF_EDIT && s_cfg.mini_mode) || s_tab == ZP_TAB_LUT) {
            if (s_cursor >= 1u && s_cursor <= max_idx) {
                zpitt_fav_toggle(&s_cfg, s_cursor);
                int on = zpitt_fav_get(&s_cfg, s_cursor);
                set_status(on ? "已加入星标收藏" : "已取消星标收藏");toast=fw_sys_ticks()|1u;
                if (!on && (s_shelf ? s_shelf_cat==GF10_SC_FAV : s_cfg.fav_only)) {
                    if (s_shelf && s_shelf_cat == GF10_SC_FAV &&
                        zpitt_fav_count(&s_cfg, max_idx) == 0u) {
                        s_shelf_cat = GF10_SC_ALL;
                        s_cfg.fav_only = 0u;
                    } else {
                        s_cursor = step_visible_lut(0u, 1);
                        g_ctrl.menu_cursor = s_cursor;
                        if (!s_ab_native) apply_active_lut(s_cursor);
                    }
                }
                s_dirty = 1;
            }
        } else if (s_tab == ZP_TAB_TONE) {
            s_cfg.contrast = 0;
            s_cfg.highlights = 0;
            s_cfg.shadows = 0;
            s_cfg.whites = 0;
            s_cfg.blacks = 0;
            refresh_live_synth();
            set_status("影调曲线已重置为默认");
            s_dirty = 1;
        } else if (s_tab == ZP_TAB_TUNE) {
            s_cfg.strength_pct = 100u;
            s_cfg.fade = 0;
            s_cfg.sat = 0;
            s_cfg.temp = 0;
            s_cfg.tint = 0;
            refresh_live_synth();
            set_status("胶片调色已重置为默认");
            s_dirty = 1;
        } else if (s_tab == ZP_TAB_MIX) {
            s_cfg.mix_idx = 0u;
            s_cfg.mix_pct = 0u;
            refresh_live_synth();
            set_status("双LUT混色已清除");
            s_dirty = 1;
        }
        return;
    }

    /* Mode/Tab-specific D-pad & Dial controls */
    if ((s_shelf!=SHELF_EDIT && s_cfg.mini_mode) || s_tab == ZP_TAB_LUT) {
        if ((k & GF10_K_UP) || k == KEY_EV_DIAL_PREV) {
            if (max_idx > 0u) {
                s_ab_native = 0u;
                s_cursor = step_visible_lut(s_cursor, -1);
                g_ctrl.menu_cursor = s_cursor;
                set_status("");
                apply_active_lut(s_cursor);
                s_dirty = 1;
            }
            return;
        }
        if ((k & GF10_K_DOWN) || k == KEY_EV_DIAL_NEXT) {
            if (max_idx > 0u) {
                s_ab_native = 0u;
                s_cursor = step_visible_lut(s_cursor, 1);
                g_ctrl.menu_cursor = s_cursor;
                set_status("");
                apply_active_lut(s_cursor);
                s_dirty = 1;
            }
            return;
        }
        if (k & GF10_K_LEFT) {
            adjust_strength(-10);
            set_status("");
            return;
        }
        if (k & GF10_K_RIGHT) {
            adjust_strength(10);
            set_status("");
            return;
        }
    } else if (s_tab == ZP_TAB_TONE) {
        if (k & GF10_K_UP) {
            s_sub_cursor = (s_sub_cursor == 0u) ? 4u : (u8)(s_sub_cursor - 1u);
            s_dirty = 1;
            return;
        }
        if (k & GF10_K_DOWN) {
            s_sub_cursor = (s_sub_cursor >= 4u) ? 0u : (u8)(s_sub_cursor + 1u);
            s_dirty = 1;
            return;
        }
        if ((k & GF10_K_LEFT) || k == KEY_EV_DIAL_PREV) {
            handle_tone_adjust(-1);
            return;
        }
        if ((k & GF10_K_RIGHT) || k == KEY_EV_DIAL_NEXT) {
            handle_tone_adjust(1);
            return;
        }
    } else if (s_tab == ZP_TAB_TUNE) {
        if (k & GF10_K_UP) {
            s_sub_cursor = (s_sub_cursor == 0u) ? 5u : (u8)(s_sub_cursor - 1u);
            s_dirty = 1;
            return;
        }
        if (k & GF10_K_DOWN) {
            s_sub_cursor = (s_sub_cursor >= 5u) ? 0u : (u8)(s_sub_cursor + 1u);
            s_dirty = 1;
            return;
        }
        if ((k & GF10_K_LEFT) || k == KEY_EV_DIAL_PREV) {
            handle_tune_adjust(-1);
            return;
        }
        if ((k & GF10_K_RIGHT) || k == KEY_EV_DIAL_NEXT) {
            handle_tune_adjust(1);
            return;
        }
    } else if (s_tab == ZP_TAB_MIX) {
        if (k & GF10_K_UP) {
            s_sub_cursor = (s_sub_cursor == 0u) ? 2u : (u8)(s_sub_cursor - 1u);
            s_dirty = 1;
            return;
        }
        if (k & GF10_K_DOWN) {
            s_sub_cursor = (s_sub_cursor >= 2u) ? 0u : (u8)(s_sub_cursor + 1u);
            s_dirty = 1;
            return;
        }
        if ((k & GF10_K_LEFT) || k == KEY_EV_DIAL_PREV) {
            handle_mix_adjust(-1);
            return;
        }
        if ((k & GF10_K_RIGHT) || k == KEY_EV_DIAL_NEXT) {
            handle_mix_adjust(1);
            return;
        }
    }
}

static void install_all_hooks(void)
{
    u32 mask = 0u;

    s32 r_ui = ui_hook_install();
    g_ctrl.ui_install_rc = r_ui;
    if (r_ui > 0) mask |= (1u << 1);

    s32 r_disp = disp_install();
    g_ctrl.disp_install_rc = r_disp;
    if (r_disp > 0) mask |= (1u << 2);

    s32 r_key = key_hook_install();
    g_ctrl.key_install_rc = r_key;
    if (r_key > 0) mask |= (1u << 0);

    s32 r_lut = lut_hook_install();
    g_ctrl.lut_install_rc = r_lut;
    if (r_lut > 0) mask |= (1u << 3);

    g_ctrl.hooks_mask = mask;
    p_dmb();
}

static void remove_all_hooks(void)
{
    if (s_menu_open) {
        close_menu_now(0);
    }
    for (int i = 0; i < 40 && disp_state() != DISP_STOCK; i++) {
        key_heartbeat_reset();
        disp_alive();
        disp_poll(fw_sys_ticks());
        fw_dly_tsk(20u);
    }

    lut_synth_clear();
    lut_hook_remove();
    key_hook_remove();
    disp_remove();
    ui_hook_remove();
    g_ctrl.hooks_mask = 0u;
    p_dmb();
}

static void load_sd_and_cfg_on_boot(void)
{
    zpitt_cfg_defaults(&s_cfg);
    int rc = sdpack_load_luts();
    if (rc == 0) {
        u32 index = 0, last = 0;
        int loaded = settings_load(&s_cfg, &index, &last);
        if(!loaded && index<=64 && s_cfg.pad_rsv[0]<4)last_preset[index]=s_cfg.pad_rsv[0];
        g_ctrl.cfg_last_rc = loaded;
        sanitize_cfg_against_pack();
        s_last_nonzero = last;
        g_ctrl.last_nonzero_lut = last;
        s_saved_lut = index;
        g_ctrl.last_saved_lut = index;
        apply_active_lut(index);
    } else {
        s_saved_lut = 0u;
        g_ctrl.last_saved_lut = 0u;
        apply_active_lut(0u);
    }
}

static int fw_is_ready(void)
{
    if (p_peek32(GF10_PB1_TEXT_BASE) != 0x44414F4Cu) { /* "LOAD" in postboot1 */
        return 0;
    }
    u32 app = p_peek32(GF10_UI_APP);
    if (app != 1u) {
        return 0;
    }
    /* Verify SWAP_SITE holds stock bytes AND LCD EGL surface record is initialized */
    if (p_peek32(GF10_SWAP_SITE) != 0xB5704A40u) {
        return 0;
    }
    return disp_lcd_ready();
}

/* Service USB mailbox commands; returns 1 if STOP_UNHOOK requested */
static int service_mailbox(int active_mode)
{
    u32 seq = g_ctrl.cmd_seq;
    if (seq == g_ctrl.cmd_ack_seq) {
        return 0;
    }
    u32 cmd = g_ctrl.cmd;
    s32 st = 0;

    if (cmd == M4_CMD_STOP_UNHOOK) {
        if (active_mode) {
            remove_all_hooks();
        }
        lut_synth_clear();
        g_ctrl.active_lut_idx = 0u;
        g_ctrl.pack_ready = 0u;
        g_ctrl.cmd_status = 0;
        g_ctrl.worker_alive = M4_MAGIC_STOP;
        journal_end_clean();
        p_dmb();
        g_ctrl.cmd_ack_seq = seq;
        return 1;
    }

    if (!active_mode) {
        st = -10; /* Inert mode (SAFE_KEY or FUSE_SKIPPED): hooks not installed */
    } else if (cmd == M4_CMD_RELOAD_SD) {
        st = reload_pack();
    } else if (cmd == M4_CMD_OPEN_MENU) {
        open_menu_now();
        st = s_menu_open ? 0 : -1;
    } else if (cmd == M4_CMD_CLOSE_MENU) {
        close_menu_now(0);
        st = 0;
    } else if (cmd == M4_CMD_SET_LUT) {
        u32 idx = g_ctrl.cmd_arg;
        if (g_ctrl.pack_ready != M4_MAGIC_RDY1 || idx > g_ctrl.pack_count) {
            st = -2;
        } else {
            apply_active_lut(idx);
            s_cursor = idx;
            g_ctrl.menu_cursor = idx;
            st = commit_settings(idx) ? -3 : 0;
            if (s_menu_open) s_dirty = 1;
        }
    } else {
        st = -1;
    }

    g_ctrl.cmd_status = st;
    p_dmb();
    g_ctrl.cmd_ack_seq = seq;
    return 0;
}

static void m4_worker_task(u32 exinf)
{
    (void)exinf;
    g_ctrl.worker_alive = M4_MAGIC_ALIV;
    g_ctrl.boot_stage = BOOT_STAGE_WAIT_FW;
    s_last_nonzero = 1u;
    g_ctrl.last_nonzero_lut = 1u;
    zpitt_cfg_defaults(&s_cfg);
    p_dmb();

    /* ---- Phase 1: Wait for firmware UI + postboot1 ready while continuously watching DISP. ---- */
    u32 stable_ms = (g_ctrl.boot_flags & 1u) ? 20u : 400u;
    u32 safe_hold_ms = (g_ctrl.boot_flags & 1u) ? 20u : 300u;
    u32 stable_since = 0u;
    u32 disp_since = 0u;
    int safe_abort = 0;

    for (;;) {
        u32 now = fw_sys_ticks();
        g_ctrl.worker_heartbeat++;
        g_ctrl.worker_ticks = now;
        g_ctrl.ui_app_now = p_peek32(GF10_UI_APP);
        g_ctrl.ui_screen_now = p_peek16(GF10_UI_SCREEN);
        if (service_mailbox(0)) {
            return;
        }

        u32 rk = p_peek32(GF10_RAW_KEYS_VA);
        g_ctrl.raw_keys = rk;
        if (rk & GF10_K_DISP) {
            if (!disp_since) disp_since = now ? now : 1u;
            if ((u32)(now - disp_since) >= safe_hold_ms) {
                safe_abort = 1;
                break;
            }
        } else {
            disp_since = 0u;
        }

        if (fw_is_ready()) {
            if (!stable_since) stable_since = now ? now : 1u;
            if ((u32)(now - stable_since) >= stable_ms) {
                break;
            }
        } else {
            stable_since = 0u;
        }
        fw_dly_tsk(20u);
    }

    if (safe_abort) {
        g_ctrl.boot_stage = BOOT_STAGE_SAFE_KEY;
        p_dmb();
        for (;;) {
            g_ctrl.worker_heartbeat++;
            g_ctrl.worker_ticks = fw_sys_ticks();
            if (service_mailbox(0)) {
                return;
            }
            fw_dly_tsk(50u);
        }
    }

    /* ---- Phase 2: A:\GF10.RUN Crash-Loop Breaker ---- */
    g_ctrl.boot_stage = BOOT_STAGE_INIT;
    int prev_fuse = run_fuse_read();
    if (prev_fuse == 1) {
        run_fuse_write("skipped\n");
        g_ctrl.fuse_state = FUSE_SKIPPED;
        g_ctrl.boot_stage = BOOT_STAGE_FUSE_SKIPPED;
        p_dmb();
        for (;;) {
            g_ctrl.worker_heartbeat++;
            g_ctrl.worker_ticks = fw_sys_ticks();
            if (service_mailbox(0)) {
                return;
            }
            fw_dly_tsk(50u);
        }
    }

    int wr_rc = run_fuse_write("starting\n");
    if (wr_rc == 0) {
        g_ctrl.fuse_state = (prev_fuse == 2) ? FUSE_PREV_SKIPPED : FUSE_STARTING;
    } else {
        g_ctrl.fuse_state = FUSE_NO_SD_WRITE;
    }

    /* ---- Phase 3: Load SD LUT Pack + CFG & Install All 7 Runtime Hooks ---- */
    load_sd_and_cfg_on_boot();
    install_all_hooks();
    g_ctrl.boot_stage = BOOT_STAGE_RUNNING;
    u32 retry_at=0,art_at=0;
    u8 retries=0,art_tries=0;
    u32 running_t0 = fw_sys_ticks();
    int boot_retry=(g_ctrl.fail_stage==1||g_ctrl.fail_stage==2||g_ctrl.fail_stage==5);
    if(boot_retry)retry_at=(running_t0+350u)|1u;
    int fuse_settled = (wr_rc != 0) ? 1 : 0;
    u32 fuse_settle_ms = (g_ctrl.boot_flags & 2u) ? 80u : 2000u;
    p_dmb();

    /* ---- Phase 4: Main Operational Loop ---- */
    for (;;) {
        key_heartbeat_reset();
        disp_alive();
        u32 now = fw_sys_ticks();
        g_ctrl.worker_heartbeat++;
        g_ctrl.worker_ticks = now;
        g_ctrl.ui_app_now = p_peek32(GF10_UI_APP);
        g_ctrl.ui_screen_now = p_peek16(GF10_UI_SCREEN);

        /* 4A. Settle Crash-Loop Breaker once healthy for 2000 ms */
        if (!fuse_settled && (u32)(now - running_t0) >= fuse_settle_ms) {
            if (card_fs_ready(now)) {
                if (run_fuse_write("ready\n") == 0) {
                    if (g_ctrl.fuse_state != FUSE_PREV_SKIPPED) {
                        g_ctrl.fuse_state = FUSE_READY;
                    }
                    g_ctrl.boot_stage = BOOT_STAGE_READY;
                    fuse_settled = 1;
                    p_dmb();
                }
            }
        }

        /* 4B. Card hot-swap & auto-reload once card returns and settles */
        if(card_fs_ready(now)){
            int newly=card_take_reload_pending();
            if(newly || (retry_at && (s32)(now-retry_at)>=0)){
                if(newly){retries=0;boot_retry=0;}
                int rc;
                if(boot_retry && !s_menu_open){
                    load_sd_and_cfg_on_boot();
                    rc=-(int)g_ctrl.fail_stage;
                }else rc=reload_pack();
                retry_at=((rc==-1||rc==-2||rc==-5) && retries++<3)?(now+350u)|1u:0;
            }
        }
        if(!s_menu_open || s_shelf!=1){art_tries=0;art_at=0;}
        if(art_at && (s32)(now-art_at)>=0){art_at=0;s_dirty=1;}

        /* 4B2. Self-heal disp hooks if LCD surface initialized late or postboot1 reloaded on sleep-wake */
        if (!s_menu_open) {
            ensure_disp_ready();
        }

        /* 4C. Service USB mailbox */
        if (service_mailbox(1)) {
            return;
        }

        /* 4D. Drain key events */
        u32 kev = 0u;
        while (key_pop(&kev)) {
            handle_menu_key(kev);
        }
        if (s_menu_open && !key_is_menu_open()) {
            close_menu_now(0);
        }

        /* 4E. Display ownership housekeeping */
        now = fw_sys_ticks();
        disp_poll(now);

        if(toast && (s32)(now-toast)>1500){toast=0;set_status("");s_dirty=1;}
        if(s_menu_open && s_shelf>=4 && s_shelf<SHELF_EDIT && (u32)(now-load_tick)>=(s_shelf==14?96u:s_shelf>=15?24u:32u)){
            if(s_shelf==14) close_menu_now(2);
            else { ++s_shelf; s_dirty=1; load_tick=now; }
        }

        /* 4F. Zero-flicker off-screen band menu rendering */
        if (s_menu_open) {
            if (disp_installed() && !disp_front()) {
                if (disp_own()) {
                    menu_ui_reset_cache();
                    s_dirty = 1;
                }
            }
            u32 fb = disp_front();
            if (fb && (s_dirty || (s_shelf==1 && !art_at && shelf_front_changed(fb)))) {
                zpitt_ui_state_t ui;
                ui.cursor     = s_cursor;
                ui.saved_idx  = s_saved_lut;
                ui.active_idx = g_ctrl.active_lut_idx;
                ui.pack_ready = g_ctrl.pack_ready;
                ui.pack_count = g_ctrl.pack_count;
                ui.tab        = s_tab;
                ui.sub_cursor = s_sub_cursor;
                ui.shelf = s_shelf;
                ui.ab_native  = s_ab_native;
                ui.shelf_cat  = s_shelf_cat;
                ui.cfg        = &s_cfg;
                ui.status_msg = s_status_msg;
                int ok=menu_draw_to_osd(fb,&ui);
                if(!ok && s_shelf==1){
                    if(art_tries++<3)art_at=(now+200u)|1u;
                    else{ui.pack_ready=0;ui.status_msg="SD / ART";menu_draw_to_osd(fb,&ui);art_at=0;art_tries=0;}
                }else{art_at=0;art_tries=0;}
                if(!ok && s_shelf>=4 && s_shelf<SHELF_EDIT){
                    if(s_shelf<15)close_menu_now(2);
                    else {s_shelf=SHELF_EDIT;s_tab=2;set_status("SD / ART");continue;}
                }
                if(s_shelf==4 || s_shelf==15)load_tick=fw_sys_ticks();
                g_ctrl.menu_renders++;
                s_dirty = 0;
            }
            fw_dly_tsk(16u);
        } else {
            fw_dly_tsk(25u);
        }
    }
}
