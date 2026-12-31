Walksnail-Open prebuilt images — Goggles V1, 39.44.18 userland + artosyn root
==========================================================================

These are the images produced by the Walksnail-Open project for the Walksnail
Avatar HD Goggles V1 (Fat Shark Dominator HD, Artosyn AR9201).

Install guide:
  https://fire18parrot.github.io/Walksnail-Open/install-uart.html

Build them yourself:
  https://fire18parrot.github.io/Walksnail-Open/prebuilt.html

Files
-----
walksnail-open-userapp-39.44.18.img   modified userapp (JFFS2, 13 MiB, both slots)
kernel-gnd2426-artosyn.img       patched V1 gnd2426 kernel (root = artosyn)
uboot0-v1-welcome2anddy.img      patched V1 U-Boot (console = welcome2anddy)
stock-userapp-recovery.img       stock 39.44.18 userapp, padded for recovery
write-mtd.sh                     name-based MTD writer (backup + readback)

Offsets (absolute QSPI, U-Boot qspi update):
  uboot0    0x740000   length 0x80000
  kernel    0x840000   length 0x800000 (write 0x7B3780)
  userapp0  0x1060000  length 0xD00000
  userapp1  0x1D60000  length 0xD00000

You still need
--------------
These files are for the UART route. The normal install works over USB and does not
need them: https://fire18parrot.github.io/Walksnail-Open/install.html

- The signed alpha 20.22.4 OTA. It gives the known root (artosyn) and U-Boot
  (welcome2anddy) passwords.
  Rename it to a higher filename version (e.g. Avatar_Gnd_99.99.99.img) for
  the SD anti-downgrade check.
- The official 39.44.18 OTA. It restores the 39 layout and keeps the alpha
  kernel, so root stays artosyn.

Do not start with the modified userapp. Follow the install guide in order:
alpha -> 39.44.18 -> patched uboot0 from Linux -> userapp/kernel from U-Boot.

Passwords are lowercase exactly: root / artosyn, U-Boot / welcome2anddy.

Disclaimer
----------
These images contain code derived from Walksnail's firmware. They are provided
for owners of the hardware for interoperability, repair and research. No vendor
OTA is included. Obtain the official firmware from Walksnail and comply with
their terms. Flashing raw partitions can brick the device; keep the stock
recovery image and a 3.3 V UART adapter available.
