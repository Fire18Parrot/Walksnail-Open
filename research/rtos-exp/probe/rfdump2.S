@ rfdump: hooked at the success return of rf8003s_init (0x8a096544).
@ Creates a periodic RTOS timer; its callback reads RF8003 registers 0..255 of
@ chip selects 0..7 (regs 0..0x7f) via the firmware's rf_read(chip, reg, &byte) (0x8a07e790),
@ 4 passes, into DDR for Linux. Output @ 0x8e800000:
@  +0 'RFD1' +4 hook state (1 ok, 0xee timer create failed) +8 timer handle
@  +0xc passes done +0x10 last nonzero rf_read rc +0x14 osTimerStart rc
@  +0x20.. per-pass error counts +0x100 + pass*0x400: sel0[128] .. sel7[128]
        .arm
        .text
        .equ OUT, 0x8e800000
        .equ osTimerNew, 0x8a005f8c
        .equ osTimerStart, 0x8a0060b0
        .equ rf_read, 0x8a07e790
        .global _start
_start:                                 @ hook entry (branched to, not called)
        push    {r0-r3, ip, lr}
        ldr     r3, =OUT
        ldr     r2, [r3]
        ldr     r1, =0x31444652          @ 'RFD1'
        cmp     r2, r1
        beq     hook_out                 @ already armed this boot
        str     r1, [r3]
        mov     r2, #0
        str     r2, [r3, #4]
        str     r2, [r3, #0xc]
        str     r2, [r3, #0x10]
        ldr     r0, =cb
        mov     r1, #1                   @ periodic
        mov     r2, #0
        mov     r3, #0
        bl      osTimerNew
        ldr     r3, =OUT
        str     r0, [r3, #8]
        cmp     r0, #0
        moveq   r2, #0xee
        beq     mark
        ldr     r1, =10000
        bl      osTimerStart
        ldr     r3, =OUT
        str     r0, [r3, #0x14]
        mov     r2, #1
mark:
        str     r2, [r3, #4]
        mov     r0, r3
        bl      clean
hook_out:
        pop     {r0-r3, ip, lr}
        ldm     sp, {r4, r5, r6, r7, fp, sp, pc}   @ original instruction

cb:
        push    {r4-r8, lr}
        ldr     r4, =OUT
        ldr     r5, [r4, #0xc]
        cmp     r5, #4
        bhs     cb_out
        add     r6, r4, #0x100
        add     r6, r6, r5, lsl #10
        mov     r7, #0
        mov     r8, #0
cb_loop:
        cmp     r8, #0x400
        bhs     cb_fin
        lsr     r0, r8, #7               @ chip select 0..7
        and     r1, r8, #0x7f            @ register 0..0x7f
        add     r2, r6, r8
        mrs     ip, cpsr
        push    {ip}
        cpsid   i
        bl      rf_read
        pop     {ip}
        msr     cpsr_c, ip
        cmp     r0, #0
        addne   r7, r7, #1
        strne   r0, [r4, #0x10]
        add     r8, r8, #1
        b       cb_loop
cb_fin:
        add     r0, r4, #0x20
        str     r7, [r0, r5, lsl #2]
        add     r5, r5, #1
        str     r5, [r4, #0xc]
        mov     r0, r4
        bl      clean
cb_out:
        pop     {r4-r8, pc}

clean:                                   @ clean 0x1000 bytes of D-cache from r0
        add     r1, r0, #0x1400
1:      mcr     p15, 0, r0, c7, c10, 1
        add     r0, r0, #64
        cmp     r0, r1
        blo     1b
        dsb     sy
        bx      lr
        .ltorg
