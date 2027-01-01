    .syntax unified
    .thumb
    .text

/* ---- Inner-shareable I-cache + Branch Predictor invalidate on all 4 cores ---- */
    .global nv_icache_all_cores
    .thumb_func
nv_icache_all_cores:
    movs r0, #0
    mcr p15, 0, r0, c7, c1, 0       @ ICIALLUIS
    mcr p15, 0, r0, c7, c1, 6       @ BPIALLIS
    dsb sy
    isb sy
    bx lr

/* ---- Dynamic ISP 3D LUT Hook (entered via GF9 v1.2 0x002E1802 -> 0x0003CF24 relay) ----
 * Exact M2/M3 live-verified ISP contract:
 *   r0 = desc ptr; [r0+4] <= 1 (type0 liveview / type1 JPEG); [r0+0x30] == 0x16
 *   dst = [r0] + 0x14E4: +0x0C..+0xB77 = 731 words (729 LUT + 2 sig), +4=7, +6=0, +8=7
 *   Always finishes by calling GF9 v1.2 stock consumer 0x002E1BA3(desc).
 */
    .global gf10_lut_hook
    .thumb_func
gf10_lut_hook:
    push {r3, r4, r5, r6, r7, lr}
    mov r4, r0

    /* 1. Withdrawal guard: if [0x002E1802] low halfword was restored to 0xF000, invalidate I-cache & call stock */
    ldr r3, .L_lut_site
    ldrh r3, [r3]
    movw r2, #0xf000
    cmp r3, r2
    beq .L_lut_withdrawn

    /* 2. Verify g_ctrl @ 0x00800100 magic == "M4CT" */
    ldr r7, .L_ctrl_va
    ldr r3, [r7, #0]
    ldr r2, .L_magic_m4ct
    cmp r3, r2
    bne .L_lut_call_stock

    /* Increment hook_calls (+0x5C = 92) */
    ldr r3, [r7, #92]
    adds r3, r3, #1
    str r3, [r7, #92]

    /* 3. Only apply on type0 (liveview) or type1 (JPEG) with cmd == 0x16 */
    ldrb r3, [r4, #4]
    cmp r3, #1
    bhi .L_lut_call_stock
    ldrb r3, [r4, #0x30]
    cmp r3, #0x16
    bne .L_lut_call_stock

    /* 4. Check pack_ready (+0x3C = 60) == "RDY1" and 1 <= active_lut_idx (+0x58 = 88) <= pack_count (+0x40 = 64) <= 64 */
    ldr r3, [r7, #60]
    ldr r2, .L_magic_rdy1
    cmp r3, r2
    bne .L_lut_call_stock

    ldr r5, [r7, #88]
    cbz r5, .L_lut_call_stock
    ldr r2, [r7, #64]
    cmp r2, #64
    bhi .L_lut_call_stock
    cmp r5, r2
    bhi .L_lut_call_stock

    /* Check optional synthesized LUT override VA (whitelisted ping-pong 0x00862000 / 0x00863000) */
    ldr r2, .L_lut_override_ptr
    ldr r1, [r2]
    ldr r2, .L_synth_buf0
    cmp r1, r2
    beq .L_lut_src_ready
    ldr r2, .L_synth_buf1
    cmp r1, r2
    beq .L_lut_src_ready

    /* Default fast path: src = 0x00810040 + (active_lut_idx - 1) * 0x0B90 (2960) */
    subs r3, r5, #1
    movw r2, #2960
    mul r1, r3, r2
    ldr r2, .L_pack_first_tbl
    add r1, r1, r2

.L_lut_src_ready:
    /* dst_hdr = [r4] + 0x14E4, dst_tbl = dst_hdr + 0x0C */
    ldr r6, [r4]
    add.w r6, r6, #0x1400
    adds r6, r6, #0xe4
    adds r0, r6, #0x0c

    movw r2, #731
.L_lut_copy:
    ldr r3, [r1], #4
    str r3, [r0], #4
    subs r2, r2, #1
    bne .L_lut_copy

    movs r3, #7
    strb r3, [r6, #4]               @ flags = 7
    movs r2, #0
    strh r2, [r6, #6]               @ reserved = 0
    str r3, [r6, #8]                @ mode = 7

    ldr r3, [r7, #96]               @ lut_applied_calls (+0x60)
    adds r3, r3, #1
    str r3, [r7, #96]
    str r5, [r7, #100]              @ lut_last_idx (+0x64)

.L_lut_call_stock:
    mov r0, r4
    ldr r3, .L_lut_stock_entry
    blx r3
    pop {r3, r4, r5, r6, r7, pc}

.L_lut_withdrawn:
    movs r0, #0
    mcr p15, 0, r0, c7, c1, 0       @ ICIALLUIS
    mcr p15, 0, r0, c7, c1, 6       @ BPIALLIS
    dsb sy
    isb sy
    b .L_lut_call_stock

    .balign 4
.L_lut_site:         .word 0x002e1802
.L_ctrl_va:          .word 0x00800100
.L_pack_first_tbl:   .word 0x00810040
.L_magic_m4ct:       .word 0x4d344354
.L_magic_rdy1:       .word 0x52445931
.L_lut_stock_entry:  .word 0x002e1ba3
.L_lut_override_ptr: .word g_lut_override_va
.L_synth_buf0:       .word 0x00862000
.L_synth_buf1:       .word 0x00863000

/* ---- Key scan trampoline: replaces "bl 0x130C76" at KEY_SITE (0x00130F36 v1.2) ---- */
    .global gf10_key_tramp
    .thumb_func
gf10_key_tramp:
    push {r4, lr}
    mov r4, r0                      @ r4 = ks
    ldr r12, .L_key_scan
    blx r12                         @ call real firmware key_scan(ks)
    mov r0, r4
    bl key_after                    @ filter / record keys
    pop {r4, pc}
    .balign 4
.L_key_scan:
    .word 0x00130c77                @ GF9 v1.2 KEY_SCAN (0x130C76) | 1 (Thumb)

/* ---- Display swap funnel trampoline: entered via b.w from GF9 SWAP_SITE (0x00964448) ---- */
    .global gf10_disp_swap_tramp
    .thumb_func
gf10_disp_swap_tramp:
    push {r4, r5, r6, lr}
    mov r4, r0                      @ r4 = EGLSurface
    mov r5, r1                      @ r5 = int *idx_out
    ldr r2, [sp, #28]               @ r2 = caller return address into SWAP_WRAPPER caller
    bl disp_swap_pre
    cbz r0, .L_swap_suppressed
    mov r0, r4
    mov r1, r5
    bl gf10_disp_swap_orig
    mov r6, r0
    mov r0, r4
    mov r1, r5
    ldr r2, [sp, #28]
    bl disp_swap_post
    mov r0, r6
    pop {r4, r5, r6, pc}
.L_swap_suppressed:
    movs r0, #1
    pop {r4, r5, r6, pc}

    .thumb_func
gf10_disp_swap_orig:
    ldr r2, .L_swap_lit
    push {r4, r5, r6, lr}
    ldr r12, .L_swap_cont
    bx r12
    .balign 4
.L_swap_lit:
    .word 0x03805C38                @ GF10_SWAP_LIT
.L_swap_cont:
.word 0x0096444d                @ GF9_SWAP_CONT pointer: entry 0x0096444c | Thumb bit (for bx r12)

/* ---- Plane-6 display source shims: replace bl 0x0D958C at SRC_SITE0 / SRC_SITE1 ---- */
    .global gf10_disp_src_tramp0
    .thumb_func
gf10_disp_src_tramp0:
    movs r2, #0
    b.w disp_setsrc

    .global gf10_disp_src_tramp1
    .thumb_func
gf10_disp_src_tramp1:
    movs r2, #1
    b.w disp_setsrc
