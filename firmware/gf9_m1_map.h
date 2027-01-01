/* GF9 (Panasonic DC-GF9, MC171, v1.2) M4 LUT-port hardware / RTOS / display / key map.
 *
 * v1.2 update (2026-12-29): GF9 v1.2 program is flat-linked, runtime = file + 0x20000
 * (loader3 DMA proof: 0x45F8 dest = 0x20000 + LBN*0x20000).  The program addresses
 * below were recalculated for v1.2 and are the "low alias" addresses used by the
 * camera's ARM cores (RAM_VA - 0x80000000), NOT v1.1 runtime values.  postboot1
 * (0x920000 base) and the display/global/BSS addresses are now confirmed on
 * v1.2 plaintext + v1.2 RAM (2026-12-29):
 *   - UI_SCREEN/UI_MSG/UI_APP/KEYS_MIRROR/DRV_STATUS_TABLE/DRV0_STATUS: v1.2 RAM
 *   - TVSCREEN: stock postboot1 reads [0x03805468+0x20] and tests == -1
 *     (0x94BA40: ldr r0,=0x03805468; ldr r0,[r0,#0x20]; adds r0,#1; beq)
 *   - OSD0/OSD1: v1.2 RAM 720x480/32bpp descriptors at 0x81EAC6F8 / 0x81F12B80
 *     hold 0x1520ED00 / 0x15360500; & ~0x10000000 -> 0x0520ED00 / 0x05360500
 *   - KEYS_DEBOUNCED is not referenced by any source file; VIS_DMODE is compiled out
 *     (GF9_HAS_VIS_DMODE=0).  Both are retained for reference only.
 * Evidence: GF9_LDR_GLOBAL_ADDRESS_VERIFICATION_20261229.md.
 *
 * Macro names keep the GF10_ prefix so the proven GF10 M4 C sources compile with
 * minimal diffs; VALUES are GF9.  Do not mix with include/gf10_m1_map.h.
 */
#pragma once

/* ---- Memory Map ---- */
#define GF10_PROGRAM_BASE       0x00020000u
#define GF10_RAM_TAIL_FREE      0x00800000u   /* GF9 ram.bin 0x7E631C..0x920000 is 0xFF */
#define GF10_PB1_TEXT_BASE      0x00920000u   /* verified GF9 postboot1 text base */
#define GF10_PB1_DATA_DST       0x03800000u   /* GF9 postboot1 LOAD header */
#define GF10_PB1_BSS_START      0x0386D3CCu
#define GF10_PB1_BSS_END        0x03A1C3B4u

/* ---- RTOS & Kernel Primitives (Thumb unless noted _ARM) ---- */
#define GF10_ACRE_TSK           0x0002C7F8u
#define GF10_CRE_TSK            0x00000000u   /* unmapped, not used by this build */
#define GF10_DLY_TSK            0x0002E0C4u
#define GF10_SYS_TICKS          0x00032180u
#define GF10_SYS_TICKS_VAR      0x01E203A4u   /* runtime literal verified */
#define GF10_IRQ_LOCK_ARM       0x00031864u   /* GF9 v1.2 ldrex/strex spinlock */
#define GF10_IRQ_RESTORE_ARM    0x000318F8u
#define GF10_TCB_BASE           0x01E204B4u   /* GF9 TCB 'THRD' verified */
#define GF10_TCB_STRIDE         0x00000144u
#define GF10_TCB_MAGIC          0x54485244u   /* 'THRD' */

/* ---- Cache Maintenance (ARM-mode routines) ---- */
#define GF10_DCACHE_CLEAN_INV   0x0042B0ECu
#define GF10_DCACHE_CLEAN       0x0042B200u
#define GF10_ICACHE_INV_ALL     0x0042B314u

/* ---- Filesystem API (Thumb) ---- */
#define GF10_FS_OPEN            0x00343A68u
#define GF10_FS_CLOSE           0x00343B66u
#define GF10_FS_READ            0x00343B74u
#define GF10_FS_WRITE           0x00343BB2u
#define GF10_FS_SEEK            0x00000000u   /* unmapped, not used */
#define GF10_FS_REMOVE          0x00000000u   /* unmapped, not used */

/* ---- Display / OSD Ownership (GF9; GF10 geometry inferred 720x480 ABGR) ---- */
#define GF10_SCR_W              720u        /* v1.2 RAM OSD descriptors: 0x2D0 */
#define GF10_SCR_H              480u        /* v1.2 RAM OSD descriptors: 0x1E0 */
#define GF10_OSD_STRIDE         2880u       /* 720 * 4 B (32bpp), matches v1.2 descriptor bpp=0x20 */
#define GF10_OSD0               0x0520ED00u   /* v1.2 RAM descriptor @0x81EAC6F8 holds 0x1520ED00 (x2), 720x480x32bpp */
#define GF10_OSD1               0x05360500u   /* v1.2 RAM descriptor @0x81F12B80 holds 0x15360500 (x2), 720x480x32bpp */
#define GF10_SET_SRC            0x000D9178u
#define GF10_SHADOW_BLOCK       0x00000000u   /* unmapped, not used */
#define GF10_SHADOW_D           0x00000000u   /* unmapped, not used */
#define GF10_SRC_SITE0          0x0094B2BCu
#define GF10_SRC_SITE1          0x0094C3ACu
#define GF10_SWAP_SITE          0x00964448u
#define GF10_SWAP_CONT          0x0096444Du   /* entry 0x96444C | Thumb bit; bx/call pointer */
#define GF10_SWAP_LIT           0x03805C38u
#define GF10_SWAP_WRAPPER       0x0094D11Au
#define GF10_EGL_WAIT_CLIENT    0x00999F37u   /* entry 0x999F36 | Thumb bit */
#define GF10_EGL_SWAP_BUFFERS   0x0099B86Fu   /* entry 0x99B86E | Thumb bit (unused) */
#define GF10_SCR_LCD            0x039CC710u
#define GF10_SCR_TV             0x039CC748u
#define GF10_TVSCREEN           0x03805488u   /* v1.2: field +0x20 of 0x03805468; postboot1 reads it and skips when == -1 */
#define GF10_VIS_SITE           0x002B0268u
#define GF10_VIS_APPLY          0x00179092u
#define GF10_VIS_REAPPLY        0x002B01E6u
#define GF10_LOCK13_ACQ         0x002B01ACu
#define GF10_LOCK13_REL         0x002B0554u
#define GF10_VIS_DMODE          0x01E90FC4u   /* GF9 mapping NOT confirmed; compiled out below (unused by current build) */
#define GF9_HAS_VIS_DMODE       0

/* ---- Keys, Fn Executor & UI Task ---- */
#define GF10_KEY_SCAN           0x00130C76u
#define GF10_KEY_SITE           0x00130F36u
#define GF10_RAW_KEYS_VA        0x0211F0F0u
#define GF10_KEYS_DEBOUNCED     0x0211F1D8u   /* not referenced by any source file; unused by current build */
#define GF10_KEYS_MIRROR        0x01E94634u   /* v1.2: base 0x01E9460C + 0x28 (KEY_SCAN [r5,#0x28]); RAM 24B zeros (no keys); GF10 0x1E94C84-0x650; unused by build */
#define GF10_K_HALF             0x00000001u
#define GF10_K_FULL             0x00000002u
#define GF10_K_UP               0x00000008u
#define GF10_K_DOWN             0x00000010u
#define GF10_K_RIGHT            0x00000020u
#define GF10_K_LEFT             0x00000040u
#define GF10_K_QMENU_FN2        0x00000080u
#define GF10_K_PLAY             0x00000100u
#define GF10_K_DISP             0x00000800u
#define GF10_K_MENU             0x00001000u
#define GF10_K_MOVIE            0x00002000u
#define GF10_K_FN1              0x00080000u
#define GF10_K_FN3              0x00100000u
#define GF10_FN_SITE            0x00000000u   /* unmapped, unused */
#define GF10_FN_BACK            0x00000000u   /* unmapped, unused */
#define GF10_FN_DISPATCHER      0x002267D0u   /* v1.2; unused by this build */
#define GF10_FN_MIRROR          0x02081237u   /* candidate from GF9 OSD data literal */
#define GF10_UI_TASK_TID        211u
#define GF10_UI_SITE            0x000A1C4Au
#define GF10_FW_MSG_RECV        0x002B58E6u
#define GF10_FW_MSG_SEND        0x002B57C4u   /* unused */
#define GF10_UI_SCREEN          0x01E8D9E8u   /* v1.2 literal @0x802AED2C; value 0x1001 */
#define GF10_UI_MSG             0x01E8D9F2u   /* v1.2 UI block +0x0A (structure offset retained) */
#define GF10_UI_APP             0x01E8DA1Cu   /* v1.2 UI block +0x34; value 1 */

/* ---- 3D LUT ISP Engine ---- */
#define GF10_LUT_HOOK_SITE      0x002E1802u   /* bl 00 f0 ce f9 -> stock consumer */
#define GF10_LUT_STOCK_CONSUMER 0x002E1BA2u

/* ---- Scheduling, RAM & Runtime Facts ---- */
#define GF10_IDLE_PRIO_MIN      176u
#define GF10_WORKER_PRIO_SAFE   150u
#define GF10_RAM_RWX_VERIFIED   1u
#define GF10_PACK_BUF_VA        0x00810000u

/* ---- Swap-wrapper callers, redraw & dial deltas ---- */
#define GF10_DSC_BEGIN_LCD      0x0094C1B8u
#define GF10_DSC_BEGIN_TV       0x0094C1CCu
#define GF10_DSC_PRESENT_LCD    0x0094C426u
#define GF10_DSC_PRESENT_TV     0x0094C438u
#define GF10_DSC_RESYNC_LCD     0x0094C52Eu
#define GF10_DSC_RESYNC_TV      0x0094C55Eu
#define GF10_FW_REDRAW          0x0015E880u
#define GF10_KS_DIAL0_DELTA     0x28u
#define GF10_KS_DIAL1_DELTA     0x2Cu
#define GF10_KS_DIAL2_DELTA     0x30u

/* ---- Real fs_mount Hook, Flash Caves, Journal & Drive 0 Status ---- */
#define GF10_FS_MOUNT_SITE      0x0035F234u   /* v1.2 runtime; file offset 0x33F234 */
#define GF10_FS_MOUNT_RC_CVT    0x0023BEB0u   /* v1.2 runtime; file offset 0x21BEB0 */
#define GF10_BOOT_STUB_VA       0x0003CC00u   /* runtime; file 0x1CC00 (block 0, B) */
#define GF10_LUT_RELAY_VA       0x0003CF24u
#define GF10_JOURNAL_VA         0x0090A800u
#define GF10_BOOT_STAT_VA       0x0090AF00u
#define GF10_DRV_STATUS_TABLE   0x01E95490u   /* v1.2 literal @0x801A0DC4; table pattern verified */
#define GF10_DRV0_STATUS_U32    0x01E95498u   /* v1.2 table +8; value 3 = mounted RW */
