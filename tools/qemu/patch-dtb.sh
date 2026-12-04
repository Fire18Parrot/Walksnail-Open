#!/bin/bash
# Produce a DTB the stock AR9201 kernel can accept on the QEMU "artosyn" stub:
#   - prepend "artosyn,sirius-demo" to the root compatible (kernel machine_desc)
#   - drop the custom "artosyn,sirius-smp" enable-method (single CPU emulated)
#   - drop cpu@1 / cpu@2
#   - add a /memory node (the stock DTB relies on the bootloader for this)
#
# usage: patch-dtb.sh [src.dtb] [out.dtb]
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
SRC=${1:-$ROOT/work/gnd_extracted/dtb0.img}
OUT=${2:-$ROOT/work/qemu/artosyn-bringup.dtb}
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

dtc -I dtb -O dts "$SRC" > "$TMP/in.dts"

python3 - "$TMP/in.dts" "$TMP/out.dts" <<'PY'
import re, sys
src, dst = sys.argv[1], sys.argv[2]
d = open(src).read()
d = d.replace('compatible = "artosyn,sirius-9201-smart-usbcam";',
              'compatible = "artosyn,sirius-demo", "artosyn,sirius-9201-smart-usbcam";')
d = re.sub(r'\n\t\tenable-method = "artosyn,sirius-smp";', '', d)
d = re.sub(r'\n\t\tcpu@[12] \{.*?\n\t\t\};', '', d, flags=re.S)
if 'memory@' not in d:
    # append as the last child of the root node (after all root properties)
    d = d.rstrip()
    assert d.endswith('};'), 'unexpected DTS tail'
    d = d[:-2] + (
        '\n\tmemory@80000000 {\n'
        '\t\tdevice_type = "memory";\n'
        '\t\treg = <0x80000000 0x40000000>;\n'
        '\t};\n};\n')
open(dst, 'w').write(d)
PY

dtc -I dts -O dtb -o "$OUT" "$TMP/out.dts" 2>/dev/null
echo "wrote $OUT"
