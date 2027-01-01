/*
 * GF10 M4 SD Card Guard, LUT Pack Loader (A:\GF10LUTS.BIN), Persistent Config (A:\GF10.CFG)
 * and Crash-Loop Breaker (A:\GF10.RUN).
 */
#include "m4_shared.h"

static const char PACK_PATH[] = "A:\\GF9LUTS.BIN";
static const char ZCFG_PATH[] = "A:\\ZPITT.CFG";
static const char RUN_PATH[]  = "A:\\GF9.RUN";

#define CARD_SETTLE_MS 2000u

static int known_slot = -1;
static u32 s_card_was = 1u;
static u32 s_card_back_ms = 0u;
static u32 s_last_remount = 0u;
static u32 s_reload_pending = 0u;

int card_is_present(void)
{
    /* OS Drive 0 (A:\ SD card) mount status @ 0x01E95AE8 (live-verified on GF10 v1.2!):
     *   0 = unmounted / card out
     *   non-zero (e.g. 3 = mounted RW) = SD card mounted and ready
     */
    return (p_peek32(GF10_DRV0_STATUS_U32) != 0u) ? 1 : 0;
}

void card_note_remount(u32 now)
{
    s_card_was = 1u;
    s_card_back_ms = now ? now : 1u;
    s_reload_pending = 1u;
    g_ctrl.card_events++;
    p_dmb();
}

int card_fs_ready(u32 now)
{
    int present = card_is_present();
    u32 rc = journal_remount_cnt();
    if (rc != s_last_remount) {
        s_last_remount = rc;
        card_note_remount(now);
    }
    if (!present) {
        if (s_card_was) {
            s_card_was = 0u;
            s_card_back_ms = 0u;
            g_ctrl.card_events++;
            p_dmb();
        }
        return 0;
    }
    if (!s_card_was) {
        card_note_remount(now);
        return 0;
    }
    if (s_card_back_ms) {
        u32 wait_ms = (g_ctrl.boot_flags & 2u) ? 50u : CARD_SETTLE_MS;
        if ((u32)(now - s_card_back_ms) < wait_ms) {
            return 0;
        }
        s_card_back_ms = 0u;
    }
    return 1;
}

int card_take_reload_pending(void)
{
    if (!s_reload_pending) {
        return 0;
    }
    s_reload_pending = 0u;
    return 1;
}

int read_all(fs_file_t *f,void *dst,u32 len){
    u8 *p=dst;
    while(len){
        key_heartbeat_reset();disp_alive();
        s32 n=fw_fs_read(f,p,len);
        if(n<=0 || (u32)n>len)return 0;
        len-=n;p+=n;
    }
    return 1;
}

int sdpack_load_luts(void)
{
    /* F-01: pack reload is not proof of a different SD card. */
    /* Fail-closed: invalidate pack_ready & active_lut_idx before touching PACK_BUF_VA */
    g_ctrl.pack_ready = 0u;
    g_ctrl.pack_count = 0u;
    g_ctrl.pack_total_size = 0u;
    g_ctrl.fs_read_bytes = 0u;
    g_ctrl.hdr_crc_calc = 0u;
    g_ctrl.pay_crc_calc = 0u;
    g_ctrl.entries_crc_ok = 0u;
    g_ctrl.fail_stage = 0u;
    g_ctrl.fs_open_rc = -1;
    g_ctrl.fs_close_rc = -1;
    p_dmb();

    if (!card_is_present()) {
        g_ctrl.active_lut_idx = 0u;
        g_ctrl.fail_stage = 8u; /* NO_CARD */
        p_dmb();
        return -8;
    }

    fs_file_t f;
    p_memset(&f, 0, sizeof(f));
    key_heartbeat_reset();
    disp_alive();

    s32 rc = fw_fs_open(&f, PACK_PATH, 2, 0);
    g_ctrl.fs_open_rc = rc;
    if (rc < 0) {
        g_ctrl.active_lut_idx = 0u;
        g_ctrl.fail_stage = 1u;
        p_dmb();
        return -1;
    }

    u8 *buf = (u8 *)M4_PACK_BUF_VA;
    if (!read_all(&f,buf,GF10LUTS_HEADER_SIZE)) {
        g_ctrl.fs_close_rc = fw_fs_close(&f);
        g_ctrl.active_lut_idx = 0u;
        g_ctrl.fail_stage = 2u;
        p_dmb();
        return -2;
    }
    g_ctrl.fs_read_bytes = GF10LUTS_HEADER_SIZE;

    const gf10luts_header_t *hdr = (const gf10luts_header_t *)buf;
    u32 magic = p_peek32(M4_PACK_BUF_VA);
    if (magic != GF10LUTS_MAGIC_U32 ||
        hdr->version != GF10LUTS_VERSION ||
        hdr->header_size != GF10LUTS_HEADER_SIZE ||
        hdr->entry_size != GF10LUTS_ENTRY_SIZE ||
        hdr->count < 1u ||
        hdr->count > GF10LUTS_MAX_ENTRIES) {
        g_ctrl.fs_close_rc = fw_fs_close(&f);
        g_ctrl.active_lut_idx = 0u;
        g_ctrl.fail_stage = 3u;
        p_dmb();
        return -3;
    }

    u32 payload_len = (u32)hdr->count * GF10LUTS_ENTRY_SIZE;
    u32 expected_total = GF10LUTS_HEADER_SIZE + payload_len;
    if (hdr->total_size != expected_total || expected_total > M4_PACK_BUF_MAX) {
        g_ctrl.fs_close_rc = fw_fs_close(&f);
        g_ctrl.active_lut_idx = 0u;
        g_ctrl.fail_stage = 3u;
        p_dmb();
        return -3;
    }

    u32 hcrc = p_crc32(buf, 20u);
    g_ctrl.hdr_crc_calc = hcrc;
    if (hcrc != hdr->header_crc32) {
        g_ctrl.fs_close_rc = fw_fs_close(&f);
        g_ctrl.active_lut_idx = 0u;
        g_ctrl.fail_stage = 4u;
        p_dmb();
        return -4;
    }

    int full=read_all(&f,buf+GF10LUTS_HEADER_SIZE,payload_len);
    g_ctrl.fs_close_rc=fw_fs_close(&f);
    if(!full || g_ctrl.fs_close_rc<0){
        g_ctrl.active_lut_idx=0;g_ctrl.fail_stage=5;p_dmb();return -5;
    }
    g_ctrl.fs_read_bytes=expected_total;
    key_heartbeat_reset();
    disp_alive();

    u32 pcrc = p_crc32(buf + GF10LUTS_HEADER_SIZE, payload_len);
    g_ctrl.pay_crc_calc = pcrc;
    if (pcrc != hdr->payload_crc32) {
        g_ctrl.active_lut_idx = 0u;
        g_ctrl.fail_stage = 6u;
        p_dmb();
        return -6;
    }

    u32 count = hdr->count;
    for (u32 i = 0; i < count; i++) {
        key_heartbeat_reset();
        disp_alive();
        const gf10luts_entry_t *ent =
            (const gf10luts_entry_t *)(buf + GF10LUTS_HEADER_SIZE + i * GF10LUTS_ENTRY_SIZE);
        u32 ecrc = p_crc32(ent->packed_table, GF10LUTS_HW_WORDS * 4u);
        if (ecrc != ent->entry_crc32) {
            g_ctrl.active_lut_idx = 0u;
            g_ctrl.fail_stage = 7u;
            p_dmb();
            return -7;
        }
        g_ctrl.entries_crc_ok = i + 1u;
    }

    g_ctrl.pack_count = count;
    g_ctrl.pack_total_size = expected_total;
    p_dmb();
    g_ctrl.pack_ready = M4_MAGIC_RDY1;
    g_ctrl.fail_stage = 0u;
    p_dmb();
    return 0;
}

const char *sdpack_get_name(u32 idx1)
{
    if (g_ctrl.pack_ready != M4_MAGIC_RDY1 || idx1 < 1u || idx1 > g_ctrl.pack_count) {
        return "";
    }
    const gf10luts_entry_t *ent =
        (const gf10luts_entry_t *)(M4_PACK_BUF_VA + GF10LUTS_HEADER_SIZE + (idx1 - 1u) * GF10LUTS_ENTRY_SIZE);
    return ent->name;
}

u8 sdpack_get_strength(u32 idx1)
{
    if (g_ctrl.pack_ready != M4_MAGIC_RDY1 || idx1 < 1u || idx1 > g_ctrl.pack_count) {
        return 0u;
    }
    const gf10luts_entry_t *ent =
        (const gf10luts_entry_t *)(M4_PACK_BUF_VA + GF10LUTS_HEADER_SIZE + (idx1 - 1u) * GF10LUTS_ENTRY_SIZE);
    return ent->strength_pct;
}

u8 sdpack_get_cube_size(u32 idx1)
{
    if (g_ctrl.pack_ready != M4_MAGIC_RDY1 || idx1 < 1u || idx1 > g_ctrl.pack_count) {
        return 0u;
    }
    const gf10luts_entry_t *ent =
        (const gf10luts_entry_t *)(M4_PACK_BUF_VA + GF10LUTS_HEADER_SIZE + (idx1 - 1u) * GF10LUTS_ENTRY_SIZE);
    return ent->src_cube_size;
}

void clear_pack_fields(zpitt_cfg_t *cfg)
{
    cfg->mix_idx = cfg->mix_pct = cfg->fav_only = 0u;
    cfg->fav_lo = cfg->fav_hi = 0u;
}

static void clean_recipe(zpitt_cfg_t *cfg);
static int legacy_recipe(zpitt_cfg_t *out_cfg)
{
    if (!out_cfg) {
        return -1;
    }
    zpitt_cfg_defaults(out_cfg);
    if (!card_is_present()) {
        return -20;
    }
    fs_file_t f;
    u8 raw[40];
    p_memset(&f, 0, sizeof(f));
    p_memset(raw, 0, sizeof(raw));
    key_heartbeat_reset();
    disp_alive();

    s32 rc = fw_fs_open(&f, ZCFG_PATH, 2, 0);
    if (rc < 0) {
        return -1;
    }
    s32 n = fw_fs_read(&f, raw, sizeof(raw));
    fw_fs_close(&f);
    key_heartbeat_reset();
    disp_alive();

    zpitt_cfg_t tmp;
    zpitt_cfg_defaults(&tmp);

    if (n == (s32)sizeof(zpitt_cfg_t)) {
        p_memcpy(&tmp, raw, sizeof(tmp));
        if (tmp.magic != M4_MAGIC_ZPT1 || tmp.version != 2u) {
            return -2;
        }
        if (p_crc32(raw, sizeof(tmp) - 4u) != tmp.crc32) {
            return -3;
        }
    } else if (n == 32) {
        /* Backward-compatible load of v1 32-byte ZPITT.CFG (tone fields stay 0) */
        u32 magic = *(const u32 *)(raw + 0);
        u16 ver = *(const u16 *)(raw + 4);
        u32 file_crc = *(const u32 *)(raw + 28);
        if (magic != M4_MAGIC_ZPT1 || ver != 1u) {
            return -2;
        }
        if (p_crc32(raw, 28u) != file_crc) {
            return -3;
        }
        p_memcpy(&tmp, raw, 24u);
        tmp.version = 2u;
    } else {
        return -2;
    }

    clean_recipe(&tmp);
    *out_cfg = tmp;
    return 0;
}

static void clean_recipe(zpitt_cfg_t *cfg)
{
    zpitt_cfg_t tmp = *cfg;
    /* Sanitize loaded ranges defensively */
    if (tmp.strength_pct > 100u) tmp.strength_pct = 100u;
    if (tmp.mix_idx > GF10LUTS_MAX_ENTRIES) tmp.mix_idx = 0u;
    if (tmp.mix_pct > 100u) tmp.mix_pct = 0u;
    if (tmp.fade < 0) tmp.fade = 0;
    if (tmp.fade > 10) tmp.fade = 10;
    if (tmp.sat < -5) tmp.sat = -5;
    if (tmp.sat > 5) tmp.sat = 5;
    if (tmp.temp < -5) tmp.temp = -5;
    if (tmp.temp > 5) tmp.temp = 5;
    if (tmp.tint < -5) tmp.tint = -5;
    if (tmp.tint > 5) tmp.tint = 5;
    if (tmp.contrast < -5) tmp.contrast = -5;
    if (tmp.contrast > 5) tmp.contrast = 5;
    if (tmp.highlights < -5) tmp.highlights = -5;
    if (tmp.highlights > 5) tmp.highlights = 5;
    if (tmp.shadows < -5) tmp.shadows = -5;
    if (tmp.shadows > 5) tmp.shadows = 5;
    if (tmp.whites < -5) tmp.whites = -5;
    if (tmp.whites > 5) tmp.whites = 5;
    if (tmp.blacks < -5) tmp.blacks = -5;
    if (tmp.blacks > 5) tmp.blacks = 5;
    if (tmp.ui_opacity > 2u) tmp.ui_opacity = 0u;
    tmp.mini_mode = tmp.mini_mode ? 1u : 0u;
    tmp.fav_only  = tmp.fav_only  ? 1u : 0u;

    *cfg = tmp;
}

/* Two self-contained 60-byte snapshots. The newest intact record wins;
 * only then compare its pack identity. Never recover indices from an
 * unrelated pack. Legacy files are left untouched. */
typedef struct {
    u32 magic, serial, pack;
    u16 index, last;
    zpitt_cfg_t recipe;
    u32 crc;
} snapshot_t;
typedef char check_snapshot[sizeof(snapshot_t)==60 ? 1 : -1];
#define SNAP_MAGIC 0x34434647u
static const char slots[2][13] = {"A:\\GF9A.CFG", "A:\\GF9B.CFG"};

static u8 film;
static int slot_io(u32 slot, snapshot_t *r, int writing)
{
    fs_file_t f;
    p_memset(&f, 0, sizeof(f));
    key_heartbeat_reset();
    disp_alive();
    char path[]="A:\\G9F\\C00A.DAT";
    path[8]+=film/10;path[9]+=film%10;path[10]+=slot;
    if (fw_fs_open(&f, film?path:slots[slot], writing ? 1 : 2, writing) < 0) return -10;
    s32 n = writing ? fw_fs_write(&f, r, sizeof(*r)) :
                      (read_all(&f,r,sizeof(*r))?(s32)sizeof(*r):0);
    s32 close_rc = fw_fs_close(&f);
    key_heartbeat_reset();
    disp_alive();
    if (close_rc < 0 || n != (s32)sizeof(*r)) return -11;
    if (writing) return 0;
    if (r->magic != SNAP_MAGIC || r->index > 64u || r->last > 64u ||
        r->crc != p_crc32((const u8 *)r, sizeof(*r)-4u)) return -12;
    return 0;
}

/* Refuse to overwrite a previously confirmed slot on a transient read error.
 * Only a fresh startup can adopt an older generation. Keep the watermark
 * even if the record belongs to a different LUT pack. */

static u32 known_serial, known_crc;

static int latest(snapshot_t *out)
{
    snapshot_t b;
    int a_ok = slot_io(0, out, 0)==0;
    if (slot_io(1, &b, 0)==0 && (!a_ok || (s32)(b.serial - out->serial) > 0)) {
        *out = b;
        return 1;
    }
    return a_ok ? 0 : -1;
}


int settings_load(zpitt_cfg_t *cfg, u32 *index, u32 *last)
{
    snapshot_t r;
    int slot = latest(&r);
    if (slot < 0) {
        /* A v1/v2 recipe has no pack identity. Import only scalar controls. */
        legacy_recipe(cfg);
        clear_pack_fields(cfg);
        return -1;
    }
    known_serial = r.serial;
    known_crc = r.crc;
    known_slot = slot;
    *cfg = r.recipe;
    clean_recipe(cfg);
    if (r.pack != g_ctrl.pay_crc_calc || r.index > g_ctrl.pack_count ||
        r.last > g_ctrl.pack_count) {
        clear_pack_fields(cfg);
        return -2;
    }
    *index = r.index;
    *last = r.last;
    g_ctrl.cfg_loaded = 1u;
    return 0;
}

int settings_save(const zpitt_cfg_t *cfg, u32 index, u32 last)
{
    if (!card_is_present() || g_ctrl.pack_ready != M4_MAGIC_RDY1 ||
        index > g_ctrl.pack_count || last > g_ctrl.pack_count) return -20;
    snapshot_t r, check;
    int old = latest(&check);
    /* Revalidate first, before opening either file for writing.
     * A wrapped serial of zero is also valid when a slot is known. */
    if (old < 0) {
        if (known_serial != 0 || known_slot >= 0) return -14;
    } else {
        if ((known_slot >= 0 || known_serial != 0) &&
            ((s32)(check.serial - known_serial) < 0 ||
             (check.serial == known_serial &&
              (old != known_slot || check.crc != known_crc)))) return -14;
        known_slot = old;
        known_serial = check.serial;
        known_crc = check.crc;
    }
    u32 target = old == 0 ? 1 : 0;
    r.magic = SNAP_MAGIC;
    r.serial = old < 0 ? 1 : check.serial + 1;
    r.pack = g_ctrl.pay_crc_calc;
    r.index = (u16)index;
    r.last = (u16)last;
    r.recipe = *cfg;
    r.recipe.crc32 = 0; /* Outer CRC covers these bytes too. */
    r.crc = p_crc32((const u8 *)&r, sizeof(r)-4u);
    int rc = slot_io(target, &r, 1);
    if (rc != 0) return rc;
    if (slot_io(target, &check, 0) || check.crc != r.crc) return -13;
    known_slot = (int)target;
    known_serial = r.serial;
    known_crc = r.crc;
    g_ctrl.cfg_saved_cnt++;
    return 0;
}


/* ---- Crash-Loop Breaker (A:\GF10.RUN) ---- */
int run_fuse_read(void)
{
    if (!card_is_present()) {
        return 0;
    }
    fs_file_t f;
    char b[16];
    p_memset(&f, 0, sizeof(f));
    p_memset(b, 0, sizeof(b));
    key_heartbeat_reset();
    disp_alive();

    s32 rc = fw_fs_open(&f, RUN_PATH, 2, 0);
    if (rc < 0) {
        return 0; /* Missing -> clean first boot */
    }
    s32 n = fw_fs_read(&f, b, sizeof(b) - 1u);
    fw_fs_close(&f);
    key_heartbeat_reset();
    disp_alive();

    if (n >= 4 && b[0] == 's' && b[1] == 'k' && b[2] == 'i' && b[3] == 'p') {
        return 2; /* Previous boot was skipped */
    }
    if (n >= 8 && b[0] == 's' && b[1] == 't' && b[2] == 'a' && b[3] == 'r' &&
        b[4] == 't' && b[5] == 'i' && b[6] == 'n' && b[7] == 'g') {
        return 1; /* Previous boot crashed before reaching "ready" -> TRIP FUSE! */
    }
    return 0;
}

int run_fuse_write(const char *tag)
{
    if (!card_is_present() || !tag) {
        return -20;
    }
    u32 len = 0u;
    while (tag[len] && len < 16u) {
        len++;
    }
    fs_file_t f;
    p_memset(&f, 0, sizeof(f));
    key_heartbeat_reset();
    disp_alive();

    s32 rc = fw_fs_open(&f, RUN_PATH, 1, 1);
    if (rc < 0) {
        return -1;
    }
    s32 n = fw_fs_write(&f, tag, len);
    fw_fs_close(&f);
    key_heartbeat_reset();
    disp_alive();
    return (n == (s32)len) ? 0 : -2;
}

/* Paired pre-seeded records. Both must be readable before replacing the older one. */
int custom_io(u8 id,u8 n,zpitt_cfg_t *cfg,int save){
    snapshot_t a,b;
    if(!id || id>64 || n<1 || n>3 || g_ctrl.pack_ready!=M4_MAGIC_RDY1)return 0;
    film=id;
    int x=slot_io(0,&a,0),y=slot_io(1,&b,0);
    film=0;
    if(!x && (a.index!=id || a.pack!=g_ctrl.pay_crc_calc))x=-1;
    if(!y && (b.index!=id || b.pack!=g_ctrl.pay_crc_calc))y=-1;
    if((x&&y) || (save&&(x||y)))return 0;
    int target=x||(!y&&(s32)(b.serial-a.serial)>0)?0:1;
    if(!target)a=b;
    u8 *p=(u8*)&a.recipe+10*(n-1);
    static const u8 off[]={6,9,10,11,12,24,25,26,27,28};
    for(int i=0;i<10;i++){
        u8 *v=(u8*)cfg+off[i];
        if(save)p[i]=*v;
        else if(i==0?p[i]>100:i==1?p[i]>10:(int8_t)p[i]<-5||(int8_t)p[i]>5)return 0;
    }
    if(!save){
        for(int i=0;i<10;i++)((u8*)cfg)[off[i]]=p[i];
        return 1;
    }
    a.serial++;a.crc=p_crc32((const u8*)&a,sizeof(a)-4);
    film=id;
    int ok=!slot_io(target,&a,1)&&!slot_io(target,&b,0)&&a.crc==b.crc;
    film=0;
    return ok;
}
