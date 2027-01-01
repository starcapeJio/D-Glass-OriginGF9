/*
 * GF10 M3 Key Scan Hook & Event Queue (runs in firmware key-scan task at ~100 Hz).
 *
 * Interaction model:
 *   - On Live View shooting screen (UI_APP == 1 && UI_SCREEN == 0x1001):
 *       * Short press of DISP. (< 0.45 s): replayed cleanly to camera on release (normal DISP. cycle!).
 *       * Hold DISP. (>= 45 scans, ~0.45 s): opens our independent LUT Menu (hidden from camera).
 *   - In Playback, Native Menu, Q.MENU, Photo Style menu, etc.:
 *       * 100% pass-through (zero interference with any camera button!).
 *   - While LUT Menu is OPEN:
 *       * All buttons & GF10 dials (+0x28/+0x2C/+0x30) are captured for the menu and hidden from camera.
 *       * Auto-repeat on UP/DOWN after ~0.40 s hold.
 *       * Half-shutter (K_HALF) / Full-shutter (K_FULL): pushes K_HALF to menu (to close cleanly)
 *         and passes control back to camera immediately on release.
 *   - Dead-man Watchdog:
 *       * If worker task stops resetting heartbeat for > 150 scans (~1.5 s), immediately closes menu,
 *         stops hiding keys, and tells disp.c to release screen ownership.
 */
#include "m4_shared.h"

extern void gf10_key_tramp(void);

static const u8 KEY_SITE_ORIG[4] = { 0xFF, 0xF7, 0x9E, 0xFE }; /* bl 0x00130C76 */

#define KEY_Q_LEN      32u
#define HOLD_SCANS     45u     /* ~0.45 s at 100 Hz */
#define REPLAY_SCANS   8u      /* ~80 ms short-tap replay to firmware */
#define WATCHDOG_MAX   150u    /* ~1.5 s dead-man timeout */

static volatile u32 k_installed;
static volatile u32 k_menu_open;
static volatile u32 k_heartbeat;
static volatile u32 k_q[KEY_Q_LEN];
static volatile u32 k_q_head;
static volatile u32 k_q_tail;

static u32 k_prev_raw;
static u32 k_hold_scans;
static u32 k_replay_scans;
static u32 k_wait_release;
static u32 k_rep_scans;
static u32 k_combo_fired, pending, replay;

static void q_push(u32 ev)
{
    u32 h = k_q_head;
    if ((h - k_q_tail) < KEY_Q_LEN) {
        k_q[h & (KEY_Q_LEN - 1u)] = ev;
        p_dmb();
        k_q_head = h + 1u;
    }
}

static int is_live_view_shooting(void)
{
    return (p_peek32(GF10_UI_APP) == 1u && p_peek16(GF10_UI_SCREEN) == 0x1001u);
}

void key_after(u32 *ks)
{
    u32 raw = ks[0];
    g_ctrl.key_scans++;
    g_ctrl.raw_keys = raw;
    g_ctrl.keys_seen |= raw;

    /* Dead-man watchdog: never block camera keys if worker task is gone */
    if (++k_heartbeat > WATCHDOG_MAX) {
        if (k_menu_open) {
            g_ctrl.watchdog_trips++;
        }
        k_menu_open = 0u;
        k_wait_release = 0u;
        k_hold_scans = 0u;
        k_replay_scans = 0u;
        k_combo_fired = 0u;
        disp_task_dead();
        k_prev_raw = raw;
        return;
    }

    if (k_menu_open) {
        u32 pressed = raw & ~k_prev_raw;
        if (pressed) {
            q_push(pressed);
            k_rep_scans = 0u;
        } else if (raw & (GF10_K_UP | GF10_K_DOWN | GF10_K_LEFT | GF10_K_RIGHT)) {
            if (++k_rep_scans > 38u && (k_rep_scans % 8u) == 0u) {
                q_push(raw & (GF10_K_UP | GF10_K_DOWN | GF10_K_LEFT | GF10_K_RIGHT));
            }
        } else {
            k_rep_scans = 0u;
        }

        /* Read & clear GF10 control dial deltas (+0x28, +0x2C, +0x30) — NOT prev counters! */
        volatile s16 *d0 = (volatile s16 *)((u8 *)ks + GF10_KS_DIAL0_DELTA);
        volatile s16 *d1 = (volatile s16 *)((u8 *)ks + GF10_KS_DIAL1_DELTA);
        volatile s16 *d2 = (volatile s16 *)((u8 *)ks + GF10_KS_DIAL2_DELTA);
        s32 dsum = (s32)(*d0) + (s32)(*d1) + (s32)(*d2);
        /* GF10 control dial sign: clockwise reports negative delta -> map to NEXT (+1/down) to match stock UI */
        if (dsum > 0) {
            q_push(KEY_EV_DIAL_PREV);
        } else if (dsum < 0) {
            q_push(KEY_EV_DIAL_NEXT);
        }
        *d0 = 0;
        *d1 = 0;
        *d2 = 0;

        k_prev_raw = raw;
        ks[0] = 0u;
        ks[1] = 0u;
        k_hold_scans = 0u;
        k_replay_scans = 0u;
        k_combo_fired = 0u;
        k_wait_release = 1u;
        return;
    }

    /* Wait until all buttons are released after menu closes (except shutter!) */
    if (k_wait_release) {
        if (raw & ~(GF10_K_HALF | GF10_K_FULL)) {
            k_prev_raw = raw;
            ks[0] = raw & (GF10_K_HALF | GF10_K_FULL);
            ks[1] = ks[0];
            return;
        }
        k_wait_release = 0u;
    }

    /* Outside plain live-view shooting (Playback, Native Menu, Q.MENU, etc.): 100% pass-through */
    if (!is_live_view_shooting()) {
        k_hold_scans = 0u;
        k_combo_fired = 0u;
        if (k_replay_scans) {
            k_replay_scans = 0u;
        }
        k_prev_raw = raw;
        return;
    }

    /* Independent live-view holds. Replay a short tap only after release. */
    u32 key = raw & (GF10_K_MENU | GF10_K_DISP);
    if (key == GF10_K_MENU || key == GF10_K_DISP) {
        if (!k_hold_scans || pending != key) { pending = key; k_hold_scans = 0; }
        k_replay_scans = 0;
        ks[0] &= ~key;
        ks[1] &= ~key;
        if (++k_hold_scans >= (key == GF10_K_MENU ? 50u : HOLD_SCANS)) {
            k_hold_scans = 0;
            k_menu_open = k_wait_release = 1;
            q_push(key == GF10_K_MENU ? KEY_EV_SHELF : KEY_EV_OPEN_MENU);
            ks[0] = ks[1] = 0;
        }
    } else if (k_hold_scans) {
        k_hold_scans = 0;
        replay = pending;
        k_replay_scans = REPLAY_SCANS;
    }
    if (k_replay_scans) {
        --k_replay_scans;
        ks[0] |= replay;
        ks[1] |= replay;
    }
    k_prev_raw = raw;
}

void key_heartbeat_reset(void) { k_heartbeat = 0u; }
void key_set_menu_open(int open) { k_menu_open = open ? 1u : 0u; p_dmb(); }
int  key_is_menu_open(void) { return (int)k_menu_open; }

void key_clear_queue(void)
{
    k_q_tail = k_q_head;
    p_dmb();
}

int key_pop(u32 *out_key)
{
    u32 t = k_q_tail;
    if (t == k_q_head) {
        return 0;
    }
    p_dmb();
    *out_key = k_q[t & (KEY_Q_LEN - 1u)];
    k_q_tail = t + 1u;
    return 1;
}

int key_hook_install(void)
{
    if (k_installed) {
        return 1;
    }
    if (!p_same4(GF10_KEY_SITE, KEY_SITE_ORIG)) {
        return -1;
    }
    u8 b[4];
    if (p_enc_branch(GF10_KEY_SITE, (u32)&gf10_key_tramp, 1, b)) {
        return -2;
    }
    k_menu_open = 0u;
    k_heartbeat = 0u;
    k_q_head = 0u;
    k_q_tail = 0u;
    k_prev_raw = 0u;
    k_hold_scans = 0u;
    k_replay_scans = 0u;
    k_wait_release = 0u;
    k_rep_scans = 0u;
    k_combo_fired = 0u;
    k_installed = 1u;
    p_dmb();
    p_code_patch(GF10_KEY_SITE, b);
    return 1;
}

void key_hook_remove(void)
{
    if (!k_installed) {
        return;
    }
    k_menu_open = 0u;
    p_dmb();
    p_code_restore_raw(GF10_KEY_SITE, KEY_SITE_ORIG);
    k_installed = 0u;
    fw_dly_tsk(40u);
}
