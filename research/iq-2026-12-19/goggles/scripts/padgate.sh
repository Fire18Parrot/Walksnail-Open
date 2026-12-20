#!/bin/sh
# Is a pad's input still routed to peripheral A while the pad is assigned to function B?
# Test pad 86: func1 GPIO_A2_4 (output, we drive it) vs func2 UART_SIN7 (input). Watch UART7's LSR for a break.
U=0x40570000; G=0x40440000; PW=0x60633070; SH=20
rd() { devmem $1; }
hx() { printf 0x%x $1; }
echo "UART7 UCV=$(rd $(hx $((U+0xf8)))) CPR=$(rd $(hx $((U+0xf4)))) LSR=$(rd $(hx $((U+0x14))))"
# 1) loopback self-test, 115200-ish divisor irrelevant
devmem $(hx $((U+0x0c))) 32 0x83; devmem $U 32 0xa3; devmem $(hx $((U+4))) 32 0; devmem $(hx $((U+0x0c))) 32 0x03
devmem $(hx $((U+0x08))) 32 0x07; devmem $(hx $((U+0x10))) 32 0x10; devmem $U 32 0x5a; usleep 20000
echo "loopback LSR=$(rd $(hx $((U+0x14)))) RBR=$(rd $U)"
devmem $(hx $((U+0x10))) 32 0
# 2) slowest baud: divisor 0xffff -> ~286 baud
devmem $(hx $((U+0x0c))) 32 0x83; devmem $U 32 0xff; devmem $(hx $((U+4))) 32 0xff; devmem $(hx $((U+0x0c))) 32 0x03
devmem $(hx $((U+0x08))) 32 0x07
# 3) pad 86 -> GPIO output high
opw=$(rd $PW); echo "pad word was $opw (pad86 func $(( (opw>>SH)&7 )))"
devmem $PW 32 $(hx $(( (opw & ~(7<<SH)) | (1<<SH) )))
odr=$(rd $G); oddr=$(rd $(hx $((G+4))))
devmem $G 32 $(hx $((odr | 0x10))); devmem $(hx $((G+4))) 32 $(hx $((oddr | 0x10))); usleep 200000
rd $U >/dev/null; rd $U >/dev/null; echo "high: LSR=$(rd $(hx $((U+0x14)))) extA=$(rd $(hx $((G+0x50))))"
devmem $G 32 $(hx $((odr & ~0x10))); usleep 200000
echo "low:  LSR=$(rd $(hx $((U+0x14)))) extA=$(rd $(hx $((G+0x50)))) RBR=$(rd $U)"
devmem $G 32 $(hx $((odr | 0x10))); usleep 100000
echo "high2: LSR=$(rd $(hx $((U+0x14))))"
# restore
devmem $(hx $((G+4))) 32 $oddr; devmem $G 32 $odr; devmem $PW 32 $opw
echo "restored pad word $(rd $PW) gpio ddr $(rd $(hx $((G+4))))"
