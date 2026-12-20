#!/bin/sh
# Which DW-GPIO bank drives pad 86 (GPIO_A2_4)? Toggle candidate DR/DDR bit 4, read ext_port.
PW=0x60633070; SH=20; opw=$(devmem $PW)
hx() { printf 0x%x $1; }
devmem $PW 32 $(hx $(( (opw & ~(7<<SH)) | (1<<SH) )))
try() { # base dr_off ddr_off ext_off label
  b=$1; dr=$(hx $((b+$2))); ddr=$(hx $((b+$3))); ex=$(hx $((b+$4)))
  odr=$(devmem $dr); oddr=$(devmem $ddr)
  devmem $ddr 32 $(hx $((oddr|0x10))); devmem $dr 32 $(hx $((odr|0x10))); usleep 2000; h=$(devmem $ex)
  devmem $dr 32 $(hx $((odr&~0x10))); usleep 2000; l=$(devmem $ex)
  devmem $ddr 32 $oddr; devmem $dr 32 $odr
  echo "$5 high-ext=$h low-ext=$l"
}
try 0x40440000 0x00 0x04 0x50 "ctrl2-portA"
try 0x40400000 0x18 0x1c 0x58 "ctrl0-portC"
try 0x40400000 0x00 0x04 0x50 "ctrl0-portA"
try 0x40440000 0x18 0x1c 0x58 "ctrl2-portC"
devmem $PW 32 $opw; echo "restored $(devmem $PW)"
