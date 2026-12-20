#!/bin/sh
# UART5 loopback via jumper TX5(pad136)->RX5(pad135).
PW=0x606330b4; U=0x40550000
hx() { printf 0x%x $1; }
opw=$(devmem $PW)
stty -F /dev/ttyS3 115200 raw -echo -ixon -ixoff
send() { # label
  rm -f /tmp/l5.bin; cat /dev/ttyS3 > /tmp/l5.bin & P=$!; usleep 200000
  printf 'LOOPBACK-0123456789' > /dev/ttyS3; usleep 300000; kill $P
  echo "$1: got $(wc -c < /tmp/l5.bin) bytes [$(cat /tmp/l5.bin | tr -c '[:print:]' '.')]"
}
send "A both UART"
for f in 0 1 3; do devmem $PW 32 $(hx $(( (opw & ~7) | f ))); usleep 20000; send "B pad135 func$f"; done
devmem $PW 32 $(hx $(( (opw & ~7) | 1 ))); usleep 20000
snap() { for b in 0x40400000 0x40420000 0x40440000 0x40460000 0x40480000; do for o in 0x50 0x54 0x58 0x5c; do printf "%s " $(devmem $(hx $((b+o)))); done; done; }
lcr=$(devmem $(hx $((U+0x0c))))
i1=$(snap); devmem $(hx $((U+0x0c))) 32 $(hx $((lcr|0x40))); usleep 20000; lo=$(snap); devmem $(hx $((U+0x0c))) 32 $lcr; usleep 20000; i2=$(snap)
echo "C idle : $i1"; echo "C break: $lo"; echo "C idle2: $i2"
devmem $PW 32 $opw; echo "restored $(devmem $PW)"
send "A2 both UART"
