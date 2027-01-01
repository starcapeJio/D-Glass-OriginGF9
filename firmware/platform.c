/*
 * GF10 M4 Platform Layer: RTOS, FS, Cache, IRQ Lock, CRC32 & Journal-Backed Multi-Core Patching.
 */
#include "m4_shared.h"

extern void nv_icache_all_cores(void);

/* ---- Minimal libc ---- */
void *memcpy(void *dst, const void *src, unsigned int n)
{
    u8 *d = (u8 *)dst;
    const u8 *s = (const u8 *)src;
    if ((((u32)d | (u32)s) & 3u) == 0u) {
        u32 *dw = (u32 *)d;
        const u32 *sw = (const u32 *)s;
        while (n >= 4u) {
            *dw++ = *sw++;
            n -= 4u;
        }
        d = (u8 *)dw;
        s = (const u8 *)sw;
    }
    while (n--) {
        *d++ = *s++;
    }
    return dst;
}

void *memset(void *dst, int c, unsigned int n)
{
    u8 *d = (u8 *)dst;
    u8 b = (u8)c;
    if ((((u32)d) & 3u) == 0u && n >= 16u) {
        u32 w = (u32)b | ((u32)b << 8) | ((u32)b << 16) | ((u32)b << 24);
        u32 *dw = (u32 *)d;
        while (n >= 4u) {
            *dw++ = w;
            n -= 4u;
        }
        d = (u8 *)dw;
    }
    while (n--) {
        *d++ = b;
    }
    return dst;
}

void *p_memcpy(void *dst, const void *src, u32 n) { return memcpy(dst, src, n); }
void *p_memset(void *dst, int c, u32 n) { return memset(dst, c, n); }

void __aeabi_memcpy(void *d, const void *s, u32 n)  { memcpy(d, s, n); }
void __aeabi_memcpy4(void *d, const void *s, u32 n) { memcpy(d, s, n); }
void __aeabi_memcpy8(void *d, const void *s, u32 n) { memcpy(d, s, n); }
void __aeabi_memset(void *d, u32 n, int c)          { memset(d, c, n); }
void __aeabi_memset4(void *d, u32 n, int c)         { memset(d, c, n); }
void __aeabi_memset8(void *d, u32 n, int c)         { memset(d, c, n); }
void __aeabi_memclr(void *d, u32 n)                 { memset(d, 0, n); }
void __aeabi_memclr4(void *d, u32 n)                { memset(d, 0, n); }
void __aeabi_memclr8(void *d, u32 n)                { memset(d, 0, n); }

/* ---- Firmware RTOS / Cache / FS Wrappers ---- */
u32 fw_sys_ticks(void)
{
    return ((u32 (*)(void))(GF10_SYS_TICKS | 1u))();
}

void fw_dly_tsk(u32 ms)
{
    ((void (*)(u32))(GF10_DLY_TSK | 1u))(ms);
}

s32 fw_acre_tsk(const T_CTSK *pk)
{
    return ((s32 (*)(const T_CTSK *))(GF10_ACRE_TSK | 1u))(pk);
}

/* CRITICAL: ARM-mode kernel routines MUST have bit 0 == 0! */
u32 fw_irq_lock(void)
{
    return ((u32 (*)(void))(GF10_IRQ_LOCK_ARM))();
}

void fw_irq_restore(u32 st)
{
    ((void (*)(u32))(GF10_IRQ_RESTORE_ARM))(st);
}

void fw_dcache_clean(const void *addr, u32 len)
{
    ((void (*)(const void *, u32))(GF10_DCACHE_CLEAN))(addr, len);
}

void fw_dcache_clean_inv(const void *addr, u32 len)
{
    ((void (*)(const void *, u32))(GF10_DCACHE_CLEAN_INV))(addr, len);
}

void fw_icache_inv_all_cores(void)
{
    nv_icache_all_cores();
}

s32 fw_fs_open(fs_file_t *f, const char *path, s32 mode, s32 access)
{
    return ((s32 (*)(fs_file_t *, const char *, s32, s32))(GF10_FS_OPEN | 1u))(f, path, mode, access);
}

s32 fw_fs_close(fs_file_t *f)
{
    return ((s32 (*)(fs_file_t *))(GF10_FS_CLOSE | 1u))(f);
}

s32 fw_fs_read(fs_file_t *f, void *buf, u32 len)
{
    return ((s32 (*)(fs_file_t *, void *, u32))(GF10_FS_READ | 1u))(f, buf, len);
}

s32 fw_fs_write(fs_file_t *f, const void *buf, u32 len)
{
    return ((s32 (*)(fs_file_t *, const void *, u32))(GF10_FS_WRITE | 1u))(f, buf, len);
}

/* ---- Thumb-2 Branch Encoding & Multi-Core Safe Patching ---- */
int p_enc_branch(u32 at, u32 to, int link, u8 out[4])
{
    s32 off = (s32)((to & ~1u) - (at + 4u));
    if (off < -0x1000000 || off > 0xFFFFFE || (off & 1)) {
        return -1;
    }
    u32 o = (u32)off;
    u32 s = (o >> 24) & 1u;
    u32 i1 = (o >> 23) & 1u;
    u32 i2 = (o >> 22) & 1u;
    u32 j1 = (~(i1 ^ s)) & 1u;
    u32 j2 = (~(i2 ^ s)) & 1u;
    u16 h1 = (u16)(0xF000u | (s << 10) | ((o >> 12) & 0x3FFu));
    u16 h2 = (u16)((link ? 0xD000u : 0x9000u) | (j1 << 13) | (j2 << 11) | ((o >> 1) & 0x7FFu));
    out[0] = (u8)(h1 & 0xFFu);
    out[1] = (u8)(h1 >> 8);
    out[2] = (u8)(h2 & 0xFFu);
    out[3] = (u8)(h2 >> 8);
    return 0;
}

int p_same4(u32 addr, const u8 orig[4])
{
    for (u32 i = 0; i < 4u; i++) {
        if (p_peek8(addr + i) != orig[i]) {
            return 0;
        }
    }
    return 1;
}

static u32 peek_u32_2aligned(u32 addr)
{
    return (u32)p_peek16(addr) | ((u32)p_peek16(addr + 2u) << 16);
}

void p_code_restore_raw(u32 addr, const u8 b[4])
{
    u32 st = fw_irq_lock();
    if ((addr & 3u) == 0u) {
        u32 w = (u32)b[0] | ((u32)b[1] << 8) | ((u32)b[2] << 16) | ((u32)b[3] << 24);
        *(volatile u32 *)addr = w;
    } else {
        u16 lo = (u16)b[0] | ((u16)b[1] << 8);
        u16 hi = (u16)b[2] | ((u16)b[3] << 8);
        ((volatile u16 *)addr)[1] = hi;
        ((volatile u16 *)addr)[0] = lo;
    }
    fw_irq_restore(st);
    fw_dcache_clean((const void *)(addr & ~0x3Fu), 0x80u);
    fw_icache_inv_all_cores();
}

void p_code_restore16_raw(u32 addr, u16 val)
{
    u32 st = fw_irq_lock();
    *(volatile u16 *)addr = val;
    fw_irq_restore(st);
    fw_dcache_clean((const void *)(addr & ~0x3Fu), 0x80u);
    fw_icache_inv_all_cores();
}

void p_code_patch(u32 addr, const u8 b[4])
{
    u32 orig = peek_u32_2aligned(addr);
    u32 mine = (u32)b[0] | ((u32)b[1] << 8) | ((u32)b[2] << 16) | ((u32)b[3] << 24);
    journal_record(addr, 4u, orig, mine);
    p_code_restore_raw(addr, b);
}

void p_code_patch16(u32 addr, u16 val)
{
    u32 orig = (u32)p_peek16(addr);
    journal_record(addr, 2u, orig, (u32)val);
    p_code_restore16_raw(addr, val);
}

/* ---- Standard IEEE 802.3 CRC-32 ---- */
u32 p_crc32(const u8 *buf, u32 len)
{
    u32 crc = 0xFFFFFFFFu;
    for (u32 i = 0; i < len; i++) {
        crc ^= (u32)buf[i];
        for (int bit = 0; bit < 8; bit++) {
            if (crc & 1u) {
                crc = (crc >> 1) ^ 0xEDB88320u;
            } else {
                crc >>= 1;
            }
        }
    }
    return ~crc;
}
