/*
 * GF10 M4 Hardened SD-Bootable Loader (GF10LDR.BIN) + Flash Boot Stub Shared Contract.
 *
 * Memory Map:
 *   0x0003CC00..0x0003CEFF (768 B)   : Minimal Flash SD Boot Stub (v1.2 fs_mount hook @0x0035F234 -> 0x0003CC00)
 *   0x0003CF24..0x0003CF27 (4 B)     : Runtime-only b.w relay for GF9 v1.2 4-byte BL LUT hook at 0x002E1802
 *   0x00800000..0x0080001F (32 B)    : GF1L self-verifying file header (magic + size + entry + CRC32)
 *   0x00800020..0x008000FF (224 B)   : .text.entry (gf10ldr_entry)
 *   0x00800100..0x008001FF (256 B)   : .ctrl (g_ctrl, 256-byte mailbox)
 *   0x00800200..0x0080BFFF (~47.5K)  : .text / .rodata / .data / .bss
 *   0x0080C000..0x0080FFFF (16 KiB)  : Dedicated worker task static stack (prio 150)
 *   0x00810000..0x0083FFFF (192 KiB) : A:\GF10LUTS.BIN pack buffer (max 64 LUTs)
 *   0x00840000..0x00861FFF (135 KiB) : 48-line off-screen OSD band buffer (zero-flicker menu)
 *   0x0090A800..0x0090AEFF (1792 B)  : Warm-reboot unhook journal (GF1J, strictly outside 0x800000..0x86FFFF)
 *   0x0090AF00..0x0090AFFF (256 B)   : Flash SD Boot Stub RAM telemetry block (GF1B)
 */
#ifndef GF10_M4_SHARED_H
#define GF10_M4_SHARED_H

#include <stdint.h>
#include "gf9_m1_map.h"
#include "gf10luts_format.h"

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int16_t  s16;
typedef int32_t  s32;

/* ---- Memory Map ---- */
#define M4_BOOT_STUB_VA     GF10_BOOT_STUB_VA   /* 0x0003CC00 */
#define M4_LUT_RELAY_VA     GF10_LUT_RELAY_VA   /* 0x0003CF24 */
#define M4_PAYLOAD_BASE_VA  0x00800000u
#define M4_HDR_SIZE         0x00000020u
#define M4_ENTRY_VA         0x00800020u
#define M4_CTRL_VA          0x00800100u
#define M4_STACK_VA         0x0080C000u
#define M4_STACK_SIZE       0x00004000u
#define M4_PAYLOAD_MAX_SIZE (M4_STACK_VA - M4_PAYLOAD_BASE_VA) /* 48 KiB */
#define M4_PACK_BUF_VA      0x00810000u
#define M4_PACK_BUF_MAX     0x00030000u
#define M4_BAND_BUF_VA      0x00840000u         /* 135 KiB off-screen band buffer (720 x 48 x 4 B) */
#define SHELF_EDIT 28u
#define M4_BAND_H           48u
#define M4_SYNTH_BUF0_VA    0x00862000u         /* 4 KiB ping-pong synthesized LUT slot 0 (731 words) */
#define M4_SYNTH_BUF1_VA    0x00863000u         /* 4 KiB ping-pong synthesized LUT slot 1 (731 words) */
#define M4_JOURNAL_VA       GF10_JOURNAL_VA     /* 0x0090A800 */
#define M4_JOURNAL_END      0x0090AF00u
#define M4_BOOT_STAT_VA     GF10_BOOT_STAT_VA   /* 0x0090AF00 */

/* ---- Magic Constants (little-endian ASCII) ---- */
#define M4_MAGIC_LDR        0x4C314647u /* "GF1L" */
#define M4_MAGIC_JRNL       0x4A314647u /* "GF1J" */
#define M4_MAGIC_JRNL_INV   0xB5CEB9B8u /* ~"GF1J" */
#define M4_MAGIC_BSTAT      0x42314647u /* "GF1B" */
#define M4_MAGIC_CTRL       0x4D344354u /* "M4CT" */
#define M4_MAGIC_EXEC       0x45584543u /* "EXEC" */
#define M4_MAGIC_ALIV       0x414C4956u /* "ALIV" */
#define M4_MAGIC_STOP       0x53544F50u /* "STOP" */
#define M4_MAGIC_RDY1       0x52445931u /* "RDY1" */
#define M4_MAGIC_CFG1       0x47463143u /* "GF1C" */
#define M4_MAGIC_ZPT1       0x3154505Au /* "ZPT1" */
#define M4_BUILD_ID         0x00040003u

/* ---- Boot Stub Result Codes (gf10_boot_stat_t.last_result) ---- */
enum {
    STUB_RES_OK         = 0u,
    STUB_RES_ALIVE_SKIP = 1u, /* Hot card re-insert blocked: worker TCB alive */
    STUB_RES_SAFE_KEY   = 2u, /* Safe-boot key DISP. held */
    STUB_RES_NO_FILE    = 3u, /* No SD card or missing A:\GF10LDR.BIN */
    STUB_RES_BAD_HDR    = 4u, /* Truncated / oversized / invalid GF1L header */
    STUB_RES_BAD_CRC    = 5u, /* IEEE CRC32 mismatch on A:\GF10LDR.BIN */
    STUB_RES_READ_ERR   = 6u  /* fs_read returned negative error */
};

/* ---- Worker Boot Stages (g_ctrl.boot_stage) ---- */
enum {
    BOOT_STAGE_NONE         = 0u,
    BOOT_STAGE_ENTRY        = 1u,
    BOOT_STAGE_WAIT_FW      = 2u,
    BOOT_STAGE_INIT         = 3u,
    BOOT_STAGE_RUNNING      = 4u, /* Hooks installed, A:\GF10.RUN="starting\n" */
    BOOT_STAGE_READY        = 5u, /* Settled >= 2 s, A:\GF10.RUN="ready\n" */
    BOOT_STAGE_FUSE_SKIPPED = 8u, /* Previous boot crashed -> "skipped\n", 0 hooks */
    BOOT_STAGE_SAFE_KEY     = 9u  /* DISP. held during startup -> 0 hooks */
};

/* ---- Crash Fuse States (g_ctrl.fuse_state) ---- */
enum {
    FUSE_UNKNOWN      = 0u,
    FUSE_STARTING     = 1u,
    FUSE_READY        = 2u,
    FUSE_SKIPPED      = 3u,
    FUSE_PREV_SKIPPED = 4u, /* Previous boot had been skipped; this boot recovered cleanly */
    FUSE_NO_SD_WRITE  = 5u  /* Could not write GF10.RUN (read-only/missing card), proceeded fail-safe */
};

/* ---- USB Mailbox Commands ---- */
#define M4_CMD_IDLE         0u
#define M4_CMD_RELOAD_SD    1u
#define M4_CMD_OPEN_MENU    2u
#define M4_CMD_CLOSE_MENU   3u
#define M4_CMD_SET_LUT      4u  /* cmd_arg = 0..pack_count (also saves GF10.CFG) */
#define M4_CMD_STOP_UNHOOK  5u  /* clean close, restore all 7 runtime hooks, clear journal, exit worker */

/* ---- Display Ownership States ---- */
enum {
    DISP_STOCK     = 0,
    DISP_FREEZING  = 1,
    DISP_OWN       = 2,
    DISP_RELEASING = 3
};

/* ---- 32-Byte Self-Verifying File Header @ 0x00800000 ---- */
typedef struct {
    u32 magic;          /* 0x00: "GF1L" */
    u16 version;        /* 0x04: 1 */
    u16 header_size;    /* 0x06: 32 */
    u32 payload_size;   /* 0x08: bytes from 0x00800020 to EOF (<= 48 KiB - 32) */
    u32 entry_offset;   /* 0x0C: offset from 0x00800020 to gf10ldr_entry (0) */
    u32 payload_crc32;  /* 0x10: IEEE CRC32 over payload bytes [0x20 .. 0x20 + payload_size) */
    u32 flags;          /* 0x14: 0 */
    u32 build_id;       /* 0x18: M4_BUILD_ID */
    u32 reserved;       /* 0x1C: 0 */
} gf10_ldr_hdr_t;

typedef char _chk_ldr_hdr_size[(sizeof(gf10_ldr_hdr_t) == 32) ? 1 : -1];

/* ---- Warm-Reboot Unhook Journal @ 0x0090A800 (1792 B, max 110 entries) ---- */
typedef struct {
    u32 addr;           /* 0x00: target VA (2-byte aligned) */
    u32 len;            /* 0x04: 2 or 4 bytes */
    u32 orig;           /* 0x08: original bytes (little-endian) */
    u32 mine;           /* 0x0C: patched bytes (little-endian) */
} gf10_j_ent_t;

typedef char _chk_j_ent_size[(sizeof(gf10_j_ent_t) == 16) ? 1 : -1];

#define M4_JOURNAL_CAP  ((M4_JOURNAL_END - M4_JOURNAL_VA - 32u) / sizeof(gf10_j_ent_t))

typedef struct {
    volatile u32 magic;       /* 0x00: "GF1J" */
    volatile u32 inv;         /* 0x04: ~"GF1J" */
    volatile u32 n;           /* 0x08: active entry count (<= M4_JOURNAL_CAP) */
    volatile u32 tcb;         /* 0x0C: worker TCB VA */
    volatile u32 task_fn;     /* 0x10: worker entry (Thumb bit 0 set, matches tcb[0xD8]) */
    volatile u32 alive;       /* 0x14: "ALIV" while running, "STOP" on clean exit */
    volatile u32 remount_cnt; /* 0x18: incremented by boot stub on hot card re-insert */
    volatile u32 gen;         /* 0x1C: generation counter */
    gf10_j_ent_t e[M4_JOURNAL_CAP];
} gf10_journal_t;

/* ---- Flash SD Boot Stub RAM Telemetry Block @ 0x0090AF00 ---- */
typedef struct {
    volatile u32 magic;            /* 0x00: "GF1B" */
    volatile u32 calls;            /* 0x04: total stub invocations */
    volatile u32 last_event_id;    /* 0x08: [msg + 8] from media task */
    volatile u32 last_result;      /* 0x0C: STUB_RES_* */
    volatile s32 open_rc;          /* 0x10: raw fs_open rc */
    volatile u32 read_bytes;       /* 0x14: total bytes read */
    volatile u32 crc_calc;         /* 0x18: computed CRC32 */
    volatile u32 crc_expect;       /* 0x1C: header payload_crc32 */
    volatile u32 unhook_replayed;  /* 0x20: total stale sites restored */
    volatile u32 hot_swap_blocked; /* 0x24: hot-swap stomps prevented */
    volatile u32 safe_key_skips;   /* 0x28: DISP. safe-boot skips */
    volatile s32 entry_ret;        /* 0x2C: gf10ldr_entry() return value */
    volatile u32 load_ok_cnt;      /* 0x30: successful GF10LDR launches */
    volatile u32 last_raw_keys;    /* 0x34: raw ks[0] seen by boot stub */
    volatile u32 stub_ver;         /* 0x38: M4_BUILD_ID */
    volatile u32 open_retries;     /* 0x3C: fs_open retry count (boot stub telemetry) */
} gf10_boot_stat_t;

typedef char _chk_bstat_size[(sizeof(gf10_boot_stat_t) == 64) ? 1 : -1];

/* ---- 256-Byte Control & Telemetry Mailbox @ 0x00800100 ----
 * Compatible with M3 layout at 0x00..0xE8, extended with M4 safety fields at 0xEC..0xFF.
 */
typedef struct {
    volatile u32 magic;              /* 0x00: "M4CT" */
    volatile u32 boot_flags;         /* 0x04: bit0=skip_fw_wait (for fast sim/test), bit1=skip_fuse_delay */
    volatile u32 spawn_done;         /* 0x08: 1 once gf10ldr_entry launched worker */
    volatile u32 x800000_exec_magic; /* 0x0C: "EXEC" */
    volatile s32 worker_tid;         /* 0x10: acre_tsk return value */
    volatile u32 worker_alive;       /* 0x14: "ALIV" / "STOP" */
    volatile u32 worker_heartbeat;   /* 0x18: increments each worker loop */
    volatile u32 worker_ticks;       /* 0x1C: latest sys_ticks() */
    volatile u32 cmd;                /* 0x20: M4_CMD_* */
    volatile u32 cmd_seq;            /* 0x24: PC increments */
    volatile u32 cmd_ack_seq;        /* 0x28: worker sets == cmd_seq */
    volatile s32 cmd_status;         /* 0x2C: 0=OK, <0=error */
    volatile s32 fs_open_rc;         /* 0x30: raw fs_open rc for GF10LUTS.BIN */
    volatile u32 fs_read_bytes;      /* 0x34: bytes read */
    volatile s32 fs_close_rc;        /* 0x38: raw fs_close rc */
    volatile u32 pack_ready;         /* 0x3C: "RDY1" when SD LUT pack verified */
    volatile u32 pack_count;         /* 0x40: verified LUT count (1..64) */
    volatile u32 pack_total_size;    /* 0x44: verified total size */
    volatile u32 hdr_crc_calc;       /* 0x48: header CRC32 */
    volatile u32 pay_crc_calc;       /* 0x4C: payload CRC32 */
    volatile u32 entries_crc_ok;     /* 0x50: entries passing CRC32 */
    volatile u32 cmd_arg;            /* 0x54: argument for M4_CMD_SET_LUT */
    volatile u32 active_lut_idx;     /* 0x58: 0=OFF (Native Photo Style), 1..N=SD LUT */
  volatile u32 hook_calls;         /* 0x5C: 0x2E1802 LUT hook total calls */
    volatile u32 lut_applied_calls;  /* 0x60: frames where SD LUT applied */
    volatile u32 lut_last_idx;       /* 0x64: last applied LUT index */
    volatile u32 spawn_ticks;        /* 0x68: sys_ticks() at spawn */
    volatile u32 fail_stage;         /* 0x6C: SD pack fail stage (0=OK, 1..7=err, 8=no_card) */

  volatile u32 hooks_mask;         /* 0x70: bit0=KEY, bit1=UI, bit2=DISP, bit3=LUT(2E1802) */
    volatile s32 disp_install_rc;    /* 0x74: 1=ok, <0=refused */
    volatile s32 ui_install_rc;      /* 0x78: 1=ok, <0=refused */
    volatile s32 key_install_rc;     /* 0x7C: 1=ok, <0=refused */
    volatile u32 menu_open;          /* 0x80: 1=menu currently open */
    volatile u32 menu_opens;         /* 0x84: total times menu opened */
    volatile u32 menu_closes;        /* 0x88: total times menu closed */
    volatile u32 menu_cursor;        /* 0x8C: 0..pack_count */
    volatile u32 menu_renders;       /* 0x90: frames drawn to OSD */
    volatile u32 key_scans;          /* 0x94: total key_after() calls */
    volatile u32 raw_keys;           /* 0x98: latest ks[0] */
    volatile u32 keys_seen;          /* 0x9C: OR of all ks[0] seen */
    volatile u32 disp_state;         /* 0xA0: DISP_* */
    volatile u32 disp_front;         /* 0xA4: current owned OSD buffer VA */
    volatile u32 disp_owns;          /* 0xA8: disp_own() successes */
    volatile u32 disp_releases;      /* 0xAC: disp_release() completions */
    volatile u32 disp_rel_timeouts;  /* 0xB0: timeout fallback releases */
    volatile u32 disp_violations;    /* 0xB4: MUST stay 0 */
    volatile u32 disp_swaps_sup;     /* 0xB8: suppressed firmware swaps while owned */
    volatile u32 disp_swaps_real;    /* 0xBC: real firmware swaps */
    volatile u32 disp_vis_masked;    /* 0xC0: visibility applies masked */
    volatile u32 disp_src_pinned;    /* 0xC4: setsrc writes pinned to F */
    volatile u32 ui_jobs_done;       /* 0xC8: UI task jobs completed (FW_REDRAW) */
    volatile u32 cfg_loaded;         /* 0xCC: 1=loaded valid A:\GF10.CFG */
    volatile u32 cfg_saved_cnt;      /* 0xD0: successful A:\GF10.CFG saves */
    volatile s32 cfg_last_rc;        /* 0xD4: last cfg load/save status */
    volatile u32 last_saved_lut;     /* 0xD8: last confirmed/saved LUT idx */
    volatile u32 last_nonzero_lut;   /* 0xDC: remembered non-zero LUT for A/B toggle */
    volatile u32 ui_app_now;         /* 0xE0: latest UI_APP */
    volatile u32 ui_screen_now;      /* 0xE4: latest UI_SCREEN */
    volatile u32 watchdog_trips;     /* 0xE8: dead-man watchdog trips (should be 0) */

    /* 0xEC..0xFF: M4 Hardening & Anti-Brick Telemetry */
    volatile u32 boot_stage;         /* 0xEC: BOOT_STAGE_* */
    volatile u32 fuse_state;         /* 0xF0: FUSE_* */
    volatile u32 card_events;        /* 0xF4: card eject/insert & remount events seen */
    volatile s32 lut_install_rc;     /* 0xF8: 1=ok, <0=refused */
    volatile u32 unhook_on_entry;    /* 0xFC: stale sites restored by gf10ldr_entry */
} gf10_m4_ctrl_t;

typedef char _chk_ctrl_size[(sizeof(gf10_m4_ctrl_t) == 256) ? 1 : -1];

/* ---- Persistent Config File: A:\GF10.CFG (16 bytes) ---- */
typedef struct {
    u32 magic;          /* M4_MAGIC_CFG1 ("GF1C") */
    u16 version;        /* 1 */
    u16 active_lut_idx; /* 0..64 */
    u16 last_nonzero;   /* 1..64 (for A/B toggle) */
    u16 flags;          /* reserved 0 */
    u32 crc32;          /* IEEE CRC32 over first 12 bytes */
} gf10_cfg_t;

typedef char _chk_cfg_size[(sizeof(gf10_cfg_t) == 16) ? 1 : -1];

/* ---- ZPITT Extended Persistent Config: A:\ZPITT.CFG (40 bytes, v2; v1 32B backward-compatible) ---- */
typedef struct {
    u32 magic;          /* 0x00: M4_MAGIC_ZPT1 ("ZPT1") */
    u16 version;        /* 0x04: 2 (v1 had 32 bytes without tone fields) */
    u8  strength_pct;   /* 0x06: 0..100 (step 10, default 100) */
    u8  mix_idx;        /* 0x07: 0=OFF, 1..64 secondary LUT for Dual Mix */
    u8  mix_pct;        /* 0x08: 0..100 (step 10, default 0) */
    int8_t fade;        /* 0x09: 0..10 matte film black lift */
    int8_t sat;         /* 0x0A: -5..+5 saturation */
    int8_t temp;        /* 0x0B: -5..+5 warmth/coolness */
    int8_t tint;        /* 0x0C: -5..+5 green/magenta tint */
    u8  ui_opacity;     /* 0x0D: 0=Clear(45%), 1=Glass(60%), 2=Solid(82%) */
    u8  mini_mode;      /* 0x0E: 0=Full card, 1=Mini preview bar */
    u8  fav_only;       /* 0x0F: 0=All LUTs, 1=Favorites only */
    u32 fav_lo;         /* 0x10: bit (idx-1) for LUT #1..#32 */
    u32 fav_hi;         /* 0x14: bit (idx-33) for LUT #33..#64 */
    int8_t contrast;    /* 0x18: -5..+5 S-curve contrast */
    int8_t highlights;  /* 0x19: -5..+5 upper-tone highlights */
    int8_t shadows;     /* 0x1A: -5..+5 lower-tone shadows */
    int8_t whites;      /* 0x1B: -5..+5 white point level */
    int8_t blacks;      /* 0x1C: -5..+5 black point level */
    u8  pad_rsv[3];     /* 0x1D..0x1F: 0 */
    u32 reserved;       /* 0x20: 0 */
    u32 crc32;          /* 0x24: IEEE CRC32 over first 36 bytes */
} zpitt_cfg_t;

typedef char _chk_zcfg_size[(sizeof(zpitt_cfg_t) == 40) ? 1 : -1];

/* Menu UI Tab IDs */
enum {
    ZP_TAB_LUT  = 0u,
    ZP_TAB_TONE = 1u,
    ZP_TAB_TUNE = 2u,
    ZP_TAB_MIX  = 3u
};

/* Film-shelf top categories. Membership is by LUT name, and a LUT may
 * belong to several categories (e.g. a GR black-and-white look is in
 * GR, 黑白 and 收藏 when starred). Only ALL includes the 00 原厂 slot. */
enum {
    GF10_SC_ALL    = 0u,
    GF10_SC_FAV    = 1u,
    GF10_SC_BW     = 2u,
    GF10_SC_FUJI   = 3u,
    GF10_SC_KODAK  = 4u,
    GF10_SC_LEICA  = 5u,
    GF10_SC_GR     = 6u,
    GF10_SC_FRENCH = 7u,
    GF10_SC_STYLE  = 8u,
    GF10_SC_COUNT  = 9u
};

/* Snapshot passed to menu_draw_to_osd() */
typedef struct {
    u32 cursor;         /* active LUT index highlighted (0..pack_count) */
    u32 saved_idx;      /* saved LUT index (0..pack_count) */
    u32 active_idx;     /* currently active ISP LUT index (0..pack_count) */
    u32 pack_ready;     /* M4_MAGIC_RDY1 when valid */
    u32 pack_count;     /* 0..64 */
    u8  tab;            /* ZP_TAB_* */
    u8  sub_cursor;     /* row cursor inside TUNE (0..5) or MIX (0..2) */
    u8 shelf;
    u8  ab_native;      /* 1 when Q.MENU A/B compare is showing Native Style */
    u8  shelf_cat;      /* GF10_SC_* while the film shelf is shown */
    const zpitt_cfg_t *cfg;
    const char *status_msg;
} zpitt_ui_state_t;

/* ---- Global Ctrl, Synth Override & Header ---- */
extern gf10_m4_ctrl_t g_ctrl;
extern volatile u32 g_lut_override_va;
extern const gf10_ldr_hdr_t g_ldr_hdr;

/* ---- Firmware RTOS / FS / Cache / Patching APIs ---- */
typedef struct {
    u32 tskatr;
    u32 exinf;
    u32 task;
    u32 itskpri;
    u32 stksz;
    u32 stk;
} T_CTSK;

typedef struct { u32 opaque[8]; } fs_file_t;

static inline u32 p_peek32(u32 a) { return *(volatile const u32 *)a; }
static inline u16 p_peek16(u32 a) { return *(volatile const u16 *)a; }
static inline u8  p_peek8(u32 a)  { return *(volatile const u8 *)a; }
static inline void p_dmb(void) { __asm__ volatile("dmb sy" ::: "memory"); }
static inline void p_dsb(void) { __asm__ volatile("dsb sy" ::: "memory"); }

u32  fw_sys_ticks(void);
void fw_dly_tsk(u32 ms);
s32  fw_acre_tsk(const T_CTSK *pk);
u32  fw_irq_lock(void);
void fw_irq_restore(u32 st);
void fw_dcache_clean(const void *addr, u32 len);
void fw_dcache_clean_inv(const void *addr, u32 len);
void fw_icache_inv_all_cores(void);
s32  fw_fs_open(fs_file_t *f, const char *path, s32 mode, s32 access);
s32  fw_fs_close(fs_file_t *f);
int read_all(fs_file_t *f,void *dst,u32 len);
s32  fw_fs_read(fs_file_t *f, void *buf, u32 len);
s32  fw_fs_write(fs_file_t *f, const void *buf, u32 len);

int  p_enc_branch(u32 at, u32 to, int link, u8 out[4]);
int  p_same4(u32 addr, const u8 orig[4]);
void p_code_patch(u32 addr, const u8 bytes[4]);
void p_code_patch16(u32 addr, u16 val);
void p_code_restore_raw(u32 addr, const u8 bytes[4]);
void p_code_restore16_raw(u32 addr, u16 val);
u32  p_crc32(const u8 *buf, u32 len);
void *p_memset(void *dst, int c, u32 n);
void *p_memcpy(void *dst, const void *src, u32 n);

/* ---- Warm-Reboot Unhook Journal (journal.c) ---- */
int  journal_is_alive(void);
int  journal_replay_if_dead(void);
void journal_begin(s32 tid, u32 task_fn);
void journal_record(u32 addr, u32 len, u32 orig, u32 mine);
void journal_end_clean(void);
u32  journal_remount_cnt(void);

/* ---- Runtime ISP 3D LUT Hook (1-halfword atomic via 0x0003CF24 relay) ---- */
int  lut_hook_install(void);
void lut_hook_remove(void);
int  lut_hook_installed(void);

/* ---- Real-Time YCbCr LUT Synthesis Engine (lut_synth.c) ---- */
void zpitt_cfg_defaults(zpitt_cfg_t *cfg);
int  zpitt_fav_get(const zpitt_cfg_t *cfg, u32 idx1);
void zpitt_fav_toggle(zpitt_cfg_t *cfg, u32 idx1);
u32  zpitt_fav_count(const zpitt_cfg_t *cfg, u32 max_count);
int  lut_synth_is_neutral(const zpitt_cfg_t *cfg, u32 pack_count);
void lut_synth_clear(void);
void lut_synth_update(u32 primary_idx, const zpitt_cfg_t *cfg);

/* ---- Display Ownership (disp.c) ---- */
int  disp_install(void);
int  disp_ensure_installed(void);
int  disp_lcd_ready(void);
void disp_remove(void);
int  disp_installed(void);
int  disp_own(void);
void disp_release(void);
void disp_poll(u32 now);
void disp_alive(void);
void disp_task_dead(void);
int  disp_owned(void);
u32  disp_front(void);
int  disp_state(void);

/* ---- UI Task Hook (ui_hook.c) ---- */
int  ui_hook_install(void);
void ui_hook_remove(void);
int  ui_request_redraw(void);

/* ---- Key Hook & Queue (keys.c) ---- */
int  key_hook_install(void);
void key_hook_remove(void);
void key_heartbeat_reset(void);
void key_set_menu_open(int open);
int  key_is_menu_open(void);
int  key_pop(u32 *out_key);
void key_clear_queue(void);

#define KEY_EV_SHELF 0x10000000u
#define KEY_EV_OPEN_MENU    0x80000000u
#define KEY_EV_DIAL_NEXT    0x40000000u
#define KEY_EV_DIAL_PREV    0x20000000u

/* ---- SD Card Guard, Pack Loader, CFG & Crash Fuse (sdpack.c) ---- */
int  card_is_present(void);
int  card_fs_ready(u32 now);
void card_note_remount(u32 now);
int  sdpack_load_luts(void);
const char *sdpack_get_name(u32 idx1);
u8   sdpack_get_strength(u32 idx1);
u8   sdpack_get_cube_size(u32 idx1);
void clear_pack_fields(zpitt_cfg_t *cfg);
int settings_load(zpitt_cfg_t *cfg, u32 *index, u32 *last);
int settings_save(const zpitt_cfg_t *cfg, u32 index, u32 last);
u32 ui_visible(u8 *list, const zpitt_cfg_t *cfg, u32 count);
u32 shelf_visible(u8 *list, const zpitt_cfg_t *cfg, u32 count, u8 cat);
int shelf_category_active(u8 cat, const zpitt_cfg_t *cfg, u32 count);
int  run_fuse_read(void);      /* 0=none/ready, 1=starting(crashed!), 2=skipped */
int  run_fuse_write(const char *tag);

/* ---- Menu Renderer (menu_ui.c) ---- */
void menu_ui_reset_cache(void);
int menu_draw_to_osd(u32 fb_va, const zpitt_ui_state_t *st);

#endif /* GF10_M4_SHARED_H */

