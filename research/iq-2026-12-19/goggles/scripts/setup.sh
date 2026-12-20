#!/bin/sh
# Re-create the I/Q-hunt working state after a power cycle (RAM only).
mkdir -p /tmp/wo && cd /tmp/wo
wget -q -O wo http://192.168.3.1:8000/wo && chmod +x wo
wget -q -O mon.sh http://192.168.3.1:8000/mon.sh
# aim the unused page-3 DMA bases (reset defaults 0x82000000/0x82080000, never written by the RTOS)
# at the untouched top of the ION heap, pre-filled with 0xffffffff as a tripwire
./wo wr 0x6068035c 0x9ff00000 >/dev/null
./wo wr 0x60680364 0x9ff10000 >/dev/null
echo "setup ok: $(./wo rd 0x6068035c) $(./wo rd 0x60680364)"
