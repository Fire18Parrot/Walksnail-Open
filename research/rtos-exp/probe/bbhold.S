@ bbhold: hooked at the success return of rf8003s_init (0x8a096544), like rfdump2.
@ A periodic RTOS timer (2.5 s) runs 6 passes. Each pass masks IRQ+FIQ on the
@ RTOS core, so the firmware's search cannot step while we read (the radio
@ hardware keeps its last LO / receive setup), then:
@   passes 3..5 first spin ~200k BB reads (~50 ms) inside the hold
@   watch: every word 0x60680000..0x606807fc read 128x back to back
@   capture: 2048 back-to-back reads each of 0x4a4, 0x4a8, 0x528, 0x408,
@            and the word with the most changes in this pass's watch
@ Output DDR 0x8e800000 (Linux reads it with memtool):
@  +0x40 'BBH1' +0x44 hook state +0x48 timer handle +0x4c passes done +0x50 start rc
@  pass p at +0x1000 + p*0x10000:
@   +0x00 cntvct start (lo,hi) +0x08 after watch +0x10 after captures +0x18 after spin
@   +0x20 capture addresses[5]
@   +0x100 watch table: 512 x {first, last, changes, toggle(OR of x^first)}
@   +0x2400 + k*0x2000: capture k, 2048 words
        .arm
        .text
        .equ OUT, 0x8e800000
        .equ BB, 0x60680000
        .equ osTimerNew, 0x8a005f8c
        .equ osTimerStart, 0x8a0060b0
        .global _start
_start:
        push    {r0-r3, ip, lr}
        ldr     r3, =OUT
        ldr     r2, [r3, #0x40]
        ldr     r1, =0x31484242          @ 'BBH1'
        cmp     r2, r1
        beq     hook_out
        str     r1, [r3, #0x40]
        mov     r2, #0
        str     r2, [r3, #0x44]
        str     r2, [r3, #0x4c]
        ldr     r0, =cb
        mov     r1, #1                   @ periodic
        mov     r2, #0
        mov     r3, #0
        bl      osTimerNew
        ldr     r3, =OUT
        str     r0, [r3, #0x48]
        cmp     r0, #0
        moveq   r2, #0xee
        beq     mark
        ldr     r1, =2500
        bl      osTimerStart
        ldr     r3, =OUT
        str     r0, [r3, #0x50]
        mov     r2, #1
mark:
        str     r2, [r3, #0x44]
        ldr     r0, =OUT
        mov     r1, #0x100
        bl      clean
hook_out:
        pop     {r0-r3, ip, lr}
        ldm     sp, {r4, r5, r6, r7, fp, sp, pc}   @ original instruction

cb:
        push    {r4-r11, lr}
        ldr     r4, =OUT
        ldr     r5, [r4, #0x4c]
        cmp     r5, #6
        bhs     cb_out
        ldr     r6, =OUT+0x1000
        add     r6, r6, r5, lsl #16
        mrs     r11, cpsr
        cpsid   if
        mrrc    p15, 1, r0, r1, c14
        str     r0, [r6]
        str     r1, [r6, #4]
        ldr     r7, =BB
        cmp     r5, #3                   @ settle inside the hold on later passes
        blo     no_spin
        ldr     r10, =200000
spin:   ldr     r0, [r7]
        subs    r10, r10, #1
        bne     spin
no_spin:
        mrrc    p15, 1, r0, r1, c14
        str     r0, [r6, #0x18]
        str     r1, [r6, #0x1c]
        mov     r8, #0
        add     r9, r6, #0x100
w_loop: cmp     r8, #512
        bhs     w_done
        add     r0, r7, r8, lsl #2
        ldr     r1, [r0]
        mov     r2, r1
        mov     r3, #0
        mov     ip, #0
        mov     r10, #127
r_loop: ldr     lr, [r0]
        cmp     lr, r2
        addne   r3, r3, #1
        mov     r2, lr
        eor     lr, lr, r1
        orr     ip, ip, lr
        subs    r10, r10, #1
        bne     r_loop
        stmia   r9!, {r1, r2, r3, ip}
        add     r8, r8, #1
        b       w_loop
w_done:
        mrrc    p15, 1, r0, r1, c14
        str     r0, [r6, #8]
        str     r1, [r6, #0xc]
        @ best = word with most changes
        add     r9, r6, #0x100
        mov     r8, #0
        mov     r10, #0                  @ best index
        mov     r1, #0                   @ best count
b_loop: cmp     r8, #512
        bhs     b_done
        add     r0, r9, r8, lsl #4
        ldr     r2, [r0, #8]
        cmp     r2, r1
        movhi   r1, r2
        movhi   r10, r8
        add     r8, r8, #1
        b       b_loop
b_done:
        add     r0, r6, #0x20
        ldr     r1, =BB+0x4a4
        str     r1, [r0]
        ldr     r1, =BB+0x4a8
        str     r1, [r0, #4]
        ldr     r1, =BB+0x528
        str     r1, [r0, #8]
        ldr     r1, =BB+0x408
        str     r1, [r0, #12]
        add     r1, r7, r10, lsl #2
        str     r1, [r0, #16]
        mov     r8, #0                   @ capture k
c_loop: cmp     r8, #5
        bhs     c_done
        add     r0, r6, #0x20
        ldr     r0, [r0, r8, lsl #2]     @ address
        add     r9, r6, #0x2400
        add     r9, r9, r8, lsl #13      @ dest
        mov     r10, #2048
c_rd:   ldr     r1, [r0]
        str     r1, [r9], #4
        subs    r10, r10, #1
        bne     c_rd
        add     r8, r8, #1
        b       c_loop
c_done:
        mrrc    p15, 1, r0, r1, c14
        str     r0, [r6, #0x10]
        str     r1, [r6, #0x14]
        msr     cpsr_c, r11              @ restore I/F
        add     r5, r5, #1
        str     r5, [r4, #0x4c]
        mov     r0, r6
        mov     r1, #0x10000
        bl      clean
        ldr     r0, =OUT
        mov     r1, #0x100
        bl      clean
cb_out:
        pop     {r4-r11, pc}

clean:                                   @ clean r1 bytes of D-cache from r0
        add     r1, r0, r1
1:      mcr     p15, 0, r0, c7, c10, 1
        add     r0, r0, #64
        cmp     r0, r1
        blo     1b
        dsb     sy
        bx      lr
        .ltorg
