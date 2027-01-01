/*
 * GF9 M4 Runtime ISP 3D LUT Hook Installer.
 *
 * GF9 v1.2 has the stock BL at 0x002E1802 (true runtime low alias; file 0x2C1802):
 *     BL 0x002E1BA2      ; bytes 00 F0 CE F9, both file and loaded bytes
 * GF10 used a one-halfword atomic BL -> relay trick at its (linked-view) address
 * 0x2E0B5E.  The GF9 site needs a 4-byte BL to the relay (00F0CEF9 -> 5BF58FFB),
 * so both halfwords change.  We keep the 0x0003CF24 relay (a runtime-only B.W)
 * for the same patch/unpatch structure, but the site write is a journaled 4-byte
 * patch (IRQ-locked; not strictly atomic across the two halfword stores).
 *
 * Install order:
 *   1. write 4-byte B.W relay @ 0x0003CF24 -> gf10_lut_hook
 *   2. write 4-byte BL @ 0x002E1802 -> 0x0003CF24 (journaled)
 * Remove order:
 *   1. restore 4-byte stock BL @ 0x002E1802
 *   2. wait 2 frames, restore relay to 0xFFFFFFFF
 */
#include "m4_shared.h"

extern void gf10_lut_hook(void);

static const u8 LUT_SITE_ORIG[4]  = { 0x00, 0xF0, 0xCE, 0xF9 }; /* GF9 v1.2 bl 0x002E1BA2 */
static const u8 LUT_RELAY_ORIG[4] = { 0xFF, 0xFF, 0xFF, 0xFF }; /* unused cave 0x0003CF24 */

static volatile u32 l_installed;

int lut_hook_installed(void)
{
    return (int)l_installed;
}

int lut_hook_install(void)
{
    if (l_installed) {
        return 1;
    }
    if (!p_same4(GF10_LUT_HOOK_SITE, LUT_SITE_ORIG)) {
        return -1;
    }
    /* Relay cave must be stock 0xFFFFFFFF (or already hold our exact B.W) */
    u8 b_relay[4];
    if (p_enc_branch(M4_LUT_RELAY_VA, (u32)&gf10_lut_hook, 0, b_relay)) {
        return -2;
    }
    if (!p_same4(M4_LUT_RELAY_VA, LUT_RELAY_ORIG) && !p_same4(M4_LUT_RELAY_VA, b_relay)) {
        return -3;
    }
    /* 4-byte BL from the GF9 LUT site to the relay (target Thumb bit set by BL itself) */
    u8 b_site[4];
    if (p_enc_branch(GF10_LUT_HOOK_SITE, M4_LUT_RELAY_VA, 1, b_site)) {
        return -4;
    }

    /* Step 1: install B.W relay at unused cave BEFORE enabling the site */
    p_code_patch(M4_LUT_RELAY_VA, b_relay);
    /* Step 2: verified 4-byte BL site patch (both halfwords change on GF9!) */
    p_code_patch(GF10_LUT_HOOK_SITE, b_site);
    l_installed = 1u;
    p_dmb();
    return 1;
}

void lut_hook_remove(void)
{
    if (!l_installed) {
        return;
    }
    /* Restore site FIRST, then wait for any in-flight hook call before clearing relay */
    p_code_restore_raw(GF10_LUT_HOOK_SITE, LUT_SITE_ORIG);
    fw_dly_tsk(40u);
    p_code_restore_raw(M4_LUT_RELAY_VA, LUT_RELAY_ORIG);
    l_installed = 0u;
    p_dmb();
}
