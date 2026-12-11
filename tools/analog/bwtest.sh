#!/bin/sh
# bwtest.sh PIN BW [MS]: switch the receive bandwidth code (bits 24-26 of BB 0x150/0x158/0x160/0x168,
# stock 4) to BW the way the firmware does (phy_sys_config_update_slot_bw + phy_system_reset: pulse BB_CTRL
# bit 0), measure the gain-loop update period with wordph (needs ./wordph), then restore the original words
# and pulse the reset again. Code 5 halves the firmware's RX slot length (0x0a4 table 0x4373 -> 0x22f2), i.e.
# twice the bandwidth: if the sample clock doubles, the 256-sample AGC window drops from 5.33 to ~2.67 us.
# Every write is echoed first so a hang is attributable. Runs on the goggles.
PIN=${1:?usage: bwtest.sh PIN BW [MS]}; BW=${2:?usage: bwtest.sh PIN BW [MS]}; MS=${3:-60}
B=0x60680
rd() { devmem $B$1 32; }
wr() { echo "write $1 = $2"; devmem $B$1 32 $2; }
pulse() {
    c=$(rd 000); echo "reset pulse (BB_CTRL $c)"
    devmem ${B}000 32 $(( c | 1 )); usleep 1000 2>/dev/null || sleep 1; devmem ${B}000 32 $(( c & ~1 ))
}
echo "== before"; for o in 150 158 160 168 0a0 0a4 0b4; do echo "$o $(rd $o)"; done
./wordph "$PIN" "$MS" 0x408
SAVE=""
for o in 150 158 160 168; do
    v=$(rd $o); SAVE="$SAVE $o:$v"
    wr $o $(( (v & ~(7 << 24)) | (BW << 24) ))
done
pulse
echo "== after switch"; for o in 150 158 160 168 0a0 0a4; do echo "$o $(rd $o)"; done
./wordph "$PIN" "$MS" 0x408
./wordph "$PIN" "$MS" 0x408
echo "== restore"
for s in $SAVE; do wr ${s%%:*} ${s#*:}; done
pulse
for o in 150 158 160 168; do echo "$o $(rd $o)"; done
./wordph "$PIN" "$MS" 0x408
