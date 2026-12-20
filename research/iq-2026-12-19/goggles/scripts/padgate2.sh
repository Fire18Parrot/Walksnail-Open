#!/bin/sh
# Pad 86 stays on its default output function; UART7 SIN is routed to pad 86 by the input selector.
U=0x40570000; SEL=0x60633110; PW=0x60633070; SH=20
hx() { printf 0x%x $1; }
osel=$(devmem $SEL); opw=$(devmem $PW)
uinit() { devmem $(hx $((U+0x0c))) 32 0x83; devmem $U 32 $1; devmem $(hx $((U+4))) 32 0; devmem $(hx $((U+0x0c))) 32 0x03; devmem $(hx $((U+0x08))) 32 0x07; devmem $(hx $((U+0x10))) 32 0; }
probe() { # label
  i=0; n=0; fe=0; bi=0; vals=""
  while [ $i -lt 400 ]; do l=$(devmem $(hx $((U+0x14)))); l=$((l)); [ $((l&8)) -ne 0 ] && fe=$((fe+1)); [ $((l&16)) -ne 0 ] && bi=$((bi+1))
    if [ $((l&1)) -ne 0 ]; then v=$(devmem $U); n=$((n+1)); [ $n -le 12 ] && vals="$vals ${v#0x000000}"; fi; i=$((i+1)); done
  echo "$1: rx=$n fe=$fe brk=$bi first:$vals"
}
echo "sel=$osel padword=$opw pad86func=$(( (opw>>SH)&7 ))"
uinit 0xa3     # 300e6/16/163 ~ 115k
probe "sel=pad56 (baseline)"
devmem $SEL 32 $(hx $(( (osel & ~0x30) | 0x10 )))
probe "sel=pad86 func$(( (opw>>SH)&7 ))"
for f in 4 0 3 1; do devmem $PW 32 $(hx $(( (opw & ~(7<<SH)) | (f<<SH) ))); usleep 20000; uinit 0xa3; probe "sel=pad86 func$f"; done
devmem $PW 32 $opw; devmem $SEL 32 $osel; echo "restored sel=$(devmem $SEL) pw=$(devmem $PW)"
