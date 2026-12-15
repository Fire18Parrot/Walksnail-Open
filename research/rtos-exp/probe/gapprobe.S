@ gapprobe: runs on the A7 RTOS core at reset (secure, MMU off), reads the
@ first 256 bytes of every 4 KiB page in RANGES and stores them in DDR for
@ Linux to read. Called by `bl` from the RTOS reset path; returns r0 = 0.
@ Output @ 0x8e800000:
@   +0x00 'PRB1'  +0x04 state (1 running, 2 done)  +0x08 address being read
@   +0x0c pages done  +0x100.. 256-byte records in range order
        .arm
        .text
        .global _start
_start:
        push    {r1-r8, lr}
        ldr     r4, =0x8e800000
        ldr     r0, =0x31425250
        str     r0, [r4]
        mov     r0, #1
        str     r0, [r4, #4]
        mov     r0, #0
        str     r0, [r4, #8]
        str     r0, [r4, #0xc]
        dsb     sy
        add     r5, r4, #0x100
        adr     r6, ranges
next_range:
        ldr     r7, [r6], #4
        ldr     r8, [r6], #4
        cmp     r7, #0
        beq     done
page:
        cmp     r7, r8
        bhs     next_range
        str     r7, [r4, #8]
        dsb     sy
        mov     r1, #0
word:
        ldr     r0, [r7, r1]
        str     r0, [r5], #4
        add     r1, r1, #4
        cmp     r1, #256
        blo     word
        ldr     r0, [r4, #0xc]
        add     r0, r0, #1
        str     r0, [r4, #0xc]
        dsb     sy
        add     r7, r7, #0x1000
        b       page
done:
        mov     r0, #2
        str     r0, [r4, #4]
        dsb     sy
        pop     {r1-r8, lr}
        mov     r0, #0
        bx      lr
        .ltorg
        .align  2
ranges:
        .word   0x60648000, 0x6064c000   @ control: RX packet SRAM (Linux-readable)
        .word   0x60650000, 0x60680000   @ gap A
        .word   0x60640000, 0x60648000   @ rest of packet-buffer block
        .word   0x6064c000, 0x60650000
        .word   0x60682000, 0x60700000   @ gap B
        .word   0, 0
