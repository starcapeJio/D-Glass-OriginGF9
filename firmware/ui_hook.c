/*
 * GF10 M3 UI Task Hook (ported from NOVA native.c to GF10 v1.2).
 *
 * Hooks UI_SITE (0x000A1C4A: bl 0x002B58E6 = msg_recv(0xA0, sp, timeout)) in TID 211 (UI task).
 * Slices blocking waits into 30 ms intervals so queued UI-thread calls (GF10_FW_REDRAW = 0x0015E880)
 * execute safely inside the UI task context, guaranteeing an instant full firmware repaint on menu exit.
 */
#include "m4_shared.h"

#define UI_POLL_MS 30

static const u8 UI_SITE_ORIG[4] = { 0x13, 0xF2, 0x4C, 0xFE }; /* GF9 v1.2 file/RAM BL -> 0x002B58E6 */
static const u8 FW_REDRAW_SIG[4] = { 0x00, 0x20, 0x10, 0xB5 }; /* movs r0,#0; push {r4,lr} */

static volatile u32 u_installed;
static volatile u32 u_redraw_req;
static volatile u32 u_redraw_ack;

static void ui_run_pending(void)
{
    u32 req = u_redraw_req;
    if (req != u_redraw_ack) {
        p_dmb();
        ((void (*)(void))(GF10_FW_REDRAW | 1u))();
        u_redraw_ack = req;
        g_ctrl.ui_jobs_done++;
        p_dmb();
    }
}

__attribute__((used, noinline))
int gf10_ui_recv_hook(int mbx, void *buf, int tmo)
{
    int (*recv_fn)(int, void *, int) = (int (*)(int, void *, int))(GF10_FW_MSG_RECV | 1u);
    ui_run_pending();
    if (tmo == 0) {
        int r = recv_fn(mbx, buf, 0);
        ui_run_pending();
        return r;
    }
    u32 t0 = fw_sys_ticks();
    for (;;) {
        int left = tmo;
        if (tmo > 0) {
            u32 el = fw_sys_ticks() - t0;
            if (el >= (u32)tmo) {
                return -2;
            }
            left = tmo - (int)el;
        }
        int slice = (left < 0 || left > UI_POLL_MS) ? UI_POLL_MS : left;
        int r = recv_fn(mbx, buf, slice);
        ui_run_pending();
        if (r != -2) {
            return r;
        }
        if (slice == left && tmo > 0) {
            return -2;
        }
    }
}

int ui_hook_install(void)
{
    if (u_installed) {
        return 1;
    }
    if (!p_same4(GF10_UI_SITE, UI_SITE_ORIG)) {
        return -1;
    }
    if (!p_same4(GF10_FW_REDRAW, FW_REDRAW_SIG)) {
        return -2;
    }
    u8 b[4];
    if (p_enc_branch(GF10_UI_SITE, (u32)&gf10_ui_recv_hook, 1, b)) {
        return -3;
    }
    u_redraw_req = 0u;
    u_redraw_ack = 0u;
    u_installed = 1u;
    p_dmb();
    p_code_patch(GF10_UI_SITE, b);
    return 1;
}

void ui_hook_remove(void)
{
    if (!u_installed) {
        return;
    }
    p_code_restore_raw(GF10_UI_SITE, UI_SITE_ORIG);
    u_installed = 0u;
    /* Allow any in-flight 30 ms slice in gf10_ui_recv_hook to finish cleanly */
    fw_dly_tsk(80u);
}

int ui_request_redraw(void)
{
    if (!u_installed) {
        return 0;
    }
    u_redraw_req++;
    p_dmb();
    return 1;
}
