/*
 * GF10 M4 Warm-Reboot Unhook Journal @ 0x0090A800 ("GF1J", strictly outside 0x00800000..0x0086FFFF).
 *
 * Works in lockstep with the Flash SD Boot Stub (m4_src/boot_stub.S):
 *   - Every runtime patch records (addr, len=2|4, orig, mine) BEFORE modifying firmware memory.
 *   - On hot SD card eject/re-insert while worker is alive: boot stub & gf10ldr_entry detect
 *     the live TCB (magic=="THRD" && tcb[0xD8]==task_fn && j->alive=="ALIV") and leave RAM untouched.
 *   - On warm power-switch restart (RAM preserved, old worker task gone): boot stub (and gf10ldr_entry
 *     for USB-direct loads) replays all entries newest-first, restoring every patched site to stock bytes!
 */
#include "m4_shared.h"

static inline volatile gf10_journal_t *jrnl_ptr(void)
{
    return (volatile gf10_journal_t *)M4_JOURNAL_VA;
}

static int jrnl_hdr_valid(const volatile gf10_journal_t *j)
{
    return (j->magic == M4_MAGIC_JRNL && j->inv == M4_MAGIC_JRNL_INV && j->n <= M4_JOURNAL_CAP);
}

int journal_is_alive(void)
{
    const volatile gf10_journal_t *j = jrnl_ptr();
    if (!jrnl_hdr_valid(j)) {
        return 0;
    }
    if (j->alive != M4_MAGIC_ALIV || j->task_fn == 0u) {
        return 0;
    }
    u32 t = j->tcb;
    if (t < 0x01E20000u || t >= 0x01E80000u || (t & 3u) != 0u) {
        return 0;
    }
    const volatile u32 *tcb = (const volatile u32 *)t;
    return (tcb[0] == GF10_TCB_MAGIC && tcb[0xD8u / 4u] == j->task_fn);
}

int journal_replay_if_dead(void)
{
    volatile gf10_journal_t *j = jrnl_ptr();
    if (!jrnl_hdr_valid(j)) {
        return 0;
    }
    if (journal_is_alive()) {
        return -1;
    }
    u32 n = j->n;
    if (n > M4_JOURNAL_CAP) {
        n = M4_JOURNAL_CAP;
    }
    int restored = 0;
    for (u32 i = n; i > 0u; i--) {
        u32 a = j->e[i - 1u].addr;
        u32 len = j->e[i - 1u].len;
        u32 orig = j->e[i - 1u].orig;
        u32 mine = j->e[i - 1u].mine;
        if ((a & 1u) != 0u || a < 0x00020000u || a >= 0x01000000u) {
            continue;
        }
        if (a >= 0x00800000u && a < 0x00920000u) {
            continue;
        }
        if (len == 2u) {
            if (p_peek16(a) == (u16)(mine & 0xFFFFu)) {
                p_code_restore16_raw(a, (u16)(orig & 0xFFFFu));
                restored++;
            }
        } else if (len == 4u) {
            u32 cur = (u32)p_peek16(a) | ((u32)p_peek16(a + 2u) << 16);
            if (cur == mine) {
                u8 b[4] = {
                    (u8)(orig & 0xFFu),
                    (u8)((orig >> 8) & 0xFFu),
                    (u8)((orig >> 16) & 0xFFu),
                    (u8)((orig >> 24) & 0xFFu),
                };
                p_code_restore_raw(a, b);
                restored++;
            }
        }
    }
    j->magic = 0u;
    j->inv = 0u;
    p_dmb();
    return restored;
}

void journal_begin(s32 tid, u32 task_fn)
{
    volatile gf10_journal_t *j = jrnl_ptr();
    u32 prev_gen = (j->magic == M4_MAGIC_JRNL || j->gen < 0x10000u) ? j->gen : 0u;
    j->magic = 0u;
    j->inv = 0u;
    p_dmb();
    j->n = 0u;
    j->tcb = (tid >= 1 && tid <= 300) ? (GF10_TCB_BASE + ((u32)(tid - 1)) * GF10_TCB_STRIDE) : 0u;
    j->task_fn = task_fn;
    j->alive = M4_MAGIC_ALIV;
    j->remount_cnt = 0u;
    j->gen = prev_gen + 1u;
    p_dmb();
    j->inv = M4_MAGIC_JRNL_INV;
    j->magic = M4_MAGIC_JRNL;
    p_dmb();
}

void journal_record(u32 addr, u32 len, u32 orig, u32 mine)
{
    volatile gf10_journal_t *j = jrnl_ptr();
    if (!jrnl_hdr_valid(j)) {
        return;
    }
    if (len != 2u && len != 4u) {
        return;
    }
    u32 st = fw_irq_lock();
    /* Update existing entry if same site/len, else append */
    for (u32 i = j->n; i > 0u; i--) {
        if (j->e[i - 1u].addr == addr && j->e[i - 1u].len == len) {
            j->e[i - 1u].mine = mine;
            fw_irq_restore(st);
            return;
        }
    }
    if (j->n < M4_JOURNAL_CAP) {
        u32 idx = j->n;
        j->e[idx].addr = addr;
        j->e[idx].len = len;
        j->e[idx].orig = orig;
        j->e[idx].mine = mine;
        p_dmb();
        j->n = idx + 1u;
    }
    fw_irq_restore(st);
}

void journal_end_clean(void)
{
    volatile gf10_journal_t *j = jrnl_ptr();
    j->alive = M4_MAGIC_STOP;
    j->magic = 0u;
    j->inv = 0u;
    j->n = 0u;
    p_dmb();
}

u32 journal_remount_cnt(void)
{
    const volatile gf10_journal_t *j = jrnl_ptr();
    return jrnl_hdr_valid(j) ? j->remount_cnt : 0u;
}
