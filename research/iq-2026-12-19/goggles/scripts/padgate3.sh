#!/bin/sh
# Positive control on the free UART5 connector pins.
# Pad 135: func2 UART_SIN5 (selector already = pad 135), func1 GPIO_A4_0 (ctrl4 0x40480000, port A bit 0).
# Q1: does GPIO_A4_0 drive pad 135 (ext_port follows)?  Q2: does UART5 still hear pad 135 while it is a GPIO?
PW=0x606330b4; G=0x40480000
hx() { printf 0x%x $1; }
cnt() { grep "^3:" /proc/tty/driver/serial | sed 's/.*tx:/tx:/'; }
stty -F /dev/ttyS3 115200 raw -echo; cat /dev/ttyS3 > /tmp/u5.bin & CP=$!; sleep 1
opw=$(devmem $PW); odr=$(devmem $G); oddr=$(devmem $(hx $((G+4))))
echo "start: pad135 func $((opw&7)) ext=$(devmem $(hx $((G+0x50)))) | $(cnt)"
devmem $G 32 $(hx $((odr|1))); devmem $(hx $((G+4))) 32 $(hx $((oddr|1)))
devmem $PW 32 $(hx $(( (opw & ~7) | 1 ))); usleep 100000
echo "gpio high: ext=$(devmem $(hx $((G+0x50)))) | $(cnt)"
devmem $G 32 $(hx $((odr & ~1))); usleep 300000
echo "gpio low:  ext=$(devmem $(hx $((G+0x50)))) | $(cnt)"
devmem $G 32 $(hx $((odr|1))); usleep 300000
echo "gpio high: ext=$(devmem $(hx $((G+0x50)))) | $(cnt)"
devmem $PW 32 $opw; devmem $(hx $((G+4))) 32 $oddr; devmem $G 32 $odr; usleep 100000
echo "restored pad=$(devmem $PW) | $(cnt)"
kill $CP; echo "bytes captured: $(wc -c < /tmp/u5.bin) $(hexdump -C /tmp/u5.bin | head -2)"
